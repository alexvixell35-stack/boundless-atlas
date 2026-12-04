// [Rebase] RdDirty (docs/022 §8.8.46): the pages written since the Rd census was armed, as a GetWriteWatch union, for the
// script half's late-holder pass (Rd gap 1); [Rebase] RdLazy / RdIdle read-backs (gaps 2 and 3); Mono object and static
// spans; s3's ts3native_simframe export.
//
// Mono's Boehm heap sections are MEM_WRITE_WATCH and TS3W reads them only by GC_gww_read_dirty 0xE4EFB0, whose
// GetWriteWatch at 0xE4F00A is `call [0xF952D8]` (the IAT slot) with WRITE_WATCH_FLAG_RESET [verified: disassembly of Steam
// 1.67; EA 1.69 imports GetWriteWatch too, dumpbin]. A reset there loses the pages it returns, so the hook ORs every page a
// caller's reset read returns into g_rdBits while armed. We never reset: the caller's flags go through as they are, and our
// own reads (DirtyRead) pass 0. Union at a read = pages reset by a caller since arm | pages dirty in the OS now.
// Superset by design: a page written before arm and not reset by a caller since is reported (no reset of ours can drop it
// without stealing the GC's dirty bits); a page written before arm and reset by a caller before arm is not.
// Hook sites: TS3W.exe's IAT slot, plus ts3native's (s3) when it imports GetWriteWatch (its generational GC reads with
// flags 0 only, so it never loses bits; chained for completeness). IAT, not a kernel32 detour: no code bytes change and
// no other module (Apex bridge, drivers) goes through us.
// Thread safety: the hook runs on whichever thread collects; Boehm suspends the other threads, so the hook takes no lock
// (a suspended lock holder would deadlock it): bitmap bits by InterlockedOr, caller bases by an append-only list.
static int g_rdDirty, g_rdLazy, g_rdIdle;   // [Rebase] RdDirty (needs RdDelta=1), RdLazy, RdIdle: Window(25..27)
typedef UINT (WINAPI* GwwFn)(DWORD, PVOID, SIZE_T, PVOID*, ULONG_PTR*, ULONG*);
static GwwFn g_gwwExe, g_gwwS3;        // the values the two IAT slots held (what we chain to)
static GwwFn g_gwwOwn = &GetWriteWatch;   // our own reads (kernel32's export, our import)
static int g_rddHook = -1;             // 1 installed, -1 not installed (RdDirty=0), -2 unmapped (no TS3W IAT slot)
static bool g_rddLive;                 // RddInstall ran (the self-check never touches ts3native)
static volatile LONG g_rddArmed;
static volatile LONG g_rdBits[1 << 15];   // 1 bit per 4 KB page of 4 GB (128 KB)
static const int kRddBases = 1024;
static volatile LONG g_rddBase[kRddBases], g_rddBaseN;   // allocation bases callers passed (append-only, deduped)
static int g_rddRegions;               // write-watch regions the last arm / read found
static double g_rddScanMs;             // the last region pass
// Self-check scope (pages [lo, hi), hi 0 = whole address space): the in-game self-check runs while game threads write the
// Mono heap (MEM_WRITE_WATCH), so a whole-space union grows between two reads; the check reads only its own block.
static DWORD g_rddScopeLo, g_rddScopeHi;

static void RddOr(DWORD page) { InterlockedOr(&g_rdBits[page >> 5], (LONG)(1u << (page & 31))); }
static void RddNoteBase(PVOID base) {
  MEMORY_BASIC_INFORMATION mi;
  if (!VirtualQuery(base, &mi, sizeof mi)) return;
  const LONG ab = (LONG)(DWORD_PTR)mi.AllocationBase, n = g_rddBaseN < kRddBases ? g_rddBaseN : kRddBases;
  for (LONG i = 0; i < n; i++) if (g_rddBase[i] == ab) return;
  const LONG slot = InterlockedIncrement(&g_rddBaseN) - 1;
  if (slot < kRddBases) InterlockedExchange(&g_rddBase[slot], ab);   // a duplicate from a race is harmless
}
static UINT RddCall(GwwFn real, DWORD flags, PVOID base, SIZE_T size, PVOID* addrs, ULONG_PTR* count, ULONG* gran) {
  const UINT r = real(flags, base, size, addrs, count, gran);   // the caller's flags, unchanged
  if (r == 0 && (flags & WRITE_WATCH_FLAG_RESET) && g_rddArmed && addrs && count) {   // armed read after the call: see the arm note
    for (ULONG_PTR i = 0; i < *count; i++) RddOr((DWORD)((DWORD_PTR)addrs[i] >> 12));
  }
  if (r == 0 && base) RddNoteBase(base);
  return r;
}
static UINT WINAPI HkGwwExe(DWORD f, PVOID b, SIZE_T s, PVOID* a, ULONG_PTR* c, ULONG* g) { return RddCall(g_gwwExe, f, b, s, a, c, g); }
static UINT WINAPI HkGwwS3(DWORD f, PVOID b, SIZE_T s, PVOID* a, ULONG_PTR* c, ULONG* g) { return RddCall(g_gwwS3, f, b, s, a, c, g); }

// The IAT slot of `fn` imported by name from any dll by module m, or NULL. A module without name thunks (OriginalFirstThunk
// 0) is matched by the bound value against `bound`.
static DWORD* IatSlot(HMODULE m, const char* fn, const void* bound) {
  if (!m) return NULL;
  const BYTE* b = (const BYTE*)m; const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(b + ((const IMAGE_DOS_HEADER*)b)->e_lfanew);
  const IMAGE_DATA_DIRECTORY& dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dd.VirtualAddress) return NULL;
  for (const IMAGE_IMPORT_DESCRIPTOR* d = (const IMAGE_IMPORT_DESCRIPTOR*)(b + dd.VirtualAddress); d->Name; d++) {
    DWORD* iat = (DWORD*)(b + d->FirstThunk);
    const DWORD* names = d->OriginalFirstThunk ? (const DWORD*)(b + d->OriginalFirstThunk) : NULL;
    for (int i = 0; iat[i]; i++) {
      if (names) { if (!(names[i] & IMAGE_ORDINAL_FLAG32) && !strcmp((const char*)(b + names[i] + 2), fn)) return &iat[i]; }
      else if (bound && iat[i] == (DWORD)(DWORD_PTR)bound) return &iat[i];
    }
  }
  return NULL;
}
static bool IatSet(DWORD* slot, const void* v) {
  DWORD old; if (!VirtualProtect(slot, 4, PAGE_READWRITE, &old)) return false;
  InterlockedExchange((volatile LONG*)slot, (LONG)(DWORD_PTR)v);
  VirtualProtect(slot, 4, old, &old); return true;
}
static HMODULE RddS3Module() { HMODULE m = GetModuleHandleA("ts3native.asi"); return m ? m : GetModuleHandleA("ts3native.dll"); }
// ts3native's slot (idempotent; at install and at each arm, in case it loaded after us)
static void RddHookS3(bool log) {
  HMODULE m = RddS3Module(); DWORD* s = IatSlot(m, "GetWriteWatch", (const void*)g_gwwOwn);
  if (!s) { if (log) Log("RdDirty: ts3native %s: no GetWriteWatch import (nothing to chain)", m ? "loaded" : "not loaded"); return; }
  if (*s == (DWORD)(DWORD_PTR)HkGwwS3) return;
  g_gwwS3 = (GwwFn)(DWORD_PTR)*s;
  if (IatSet(s, (const void*)HkGwwS3)) Log("RdDirty: ts3native IAT GetWriteWatch slot 0x%08lX chained (was 0x%08lX)", (DWORD)(DWORD_PTR)s, (DWORD)(DWORD_PTR)g_gwwS3);
}
static void RddInstall() {
  g_gwwOwn = &GetWriteWatch;   // our own import (its IAT value)
  DWORD* s = IatSlot(GetModuleHandleA(NULL), "GetWriteWatch", (const void*)g_gwwOwn);
  if (!s || !g_gwwOwn) { g_rddHook = -2; Log("RdDirty: TS3W.exe has no GetWriteWatch import slot: unmapped, DirtyArm answers -2"); return; }
  g_gwwExe = (GwwFn)(DWORD_PTR)*s;
  if (!IatSet(s, (const void*)HkGwwExe)) { g_rddHook = -2; Log("RdDirty: TS3W.exe IAT slot 0x%08lX not writable: unmapped", (DWORD)(DWORD_PTR)s); return; }
  g_rddHook = 1; g_rddLive = true;
  Log("RdDirty: TS3W.exe IAT GetWriteWatch slot 0x%08lX hooked (was 0x%08lX; GC_gww_read_dirty 0xE4F00A calls through it)", (DWORD)(DWORD_PTR)s, (DWORD)(DWORD_PTR)g_gwwExe);
  RddHookS3(true);
}

// Non-reset reads of [b, b + n) in 32 MB pieces (8192 pages: a piece never overflows the buffer), OR-ed into the bitmap.
// false: not a write-watch range (ERROR_INVALID_PARAMETER).
static PVOID g_rddBuf[8192];
static bool RddReadRange(DWORD b, DWORD n) {
  for (DWORD o = 0; o < n; o += 8192u * 4096u) {
    const DWORD len = n - o < 8192u * 4096u ? n - o : 8192u * 4096u;
    ULONG_PTR c = 8192; ULONG g = 0;
    if (g_gwwOwn(0, (PVOID)(DWORD_PTR)(b + o), len, g_rddBuf, &c, &g)) return false;
    for (ULONG_PTR i = 0; i < c; i++) RddOr((DWORD)((DWORD_PTR)g_rddBuf[i] >> 12));
  }
  return true;
}
// One pass over the address space: every private committed range answers a non-reset read or is not watched. With
// `read` false it only counts (arm), true it ORs. Caller bases the walk did not cover are read too (they cannot be
// missing: a write-watch region is private memory; kept as a check). Returns the regions that answered.
// Watch ranges [start, end) of the last pass, ascending (a pass walks addresses upwards); a span outside them gets a
// one-page probe and joins on a hit. Rebuilt at every arm / read, so a section freed and reused unwatched between two
// passes could be taken as watched until the next pass [inferred: Boehm keeps its heap sections].
static const int kRdWrCap = 4096; static DWORD g_rdWr[kRdWrCap][2]; static int g_rdWrN;
static void RddWrAdd(DWORD b, DWORD n) {
  if (g_rdWrN && g_rdWr[g_rdWrN - 1][1] == b) { g_rdWr[g_rdWrN - 1][1] = b + n; return; }
  int i = g_rdWrN; while (i > 0 && g_rdWr[i - 1][0] > b) i--;
  if (g_rdWrN >= kRdWrCap) return;   // full: later spans probe each time (still exact)
  memmove(g_rdWr[i + 1], g_rdWr[i], (g_rdWrN - i) * sizeof g_rdWr[0]); g_rdWr[i][0] = b; g_rdWr[i][1] = b + n; g_rdWrN++;
}
static bool RddWatched(DWORD a) {
  int lo = 0, hi = g_rdWrN - 1;
  while (lo <= hi) { const int m = (lo + hi) / 2; if (a < g_rdWr[m][0]) hi = m - 1; else if (a >= g_rdWr[m][1]) lo = m + 1; else return true; }
  MEMORY_BASIC_INFORMATION mi; PVOID p[1]; ULONG_PTR c = 1; ULONG g;
  if (!VirtualQuery((PVOID)(DWORD_PTR)a, &mi, sizeof mi) || mi.State != MEM_COMMIT || mi.Type != MEM_PRIVATE) return false;
  if (g_gwwOwn(0, (PVOID)(DWORD_PTR)(a & ~0xFFFu), 4096, p, &c, &g)) return false;
  RddWrAdd((DWORD)(DWORD_PTR)mi.BaseAddress, (DWORD)mi.RegionSize); return true;
}
// a span the dirty set can report, else 0 (= the script half re-reads it every tick): first and last byte in watch memory
static u64 RddSpanWatched(u64 s) { return s && RddWatched((DWORD)(s >> 32) << 12) && RddWatched((DWORD)s << 12) ? s : 0; }
static int RddPass(bool read) {
  LARGE_INTEGER t0, t1, f; QueryPerformanceCounter(&t0); QueryPerformanceFrequency(&f);
  SYSTEM_INFO si; GetSystemInfo(&si);
  int n = 0; DWORD lastAb = 0; PVOID probe[1];
  g_rdWrN = 0;   // the watch-range table is rebuilt by every pass
  for (DWORD_PTR a = (DWORD_PTR)si.lpMinimumApplicationAddress; a < (DWORD_PTR)si.lpMaximumApplicationAddress; ) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((PVOID)a, &mi, sizeof mi) || !mi.RegionSize) break;
    const DWORD pb = (DWORD)(DWORD_PTR)mi.BaseAddress >> 12, pe = pb + (DWORD)(mi.RegionSize >> 12);
    const bool inScope = !g_rddScopeHi || (pe > g_rddScopeLo && pb < g_rddScopeHi);
    if (inScope && mi.State == MEM_COMMIT && mi.Type == MEM_PRIVATE && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
      bool w;
      if (read) w = RddReadRange((DWORD)(DWORD_PTR)mi.BaseAddress, (DWORD)mi.RegionSize);
      else { ULONG_PTR c = 1; ULONG g; w = !g_gwwOwn(0, mi.BaseAddress, 4096, probe, &c, &g); }
      if (w && (DWORD)(DWORD_PTR)mi.AllocationBase != lastAb) { n++; lastAb = (DWORD)(DWORD_PTR)mi.AllocationBase; }
      if (w) RddWrAdd((DWORD)(DWORD_PTR)mi.BaseAddress, (DWORD)mi.RegionSize);
    }
    const DWORD_PTR next = (DWORD_PTR)mi.BaseAddress + mi.RegionSize;
    if (next <= a) break;
    a = next;
  }
  QueryPerformanceCounter(&t1); g_rddScanMs = (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart;
  g_rddRegions = n;
  return n;
}
static int RddArm(int op) {
  if (g_rddHook != 1) return g_rddHook;
  InterlockedExchange(&g_rddArmed, 0);
  memset((void*)g_rdBits, 0, sizeof g_rdBits);
  if (op != 1) { g_rdWrN = 0; return 0; }
  if (g_rddLive) RddHookS3(false);
  const int n = RddPass(false);
  InterlockedExchange(&g_rddArmed, 1);   // the arm point: a reset after it is seen by the hook, a write after it is OS-dirty
  return n;
}
// pages: an Int32[] (EA MonoArray: max_length +8, elements +0x10) or NULL (count only)
static int RddRead(BYTE* pages) {
  if (g_rddHook != 1 || !g_rddArmed) return -1;
  RddPass(true);
  const int cap = pages ? (int)RD(pages + 8) : 0; int* out = pages ? (int*)(pages + 0x10) : NULL;
  int n = 0;
  for (int w = 0; w < (int)(sizeof g_rdBits / 4); w++) {
    DWORD v = (DWORD)g_rdBits[w];
    while (v) { unsigned long b; BitScanForward(&b, v); v &= v - 1; const DWORD pg = (DWORD)w * 32 + b;
      if (g_rddScopeHi && (pg < g_rddScopeLo || pg >= g_rddScopeHi)) continue;
      if (n < cap) out[n] = (int)pg; n++; }
  }
  return n;
}

// ---- Mono spans (EA Mono 1.2.3.1, Steam 1.67) ----
// MonoObject +0 vtable (4-byte header: no sync word); MonoVTable +0 klass, +0xC static data; MonoClass +0x10 rank (u8),
// +0x34 name, +0x38 namespace, +0x54 instance_size (with the header), +0x5C element size (arrays) / class_size (rank 0),
// +0xB8 runtime info (u16 max domain id, vtables from +4 by domain id); MonoArray +4 bounds, +8 max_length, +0x10 data;
// MonoString +4 length, +8 UTF-16; MonoDomain +0x58 domain_id; MonoReflectionType +4 MonoType*
// [verified: 0xE6F5A0 / 0xE6F5D0 (instance_size, class_size = 0 for rank != 0), 0xEA2AD0 (runtime info, domain+0x58),
// 0xEA1F82..0xEA1FDD (vtable+0xC = data of class_size bytes), 0xD798F0 (Type +4 -> 0xE70D50 mono_class_from_mono_type),
// s3 monojit.cpp (arrays, strings)].
static u64 RddSpan(DWORD a, DWORD size) { return size ? ((u64)(a >> 12) << 32) | ((a + size - 1) >> 12) : 0; }
static DWORD MonoObjSize(DWORD o) {
  const DWORD k = RD(RD(o));
  if (*(const BYTE*)(DWORD_PTR)(k + 0x10)) {   // array: header, elements, then the bounds Mono puts after them
    const DWORD rank = *(const BYTE*)(DWORD_PTR)(k + 0x10), es = RD(k + 0x5C), len = RD(o + 8);
    return 0x10 + len * es + (RD(o + 4) ? 8 * rank : 0);
  }
  const char* nm = (const char*)(DWORD_PTR)RD(k + 0x34), *ns = (const char*)(DWORD_PTR)RD(k + 0x38);
  if (!strcmp(nm, "String") && !strcmp(ns, "System")) return 8 + 2 * RD(o + 4);
  return RD(k + 0x54);
}
static u64 ObjSpanCore(DWORD o) { return o ? RddSpan(o, MonoObjSize(o)) : 0; }
// the class's static data in domain id `dom`, read on the fast path only (no vtable = never used here = no statics)
static u64 StaticSpanCore(DWORD klass, int dom) {
  if (!klass || *(const BYTE*)(DWORD_PTR)(klass + 0x10)) return 0;
  const DWORD rti = RD(klass + 0xB8);
  if (!rti || (int)*(const WORD*)(DWORD_PTR)rti < dom) return 0;
  const DWORD vt = RD(rti + 4 + 4 * dom);
  return vt ? RddSpan(RD(vt + 0xC), RD(klass + 0x5C)) : 0;
}

// ---- s3's ts3native_simframe {u32 version, frames, lastIterUs, lastIdleUs, ewmaIterUs} ----
static const volatile DWORD* g_simFrame; static int g_simFrameLogged;
static long long SimFrameCore(int i) {
  if (!g_simFrame) {
    HMODULE m = RddS3Module();
    g_simFrame = m ? (const volatile DWORD*)GetProcAddress(m, "ts3native_simframe") : NULL;
    if (!g_simFrame) { if (!g_simFrameLogged++) Log("SimFrame: ts3native %s: no ts3native_simframe export (callers keep their fixed budget)", m ? "loaded" : "not loaded"); return -1; }
    Log("SimFrame: ts3native_simframe at 0x%08lX, version %lu", (DWORD)(DWORD_PTR)g_simFrame, g_simFrame[0]);
  }
  return i >= 0 && i <= 4 ? (long long)g_simFrame[i] : -1;
}

// ---- internal calls (Atlas.RebaseNative) ----
static int __cdecl IcDirtyArm(int op) { int r = -99; __try { r = RddArm(op); } __except (EXCEPTION_EXECUTE_HANDLER) { r = -99; }
  if (op == 1) Log("RdDirty arm: %d write-watch regions (%.2f ms), caller bases %ld", r, g_rddScanMs, g_rddBaseN); return r; }
static int __cdecl IcDirtyRead(void* pages) { int r = -99; __try { r = RddRead((BYTE*)pages); } __except (EXCEPTION_EXECUTE_HANDLER) { r = -99; } return r; }
static long long __cdecl IcObjSpan(const void* o) { u64 r = 0; __try { r = RddSpanWatched(ObjSpanCore((DWORD)(DWORD_PTR)o)); } __except (EXCEPTION_EXECUTE_HANDLER) { r = 0; } return (long long)r; }
static long long __cdecl IcStaticSpan(const void* t) {
  u64 r = 0;
  __try {
    const DWORD dom = (DWORD)(DWORD_PTR)TlsGetValue(RD(0x011959DC));   // mono_domain_get 0xE75260
    const DWORD mt = t ? RD((DWORD)(DWORD_PTR)t + 4) : 0;
    const DWORD k = mt ? ((DWORD(__cdecl*)(DWORD))(DWORD_PTR)0x00E70D50)(mt) : 0;   // mono_class_from_mono_type
    r = dom && k ? RddSpanWatched(StaticSpanCore(k, (int)RD(dom + 0x58))) : 0;   // mempool statics (no reference statics) -> 0
  } __except (EXCEPTION_EXECUTE_HANDLER) { r = 0; }
  return (long long)r;
}
static long long __cdecl IcSimFrame(int i) { long long r = -1; __try { r = SimFrameCore(i); } __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; } return r; }

// ---- self-check ----
static int RddOsDirty(BYTE* blk, DWORD n, DWORD page) {   // 1 if the OS still has `page` of blk dirty (non-reset read)
  PVOID a[64]; ULONG_PTR c = 64; ULONG g;
  if (g_gwwOwn(0, blk, n, a, &c, &g)) return -1;
  for (ULONG_PTR i = 0; i < c; i++) if ((DWORD)(DWORD_PTR)a[i] >> 12 == page) return 1;
  return 0;
}
// Concurrent writer for the self-check: its own MEM_WRITE_WATCH block, written by another thread until stopped; Step
// waits until it has dirtied a page it never wrote before (deterministic: a whole-space read sees one more page).
struct RddWriter { BYTE* blk; HANDLE th, go, done; volatile LONG stop; DWORD next; };
static const DWORD kRddWrPages = 256;
static DWORD WINAPI RddWriterMain(LPVOID p) {
  RddWriter* w = (RddWriter*)p;
  while (!w->stop) {
    const bool step = WaitForSingleObject(w->go, 0) == WAIT_OBJECT_0;
    w->blk[(w->next % kRddWrPages) * 4096] = 1;   // free-running: page `next` again (already dirty), or a fresh one on a step
    if (step) { w->blk[(++w->next % kRddWrPages) * 4096] = 1; SetEvent(w->done); }
    SwitchToThread();
  }
  return 0;
}
static bool RddWriterStart(RddWriter* w) {
  memset(w, 0, sizeof *w);
  w->blk = (BYTE*)VirtualAlloc(NULL, kRddWrPages * 4096, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
  w->go = CreateEventW(NULL, FALSE, FALSE, NULL); w->done = CreateEventW(NULL, FALSE, FALSE, NULL);
  w->th = w->blk && w->go && w->done ? CreateThread(NULL, 0, RddWriterMain, w, 0, NULL) : NULL;
  if (w->th) return true;
  if (w->go) CloseHandle(w->go); if (w->done) CloseHandle(w->done); if (w->blk) VirtualFree(w->blk, 0, MEM_RELEASE);
  return false;
}
static void RddWriterStep(RddWriter* w) { SetEvent(w->go); WaitForSingleObject(w->done, 5000); }
static void RddWriterStop(RddWriter* w) {
  InterlockedExchange(&w->stop, 1); WaitForSingleObject(w->th, 5000);
  CloseHandle(w->th); CloseHandle(w->go); CloseHandle(w->done); VirtualFree(w->blk, 0, MEM_RELEASE);
}
static bool RddHas(const int* p, int n, DWORD page) { for (int i = 0; i < n; i++) if ((DWORD)p[i] == page) return true; return false; }
static void SelfCheckRdDirty() {
  // IAT walk by name: our own module imports GetWriteWatch (RddReadRange), its slot holds kernel32's export
  const GwwFn own0 = g_gwwOwn; const int hook0 = g_rddHook;
  g_gwwOwn = &GetWriteWatch;   // our own import (its IAT value)
  { HMODULE me = NULL; GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(DWORD_PTR)SelfCheckRdDirty, &me);
    DWORD* s = IatSlot(me, "GetWriteWatch", NULL);
    Chk(s && *s == (DWORD)(DWORD_PTR)g_gwwOwn, "RdDirty: IAT slot found by name holds kernel32 GetWriteWatch"); }

  const DWORD N = 16 * 4096;
  BYTE* blk = (BYTE*)VirtualAlloc(NULL, N, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
  Chk(blk != NULL, "RdDirty: MEM_WRITE_WATCH block");
  if (!blk) { g_gwwOwn = own0; return; }
  const DWORD p0 = (DWORD)(DWORD_PTR)blk >> 12;
  PVOID addrs[64]; ULONG_PTR c; ULONG g;
  // other threads write other write-watch memory the whole time (as the game's Mono heap does in-game): the reads stay
  // exact because the check is scoped to its own block
  RddWriter wr; const bool wrOn = RddWriterStart(&wr);
  Chk(wrOn, "RdDirty: concurrent writer thread on its own write-watch block");
  g_rddScopeLo = p0; g_rddScopeHi = p0 + N / 4096;
  g_gwwExe = g_gwwOwn; g_rddHook = 1;   // the fake GC calls HkGwwExe as TS3W's IAT slot would
  // before arm: page 5 written and reset by the GC (not reported), page 6 written, not reset (reported: superset)
  blk[5 * 4096] = 1; c = 64; HkGwwExe(WRITE_WATCH_FLAG_RESET, blk, N, addrs, &c, &g);
  blk[6 * 4096] = 1;
  const int nr = RddArm(1);
  Chk(nr >= 1, "RdDirty: arm finds the write-watch block");
  blk[1 * 4096] = 1;   // page A
  c = 64; const UINT gr = HkGwwExe(WRITE_WATCH_FLAG_RESET, blk, N, addrs, &c, &g);   // fake GC reset read through the hook
  bool sawA = false; for (ULONG_PTR i = 0; i < c; i++) sawA |= (DWORD)(DWORD_PTR)addrs[i] >> 12 == p0 + 1;
  Chk(gr == 0 && sawA, "RdDirty: the GC's reset read sees page A");
  Chk(RddOsDirty(blk, N, p0 + 1) == 0, "RdDirty: the caller's reset goes through (A clean in the OS after it)");
  blk[2 * 4096] = 1;   // page B
  static BYTE arr[0x10 + 4 * 4096]; const int K = 4096; memset(arr, 0, sizeof arr); RD((DWORD)(DWORD_PTR)arr + 8) = K;
  const int n = RddRead(arr); const int* pg = (const int*)(arr + 0x10);
  Chk(n > 0 && RddHas(pg, n < K ? n : K, p0 + 1) && RddHas(pg, n < K ? n : K, p0 + 2), "RdDirty: DirtyRead = union (A from the GC's reset, B from the OS)");
  Chk(!RddHas(pg, n < K ? n : K, p0 + 5), "RdDirty: a page written and reset before arm is not reported");
  Chk(RddHas(pg, n < K ? n : K, p0 + 6), "RdDirty: a page written before arm and not reset since is reported (superset by design)");
  Chk(RddOsDirty(blk, N, p0 + 2) == 1, "RdDirty: DirtyRead never resets (B still dirty in the OS)");
  { bool asc = true; for (int i = 1; i < n && i < K; i++) asc &= pg[i] > pg[i - 1]; Chk(asc, "RdDirty: pages ascending"); }
  if (wrOn) RddWriterStep(&wr);   // the writer dirties a fresh page of its own block between the two reads
  Chk(RddRead(NULL) == n, "RdDirty: a count-only read gives the same total");
  { bool noted = false; for (LONG i = 0; i < g_rddBaseN && i < kRddBases; i++) noted |= (DWORD)g_rddBase[i] == (DWORD)(DWORD_PTR)blk; Chk(noted, "RdDirty: the caller's base is listed"); }
  Chk(RddArm(0) == 0 && RddRead(arr) == -1, "RdDirty: disarm, then a read answers -1");
  { bool clear = true; for (int w = 0; w < (int)(sizeof g_rdBits / 4); w++) clear &= !g_rdBits[w]; Chk(clear, "RdDirty: disarm clears the bitmap"); }
  // disarmed: a reset read is not recorded; re-arm starts empty
  blk[3 * 4096] = 1; c = 64; HkGwwExe(WRITE_WATCH_FLAG_RESET, blk, N, addrs, &c, &g);
  RddArm(1); { const int m = RddRead(arr); Chk(m >= 0 && !RddHas((const int*)(arr + 0x10), m < K ? m : K, p0 + 3), "RdDirty: a reset while disarmed is not in the next arm"); }
  RddArm(0);
  g_rddHook = -1; Chk(RddArm(1) == -1 && RddRead(NULL) == -1, "RdDirty: no hook -> -1");
  g_rddHook = -2; Chk(RddArm(1) == -2, "RdDirty: unmapped -> -2");
  g_rddHook = hook0; g_gwwExe = NULL;
  g_rddScopeLo = g_rddScopeHi = 0;
  if (wrOn) RddWriterStop(&wr);
  VirtualFree(blk, 0, MEM_RELEASE);
  g_rdWrN = 0;   // as the next region pass: the freed block's range leaves the watch table (its address may be reused unwatched)
  // a page span is (first << 32) | last
  Chk(RddSpan(0x10000FF0, 0x20) == (((u64)0x10000 << 32) | 0x10001), "RdDirty: span across a page edge");
  Chk(RddSpan(0x20000000, 0x1000) == (((u64)0x20000 << 32) | 0x20000) && RddSpan(0x20000000, 0) == 0, "RdDirty: span of one page; size 0 -> 0");

  // ObjSpan / StaticSpan on fake layouts (16-byte aligned so the offsets are exact)
  BYTE* mem = (BYTE*)_aligned_malloc(0x6000, 0x1000); memset(mem, 0, 0x6000);
  const DWORD M = (DWORD)(DWORD_PTR)mem;
  const DWORD kObj = M + 0x100, kArr = M + 0x200, kStr = M + 0x300, vObj = M + 0x400, vArr = M + 0x410, vStr = M + 0x420;
  static const char sName[] = "String", sNs[] = "System", oName[] = "Foo", oNs[] = "Game";
  RD(vObj) = kObj; RD(vArr) = kArr; RD(vStr) = kStr;
  RD(kObj + 0x34) = (DWORD)(DWORD_PTR)oName; RD(kObj + 0x38) = (DWORD)(DWORD_PTR)oNs; RD(kObj + 0x54) = 0x1A0;
  RD(kArr + 0x34) = (DWORD)(DWORD_PTR)oName; RD(kArr + 0x38) = (DWORD)(DWORD_PTR)oNs; *(mem + 0x210) = 1; RD(kArr + 0x5C) = 12;
  RD(kStr + 0x34) = (DWORD)(DWORD_PTR)sName; RD(kStr + 0x38) = (DWORD)(DWORD_PTR)sNs; RD(kStr + 0x54) = 8;
  const DWORD o1 = M + 0x0F00; RD(o1) = vObj;                                   // 0x1A0 bytes over the 0x1000 edge
  Chk(ObjSpanCore(o1) == RddSpan(o1, 0x1A0) && (ObjSpanCore(o1) & 0xFFFFFFFF) == (M >> 12) + 1, "ObjSpan: instance_size (+0x54) from vtable->klass");
  const DWORD o2 = M + 0x1000; RD(o2) = vArr; RD(o2 + 8) = 1000;               // 0x10 + 1000 * 12 = 12016 bytes
  Chk(ObjSpanCore(o2) == RddSpan(o2, 0x10 + 1000 * 12) && (ObjSpanCore(o2) & 0xFFFFFFFF) == (M >> 12) + 3, "ObjSpan: array header + max_length (+8) * element size (+0x5C)");
  RD(o2 + 4) = M + 0x5000; *(mem + 0x210) = 2;                                  // a rank-2 array: bounds after the elements
  Chk(ObjSpanCore(o2) == RddSpan(o2, 0x10 + 1000 * 12 + 16), "ObjSpan: rank-2 array adds its bounds");
  RD(o2 + 4) = 0; *(mem + 0x210) = 1;
  const DWORD o3 = M + 0x3FF8; RD(o3) = vStr; RD(o3 + 4) = 5;                  // 8 + 10 bytes over the 0x4000 edge
  Chk(ObjSpanCore(o3) == RddSpan(o3, 18) && (ObjSpanCore(o3) & 0xFFFFFFFF) == (M >> 12) + 4, "ObjSpan: string 8 + 2 * length");
  Chk(ObjSpanCore(0) == 0, "ObjSpan: null -> 0");
  // statics: runtime info with max domain 2, vtable for domain 1, data of class_size 0x30 at M + 0x2FF0
  const DWORD rti = M + 0x500, vt = M + 0x540;
  *(WORD*)(mem + 0x500) = 2; RD(rti + 4 + 4 * 1) = vt; RD(vt + 0xC) = M + 0x2FF0; RD(kObj + 0x5C) = 0x30; RD(kObj + 0xB8) = rti;
  Chk(StaticSpanCore(kObj, 1) == RddSpan(M + 0x2FF0, 0x30) && (StaticSpanCore(kObj, 1) >> 32) == (M >> 12) + 2, "StaticSpan: vtable+0xC, class_size (+0x5C)");
  Chk(StaticSpanCore(kObj, 0) == 0 && StaticSpanCore(kObj, 3) == 0, "StaticSpan: no vtable in the domain / domain past the max -> 0");
  RD(kObj + 0x5C) = 0; Chk(StaticSpanCore(kObj, 1) == 0, "StaticSpan: class_size 0 -> 0");
  Chk(StaticSpanCore(kArr, 1) == 0, "StaticSpan: an array class has none");
  _aligned_free(mem);
  // spans the dirty set cannot see answer 0 (mempool statics): a plain block -> 0, a MEM_WRITE_WATCH block -> the span
  { BYTE* pl = (BYTE*)VirtualAlloc(NULL, 0x2000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    BYTE* ww = (BYTE*)VirtualAlloc(NULL, 0x2000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
    if (pl && ww) {
      const u64 sp = RddSpan((DWORD)(DWORD_PTR)pl + 0xFF0, 0x20), sw = RddSpan((DWORD)(DWORD_PTR)ww + 0xFF0, 0x20);
      Chk(RddSpanWatched(sp) == 0, "RdDirty: a span in memory without write watch -> 0 (re-read every tick)");
      Chk(RddSpanWatched(sw) == sw && RddSpanWatched(sw) == sw, "RdDirty: a span in a write-watch block -> the span (probe, then the table)");
      Chk(RddSpanWatched(0) == 0, "RdDirty: span 0 stays 0");
    } else Chk(false, "RdDirty: span blocks");
    if (pl) VirtualFree(pl, 0, MEM_RELEASE);
    if (ww) VirtualFree(ww, 0, MEM_RELEASE);
    g_rdWrN = 0; }
  g_gwwOwn = own0;
}
