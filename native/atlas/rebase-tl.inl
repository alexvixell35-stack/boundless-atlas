// G-690 (docs/022 §8.5, §8.7.8 item 7): locals of yielded script tasks. [Rebase] TaskLocals=1.
//
// A yielded task is its interpreter task state (0x150 bytes): depth at +0x140, one saved cell per depth 0..depth at
// +0x3C + 4 * depth; cell +0x00 RuntimeMethod*, +0x04 MonoMethod* (= RuntimeMethod +0x08), +0x20 arena base, +0x24 arena
// size (word RuntimeMethod +0x38), +0x28 this [verified: the frame save 0xE53620 writes exactly these, s3 docs/130 §1.6].
// Enumeration: two entry hooks keep a set of task states. The frame save 0xE53620 (cdecl, arg 1 = state) adds the state;
// the state free 0xE52DD0 (cdecl, arg 1 = state; frees the saved cells and the state, six callers, all in the
// interpreter) removes it [verified bytes]. The resume frees the cells through 0xE535E0, which zeroes every slot
// (0xE53605), so a resumed state has slot 0 == 0 and is skipped by the scan; it stays in the set until it yields again
// or is freed. Owner: at the save the running task is the one RunTask 0xD7F000 named: host = [0x11EE514], host +0xBC8
// points at the task record's state pointer, host +0xBD0/+0xBD4 hold the task's 64-bit object id [verified bytes
// 0xD70830, 0xD7F019-0xD7F02C, 0xD70F60]; an id is kept only when that pointer names the state being saved.
// Both hooks go in before the first world load (a state that yielded before the save hook would be missed), all or none.
// The scan: every cell's arena block [+0x20, +0x20 + size) in 4-byte steps for the §8.5 pattern: x and z in the window
// 8 bytes apart, both normal floats (0 and denormals are counters, not positions [inferred]), y finite and |y| < 8192
// [inferred: no terrain or level height reaches it]. Each cell is typed (below): a Vector3 in a typed slot
// is shifted by the slide (TlGate, TlCommit), a hit in an unknown layout is reported and the hub waits (Rebase.cs TaskLocalsWait).

static int g_tlOn;                 // [Rebase] TaskLocals (default 0)
static int g_tlComplete;           // both hooks in, before the first world load
static SRWLOCK g_tlLock = SRWLOCK_INIT;
static DWORD* g_tlSet; static DWORD* g_tlId; static int g_tlCap, g_tlN, g_tlDel;   // open addressing: state 0 empty, 1 deleted; id lo, hi per slot
static volatile LONG g_tlFull;     // an insert found no memory: the set is incomplete until the next world load
static LONG g_tlAdds, g_tlDels, g_tlScans;
struct TlHit { DWORD st, idLo, idHi; int depth, off, hits; DWORD x, y, z; char name[48]; char why[24]; };
enum { kTlHitCap = 64, kTlMaxDepth = 62 };   // record array limit 0x3F (0xE56290): depth 0..62
static TlHit g_tlHit[kTlHitCap]; static int g_tlHitN, g_tlTasks, g_tlFrames, g_tlBad, g_tlYielded;
static const DWORD kTlSave = 0x00E53620, kTlFree = 0x00E52DD0, kTlHostPP = 0x011EE514;
static const BYTE kTlSave8[8] = { 0x83, 0xEC, 0x08, 0x8B, 0x4C, 0x24, 0x0C, 0x8B };   // sub esp,8; mov ecx,[esp+0xC]
static const BYTE kTlFree8[8] = { 0x53, 0x55, 0x8B, 0x6C, 0x24, 0x0C, 0x33, 0xDB };   // push ebx; push ebp; mov ebp,[esp+0xC]
static const struct { DWORD a; BYTE n; BYTE b[8]; const char* what; } kTlShape[] = {
  { 0x00D70830, 6, { 0x8B, 0x0D, 0x14, 0xE5, 0x1E, 0x01 }, "TL host = [0x11EE514] (sleep icall)" },
  { 0x00D7F019, 6, { 0x89, 0xB5, 0xC8, 0x0B, 0x00, 0x00 }, "TL RunTask: host +0xBC8 = task record +8" },
  { 0x00D7F023, 6, { 0x89, 0x8D, 0xD0, 0x0B, 0x00, 0x00 }, "TL RunTask: host +0xBD0 = task id low" },
  { 0x00D7F02C, 6, { 0x89, 0x95, 0xD4, 0x0B, 0x00, 0x00 }, "TL RunTask: host +0xBD4 = task id high" },
  { 0x00E5363C, 4, { 0x8D, 0x4C, 0x81, 0x3C }, "TL save: cell slot state +0x3C + 4 * depth" },
  { 0x00E536D9, 2, { 0x89, 0x3E }, "TL save: cell +0 RuntimeMethod" },
  { 0x00E536EA, 7, { 0x0F, 0xB7, 0x47, 0x38, 0x89, 0x46, 0x24 }, "TL save: cell +0x24 = word RuntimeMethod +0x38" },
  { 0x00E536F8, 3, { 0x89, 0x4E, 0x20 }, "TL save: cell +0x20 arena base" },
  { 0x00E53605, 2, { 0x89, 0x2E }, "TL resume free: slot zeroed" },
};

static DWORD TlHash(DWORD p, int cap) { return (p * 2654435761u) & (DWORD)(cap - 1); }
static bool TlGrow() {   // rebuild at twice the live count (tombstones dropped)
  int c = g_tlCap ? g_tlCap : 4096; while ((g_tlN + 1) * 2 >= c) c *= 2;
  DWORD* s = (DWORD*)calloc((size_t)c, 4); DWORD* id = (DWORD*)calloc((size_t)c * 2, 4);
  if (!s || !id) { free(s); free(id); return false; }
  for (int i = 0; i < g_tlCap; i++) { DWORD v = g_tlSet[i]; if (v > 1) { DWORD k = TlHash(v, c); while (s[k]) k = (k + 1) & (c - 1); s[k] = v; id[2 * k] = g_tlId[2 * i]; id[2 * k + 1] = g_tlId[2 * i + 1]; } }
  free(g_tlSet); free(g_tlId); g_tlSet = s; g_tlId = id; g_tlCap = c; g_tlDel = 0;
  return true;
}
static void TlIns(DWORD st, DWORD lo, DWORD hi) {
  if (st <= 1) return;
  if (g_tlCap) { DWORD k = TlHash(st, g_tlCap);   // already in: refresh the owner when this save names one
    for (int i = 0; i < g_tlCap && g_tlSet[k]; i++, k = (k + 1) & (g_tlCap - 1)) if (g_tlSet[k] == st) { if (lo | hi) { g_tlId[2 * k] = lo; g_tlId[2 * k + 1] = hi; } return; } }
  if ((g_tlN + g_tlDel + 1) * 2 >= g_tlCap && !TlGrow()) { InterlockedExchange(&g_tlFull, 1); return; }
  DWORD k = TlHash(st, g_tlCap); while (g_tlSet[k] > 1) k = (k + 1) & (g_tlCap - 1);
  if (g_tlSet[k] == 1) g_tlDel--;
  g_tlSet[k] = st; g_tlId[2 * k] = lo; g_tlId[2 * k + 1] = hi; g_tlN++; g_tlAdds++;
}
static void TlDel(DWORD st) {
  if (!g_tlCap || st <= 1) return;
  DWORD k = TlHash(st, g_tlCap);
  for (int i = 0; i < g_tlCap && g_tlSet[k]; i++, k = (k + 1) & (g_tlCap - 1))
    if (g_tlSet[k] == st) { g_tlSet[k] = 1; g_tlId[2 * k] = g_tlId[2 * k + 1] = 0; g_tlN--; g_tlDel++; g_tlDels++; return; }
}
static void TlClear() { free(g_tlSet); free(g_tlId); g_tlSet = g_tlId = NULL; g_tlCap = g_tlN = g_tlDel = 0; InterlockedExchange(&g_tlFull, 0); }

// hook bodies: EntryHook calls them after pushad / pushfd: [0] return into the stub, [1] flags, [2..9] registers,
// [10] the caller's return address, [11] the first argument (the state)
static void TlOwner(DWORD st, DWORD* lo, DWORD* hi) {
  *lo = *hi = 0;
  __try { const DWORD h = RD(kTlHostPP); if (h) { const DWORD p = RD(h + 0xBC8); if (p && RD(p) == st) { *lo = RD(h + 0xBD0); *hi = RD(h + 0xBD4); } } }
  __except (EXCEPTION_EXECUTE_HANDLER) { *lo = *hi = 0; }
}
static void __cdecl TlOnSave() {
  const DWORD st = ((DWORD*)_AddressOfReturnAddress())[11]; DWORD lo, hi; TlOwner(st, &lo, &hi);
  AcquireSRWLockExclusive(&g_tlLock); TlIns(st, lo, hi); ReleaseSRWLockExclusive(&g_tlLock);
}
static void __cdecl TlOnFree() {
  const DWORD st = ((DWORD*)_AddressOfReturnAddress())[11];
  AcquireSRWLockExclusive(&g_tlLock); TlDel(st); ReleaseSRWLockExclusive(&g_tlLock);
}

// ---- the typed frame layout (docs/022 §8.5, Steam 1.67) ----
// A saved cell's arena block [+0x20, +0x20 + size) is four areas, in this order [verified: push 0xE563FD-0xE5642B]:
// args (u16 RuntimeMethod +0x3E bytes), eval stack (u16 +0x34, 8-byte slots), vt stack (u16 +0x36), locals (u16 +0x3C);
// the four add up to the u16 at +0x38 (0xE63D2F). Local i sits at locals + RuntimeMethod+0x20 [i], arg i at args +
// RuntimeMethod+0x1C [i] (u32 arrays the transform fills, ldloc / ldarg operands are copied from them: 0xE6492A-0xE649DC,
// 0xE649D6-0xE64A7D). Types: local i = MonoMethodHeader (MonoMethod +0x20) +0x18 [i], count u16 +0x10; arg i =
// MonoMethodSignature (MonoMethod +0xC) +0x10 [i], count u16 +4, which must equal u16 RuntimeMethod +0x40 [inferred].
// MonoType: +0 class (value type), dword +4 attrs (bit 30 byref, 0x10 static), byte +6 element type. MonoClass: +0x14
// flags (0x8 value type, 0x10 enum), +0x34 name, +0x38 namespace, +0x68 field count, +0x88 fields (0x1C each: +0 type,
// +8 offset incl. the 4-byte object header, +0xC name). An object is vtable (+0, whose +0 is the class) then its fields:
// a boxed value starts at +4 (unbox 0xE5661B). Live untyped parts: eval base .. + 8 * cell +0xC, vt base .. + cell +0x10
// [verified: save 0xE536A3-0xE536DB]. Past those tops a slot is dead (rewritten before it is read again [inferred]).
// A Sims3.SimIFace.Vector3 (or a Matrix44's pos row) in a typed slot with x, z in the window is shifted by the slide;
// a pattern hit that overlaps a slot whose type is not known (generic instance, live eval / vt stack, a cell whose sizes
// or arrays do not add up) is an unknown layout: the hub waits for it (crash-guard ceiling) and logs why.
struct TlSlot { DWORD a, x0, z0; int kind; };   // kind 0 local, 1 arg, 2 field of a struct local / arg, 3 boxed
static int g_tlBack;   // slots the last round trip moved there and back
static TlSlot* g_tlSl; static int g_tlSlN, g_tlSlCap, g_tlSlK[4], g_tlSlTasks, g_tlLook, g_tlUnkHits;
static const char* const kTlKind[4] = { "locals", "args", "in structs", "boxed" };

static bool TlPos(const Win& w, DWORD x, DWORD y, DWORD z) {
  const DWORD ex = x & 0x7F800000u, ez = z & 0x7F800000u, ey = y & 0x7F800000u;
  if (!ex || ex == 0x7F800000u || !ez || ez == 0x7F800000u || ey == 0x7F800000u) return false;   // x, z normal; y finite
  float fx, fy, fz; memcpy(&fx, &x, 4); memcpy(&fy, &y, 4); memcpy(&fz, &z, 4);
  return fy > -8192.0f && fy < 8192.0f && In(w, fx, fz);
}
static bool TlClass(DWORD k, const char* name) {   // Sims3.SimIFace.<name>
  const DWORD n = RD(k + 0x34), s = RD(k + 0x38);
  return n && s && !strcmp((const char*)(DWORD_PTR)n, name) && !strcmp((const char*)(DWORD_PTR)s, "Sims3.SimIFace");
}
// a Vector3 at a: kept when it holds a window position (the same test as the pattern), once per address
static void TlAdd(DWORD a, int kind, const Win& w) {
  if (!TlPos(w, RD(a), RD(a + 4), RD(a + 8))) return;
  for (int i = 0; i < g_tlSlN; i++) if (g_tlSl[i].a == a) return;   // a box two locals share
  if (g_tlSlN == g_tlSlCap) { const int c = g_tlSlCap ? 2 * g_tlSlCap : 256; TlSlot* p = (TlSlot*)realloc(g_tlSl, (size_t)c * sizeof(TlSlot)); if (!p) { InterlockedExchange(&g_tlFull, 1); return; } g_tlSl = p; g_tlSlCap = c; }
  TlSlot& s = g_tlSl[g_tlSlN++]; s.a = a; s.x0 = RD(a); s.z0 = RD(a + 8); s.kind = kind; g_tlSlK[kind]++;
}
static int TlValue(DWORD t, DWORD a, int depth, const Win& w, int kind);
// a value of class k at a: 1 layout known (its Vector3s added), 0 unknown
static int TlStruct(DWORD k, DWORD a, int depth, const Win& w, int kind) {
  if (!k) return 0;
  if (RD(k + 0x14) & 0x10) return 1;   // enum
  if (TlClass(k, "Vector3")) { TlAdd(a, kind, w); return 1; }
  if (depth >= 4) return 0;
  const int n = (int)RD(k + 0x68); const DWORD f = RD(k + 0x88);
  if (n < 0 || n > 4096 || (n && !f)) return 0;
  const bool mat = TlClass(k, "Matrix44");
  const int fk = kind == 3 ? 3 : 2; int ok = 1;
  for (int i = 0; i < n; i++) {
    const DWORD fe = f + 0x1C * i, ft = RD(fe);
    if (!ft || (RD(ft + 4) & 0x10)) continue;   // static: not in the value
    const DWORD at = a + RD(fe + 8) - 4;
    if (mat) { const DWORD nm = RD(fe + 0xC); if (nm && !strcmp((const char*)(DWORD_PTR)nm, "pos")) TlAdd(at, fk, w); }   // the pos row (x, y, z, w)
    if (!TlValue(ft, at, depth + 1, w, fk)) ok = 0;
  }
  return ok;
}
static int TlValue(DWORD t, DWORD a, int depth, const Win& w, int kind) {
  if (!t) return 0;
  if (RD(t + 4) & 0x40000000u) return 1;   // byref: points at storage its own holder shifts
  const BYTE e = *(const volatile BYTE*)(DWORD_PTR)(t + 6);
  if ((e >= 0x02 && e <= 0x0E) || e == 0x0F || e == 0x14 || e == 0x18 || e == 0x19 || e == 0x1B || e == 0x1D) return 1;   // primitives, string, pointers, arrays
  if (e == 0x12 || e == 0x1C) {   // class, object: a boxed value type is walked in its box
    const DWORD o = RD(a), vt = o ? RD(o) : 0, k = vt ? RD(vt) : 0;
    if (k && (RD(k + 0x14) & 8)) return TlStruct(k, o + 4, depth, w, 3);
    return 1;   // a reference: a heap holder (the managed walk), not this frame's
  }
  if (e == 0x11) return TlStruct(RD(t), a, depth, w, kind);
  return 0;   // generic instance, type variables, typedref, anything else
}
struct TlGap { DWORD lo, hi; char why[24]; };   // an arena range whose type is not known
enum { kTlGapCap = 32 };
// one cell: the typed slots go to g_tlSl; the unknown ranges to g; returns the count, -1 when the whole cell is unknown
static int TlCell(DWORD c, DWORD base, DWORD size, const Win& w, TlGap* g, char* why) {
  const DWORD rm = RD(c), mm = RD(c + 4);
  const DWORD A = RD(rm + 0x3E) & 0xFFFF, E = RD(rm + 0x34) & 0xFFFF, V = RD(rm + 0x36) & 0xFFFF, L = RD(rm + 0x3C) & 0xFFFF;
  if (A + E + V + L != size) { strcpy(why, "area sizes"); return -1; }
  if (RD(rm + 0x24) || (RD(rm + 0x44) & 0x100)) { strcpy(why, "native body"); return -1; }
  const DWORD eu = 8 * RD(c + 0xC), vu = RD(c + 0x10);
  if (eu > E || vu > V) { strcpy(why, "stack tops"); return -1; }
  int n = 0;
  auto gap = [&](DWORD lo, DWORD hi, const char* s, int i, int e) { if (lo >= hi) return; if (n == kTlGapCap) { n = -1; return; } if (n < 0) return;
    g[n].lo = lo; g[n].hi = hi; if (i < 0) strcpy(g[n].why, s); else sprintf_s(g[n].why, sizeof g[n].why, "%s %d type 0x%02X", s, i, e); n++; };
  gap(A, A + eu, "eval stack", -1, 0);
  gap(A + E, A + E + vu, "vt stack", -1, 0);
  const DWORD hdr = L ? RD(mm + 0x20) : 0, lo = RD(rm + 0x20);
  if (L && (!hdr || !lo)) { strcpy(why, "no local types"); return -1; }
  const int nl = L ? (int)(RD(hdr + 0x10) & 0xFFFF) : 0;
  for (int i = 0; i < nl && n >= 0; i++) {
    const DWORD t = RD(hdr + 0x18 + 4 * i), off = RD(lo + 4 * i), end = i + 1 < nl ? RD(lo + 4 * (i + 1)) : L;
    if (off >= L || end > L || end < off) { strcpy(why, "local offsets"); return -1; }
    if (!TlValue(t, base + A + E + V + off, 0, w, 0)) gap(A + E + V + off, A + E + V + end, "local", i, t ? *(const volatile BYTE*)(DWORD_PTR)(t + 6) : 0);
  }
  const DWORD sig = RD(mm + 0xC), ao = RD(rm + 0x1C);
  const int np = sig ? (int)(RD(sig + 4) & 0xFFFF) : -1;
  if (A && (np < 0 || np != (int)(RD(rm + 0x40) & 0xFFFF) || (np && !ao))) { strcpy(why, "arg types"); return -1; }
  for (int i = 0; i < np && A && n >= 0; i++) {
    const DWORD t = RD(sig + 0x10 + 4 * i), off = RD(ao + 4 * i), end = i + 1 < np ? RD(ao + 4 * (i + 1)) : A;
    if (off >= A || end > A || end < off) { strcpy(why, "arg offsets"); return -1; }
    if (!TlValue(t, base + off, 0, w, 1)) gap(off, end, "arg", i, t ? *(const volatile BYTE*)(DWORD_PTR)(t + 6) : 0);
  }
  if (n < 0) strcpy(why, "too many unknown slots");
  return n;
}
// one state: -2 not yielded (slots zeroed), -1 not the save's cells, else the pattern hits in an unknown layout (the
// first goes to *h). The typed slots go to g_tlSl, look-alikes in known non-position slots to g_tlLook.
static int TlScanState(DWORD st, const Win& w, TlHit* h, int* frames) {
  if (!RD(st + 0x3C)) return -2;   // fresh or running (the resume zeroed the slots): not yielded
  const int depth = (int)RD(st + 0x140);
  if (depth < 0 || depth > kTlMaxDepth) return -1;
  int hits = 0;
  for (int d = 0; d <= depth; d++) {
    const DWORD c = RD(st + 0x3C + 4 * d); if (!c) return -1;
    const DWORD rm = RD(c), size = RD(c + 0x24);
    if (!rm || RD(rm + 8) != RD(c + 4) || (RD(rm + 0x38) & 0xFFFF) != size) return -1;
  }
  for (int d = 0; d <= depth; d++) {
    const DWORD c = RD(st + 0x3C + 4 * d), size = RD(c + 0x24), base = RD(c + 0x20);
    (*frames)++;
    if (!base || size < 12) continue;
    const int s0 = g_tlSlN;
    TlGap g[kTlGapCap]; char why[24] = "";
    const int ng = TlCell(c, base, size, w, g, why);
    for (DWORD off = 0; off + 12 <= size; off += 4) {
      const DWORD x = RD(base + off), y = RD(base + off + 4), z = RD(base + off + 8);
      if (!TlPos(w, x, y, z)) continue;
      const char* uw = ng < 0 ? why : NULL;
      for (int k = 0; k < ng && !uw; k++) if (off < g[k].hi && off + 12 > g[k].lo) uw = g[k].why;
      if (!uw) { bool typed = false; for (int k = s0; k < g_tlSlN && !typed; k++) typed = g_tlSl[k].a == base + off; if (!typed) g_tlLook++; continue; }
      if (!hits++) {
        h->st = st; h->depth = d; h->off = (int)off; h->x = x; h->y = y; h->z = z; h->name[0] = 0; strcpy_s(h->why, sizeof h->why, uw);
        const DWORD mm = RD(c + 4), nm = mm ? RD(mm + 0x18) : 0;   // MonoMethod +0x18 name [verified 0xE5358E-0xE53591]
        if (nm) { int k = 0; for (; k < 47; k++) { const char ch = *(const volatile char*)(DWORD_PTR)(nm + k); if (!ch) break; h->name[k] = ch >= 32 && ch < 127 ? ch : '_'; } h->name[k] = 0; }
      }
    }
  }
  return hits;
}
// the scan of every state in the set: tasks with a hit in an unknown layout (also past kTlHitCap), < 0 refused; the
// typed slots of every task are in g_tlSl (g_tlSlTasks tasks)
static int TlScanAll(const Win& w) {
  g_tlHitN = g_tlTasks = g_tlFrames = g_tlBad = g_tlYielded = 0; g_tlScans++;
  g_tlSlN = g_tlSlTasks = g_tlLook = g_tlUnkHits = 0; memset(g_tlSlK, 0, sizeof g_tlSlK);
  if (g_tlFull) return -3;
  AcquireSRWLockShared(&g_tlLock);
  for (int i = 0; i < g_tlCap; i++) {
    const DWORD st = g_tlSet[i]; if (st <= 1) continue;
    TlHit h; int fr = 0, r; const int s0 = g_tlSlN, k0[4] = { g_tlSlK[0], g_tlSlK[1], g_tlSlK[2], g_tlSlK[3] }, l0 = g_tlLook;
    __try { r = TlScanState(st, w, &h, &fr); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -1; }
    if (r < 0) { g_tlSlN = s0; memcpy(g_tlSlK, k0, sizeof k0); g_tlLook = l0; }   // a state that is not the save's adds nothing
    if (r == -2) continue;
    if (r == -1) { g_tlBad++; continue; }   // not the save's cells: not a yielded state (every save writes them all)
    g_tlYielded++; g_tlFrames += fr; if (g_tlSlN > s0) g_tlSlTasks++;
    if (r > 0) { g_tlUnkHits += r; if (g_tlHitN < kTlHitCap) { h.idLo = g_tlId[2 * i]; h.idHi = g_tlId[2 * i + 1]; h.hits = r; g_tlHit[g_tlHitN++] = h; } g_tlTasks++; }
  }
  ReleaseSRWLockShared(&g_tlLock);
  if (g_tlFull) return -3;
  return g_tlTasks;
}
// the slide (Session, sim thread, no yield inside): the typed slots found at the gate. Mode 2 counts; a round trip shifts
// each exact slot there and back and compares the bits (inexact ones stay as read); a one-way slide writes them at the
// commit (TlCommit). Returns the mismatches: an unknown layout at the gate (the hub's last scan was clean), a scan that
// failed or a round trip that did not come back.
static int TlGate(const Win& w, float dx, float dz, int oneWay) {
  if (!g_tlOn || !g_tlComplete) { g_tlSlN = 0; Log("task locals: off (TaskLocals=0 or hooks not in): yielded script tasks not shifted"); return 0; }
  int r = -2; __try { r = TlScanAll(w); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -2; }
  if (r < 0) { g_tlSlN = 0; Log("ERROR task locals: scan %s at the gate (code %d)", r == -3 ? "incomplete (task set full)" : "fault", r); return 1; }
  if (r > 0) { g_tlSlN = 0; Log("ERROR task locals: %d yielded tasks hold a window position in an unknown frame layout at the gate (first: method %s, %s)", r, g_tlHit[0].name, g_tlHit[0].why); return 1; }
  if (oneWay == 2) { Log("task locals: slide-check: %d slots would shift (%d locals, %d args, %d in structs, %d boxed) in %d tasks, %d frames; look-alikes %d", g_tlSlN, g_tlSlK[0], g_tlSlK[1], g_tlSlK[2], g_tlSlK[3], g_tlSlTasks, g_tlFrames, g_tlLook); g_tlSlN = 0; return 0; }
  if (oneWay) return 0;
  int back = 0, inexact = 0, bad = 0;
  for (int i = 0; i < g_tlSlN; i++) {
    const TlSlot& s = g_tlSl[i]; float x, z; memcpy(&x, &s.x0, 4); memcpy(&z, &s.z0, 4);
    if (!Exact(x, dx) || !Exact(z, dz)) { inexact++; continue; }
    __try {
      *(volatile float*)(DWORD_PTR)s.a = Sh(x, dx); *(volatile float*)(DWORD_PTR)(s.a + 8) = Sh(z, dz);
      const float x1 = *(volatile float*)(DWORD_PTR)s.a, z1 = *(volatile float*)(DWORD_PTR)(s.a + 8);
      *(volatile float*)(DWORD_PTR)s.a = Sh(x1, -dx); *(volatile float*)(DWORD_PTR)(s.a + 8) = Sh(z1, -dz);
      if (RD(s.a) == s.x0 && RD(s.a + 8) == s.z0 && Bits(x1) == Bits(Sh(x, dx)) && Bits(z1) == Bits(Sh(z, dz))) back++; else { bad++; RD(s.a) = s.x0; RD(s.a + 8) = s.z0; }
    } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { bad++; }
  }
  g_tlBack = back;
  Log("task locals: shifted %d of %d slots there and back (%d locals, %d args, %d in structs, %d boxed) in %d tasks, %d frames; inexact left %d, mismatches %d, look-alikes %d",
      back, g_tlSlN, g_tlSlK[0], g_tlSlK[1], g_tlSlK[2], g_tlSlK[3], g_tlSlTasks, g_tlFrames, inexact, bad, g_tlLook);
  g_tlSlN = 0;
  return bad;
}
// one-way commit: every slot the gate found moves by the step (Sh: the float nearest to v + d, as every holder)
static void TlCommit(const Win& w, float dx, float dz) {
  if (!g_tlOn || !g_tlComplete) return;
  int moved = 0, bad = 0, dropped = 0; const Win nw = { w.x0 + dx, w.x1 + dx, w.z0 + dz, w.z1 + dz };
  for (int i = 0; i < g_tlSlN; i++) {
    const TlSlot& s = g_tlSl[i]; float x, z; memcpy(&x, &s.x0, 4); memcpy(&z, &s.z0, 4);
    __try {
      if (RD(s.a) != s.x0 || RD(s.a + 8) != s.z0) { bad++; continue; }   // changed since the gate: nothing runs between, so never
      const float x1 = Sh(x, dx), z1 = Sh(z, dz);
      *(volatile float*)(DWORD_PTR)s.a = x1; *(volatile float*)(DWORD_PTR)(s.a + 8) = z1;
      if (RD(s.a) == Bits(x1) && RD(s.a + 8) == Bits(z1)) moved++; else bad++;
      if (!In(nw, x1, z1)) dropped++;
    } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { bad++; }
  }
  Log("task locals: shifted %d of %d slots (%d locals, %d args, %d in structs, %d boxed) in %d tasks, %d frames; dropped column %d, errors %d, look-alikes %d",
      moved, g_tlSlN, g_tlSlK[0], g_tlSlK[1], g_tlSlK[2], g_tlSlK[3], g_tlSlTasks, g_tlFrames, dropped, bad, g_tlLook);
  g_tlSlN = 0;
}
// icall TaskLocals(op, i): op 0 scans (tasks with a hit in an unknown layout; -1 off, -2 fault, -3 set incomplete).
// i = -1: 1 yielded tasks scanned, 2 frames, 3 states skipped as not yielded-shaped, 4 typed slots in the window (the
// slide shifts them), 5 look-alikes in known non-position slots. i = hit index: 1 state, 2 owner id low, 3 high, 4 frame
// depth, 5 cell offset, 6 x bits, 7 y bits, 8 z bits, 9 hits in the task, 100 + k character k of the method name,
// 200 + k character k of why the layout is unknown
static float __cdecl IcWindow(int i);
static int __cdecl IcTaskLocals(int op, int i) {
  if (!g_tlOn || !g_tlComplete) return -1;
  if (op == 0) {
    Win w = { IcWindow(0), IcWindow(1), IcWindow(2), IcWindow(3) };
    if (!(w.x1 > w.x0) || !(w.z1 > w.z0)) return -1;   // no world
    int r = -2; __try { r = TlScanAll(w); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -2; }
    return r;
  }
  if (i == -1) return op == 1 ? g_tlYielded : op == 2 ? g_tlFrames : op == 3 ? g_tlBad : op == 4 ? g_tlSlN : op == 5 ? g_tlLook : 0;
  if (i < 0 || i >= g_tlHitN) return 0;
  const TlHit& h = g_tlHit[i];
  if (op >= 100 && op < 148) return (int)(unsigned char)h.name[op - 100];
  if (op >= 200 && op < 224) return (int)(unsigned char)h.why[op - 200];
  switch (op) { case 1: return (int)h.st; case 2: return (int)h.idLo; case 3: return (int)h.idHi; case 4: return h.depth; case 5: return h.off;
    case 6: return (int)h.x; case 7: return (int)h.y; case 8: return (int)h.z; case 9: return h.hits; }
  return 0;
}

static void TlBoot(const wchar_t* ini, bool (*readable)(DWORD, SIZE_T)) {
  g_tlOn = (int)GetPrivateProfileIntW(L"Rebase", L"TaskLocals", 0, ini) == 1;
  const int n = (int)(sizeof kTlShape / sizeof kTlShape[0]); int ok = 0; const char* first = NULL;
  for (int i = 0; i < n; i++) { const bool m = readable(kTlShape[i].a, kTlShape[i].n) && !memcmp((const void*)(DWORD_PTR)kTlShape[i].a, kTlShape[i].b, kTlShape[i].n); ok += m; if (!m && !first) first = kTlShape[i].what; }
  if (!g_tlOn) { Log("G-690 task locals: TaskLocals=0, sites %d/%d (slides do not scan yielded script tasks)", ok, n); return; }
  const bool early = g_loadHookOn && g_loadResets == 0;
  int f = 0, s = 0;
  if (ok == n && early) {
    f = readable(kTlFree, 8) ? EntryHook(kTlFree, kTlFree8, 6, TlOnFree, NULL) : 0;   // first: a free hook alone only removes
    s = f == 1 && readable(kTlSave, 8) ? EntryHook(kTlSave, kTlSave8, 7, TlOnSave, NULL) : 0;
  }
  g_tlComplete = f == 1 && s == 1;
  // shortcut: a free hook left in after the save hook failed only deletes from an empty set (harmless); unhook if it ever matters
  if (!g_tlComplete) { Log("G-690 task locals off: sites %d/%d (first mismatch: %s), hooks free %d save %d, before the first world load %d", ok, n, first ? first : "none", f, s, early ? 1 : 0); g_tlOn = 0; return; }
  Log("G-690 task locals on: TaskLocals=1, sites %d/%d, hooks frame save 0x%08lX and state free 0x%08lX in (typed slots shift with the slide; a hit in an unknown frame layout waits)", ok, n, kTlSave, kTlFree);
}

// offline: the typed layout. One frame with args (Vector3), live / dead eval and vt stack, locals Vector3, three floats,
// a struct holding a Vector3, an object holding a boxed Vector3, a Matrix44 (pos row), a generic instance and a byref
static void SelfCheckTlTyped() {
  BYTE* mem = (BYTE*)calloc(1, 0x2000); const DWORD M = (DWORD)(DWORD_PTR)mem;
  auto str = [&](DWORD at, const char* s) { memcpy((void*)(DWORD_PTR)at, s, strlen(s) + 1); return at; };
  const DWORD sNs = str(M + 0x1800, "Sims3.SimIFace"), sV3 = str(M + 0x1820, "Vector3"), sV4 = str(M + 0x1830, "Vector4"), sM = str(M + 0x1840, "Matrix44"),
    sHp = str(M + 0x1850, "HoldsPos"), sPos = str(M + 0x1860, "pos"), sAt = str(M + 0x1868, "at"), sRun = str(M + 0x1870, "Run");
  // classes (0x90 each) and types (8 each)
  const DWORD kV3 = M + 0x000, kV4 = M + 0x090, kM = M + 0x120, kS = M + 0x1B0;
  const DWORD tV3 = M + 0x400, tF = M + 0x408, tV4 = M + 0x410, tM = M + 0x418, tS = M + 0x420, tObj = M + 0x428, tGen = M + 0x430, tRef = M + 0x438, tI4 = M + 0x440;
  auto cls = [&](DWORD k, DWORD nm, DWORD ns) { RD(k + 0x14) = 8; RD(k + 0x34) = nm; RD(k + 0x38) = ns; };
  auto typ = [&](DWORD t, DWORD data, BYTE e, DWORD attrs) { RD(t) = data; RD(t + 4) = attrs; *(BYTE*)(DWORD_PTR)(t + 6) = e; };
  cls(kV3, sV3, sNs); cls(kV4, sV4, sNs); cls(kM, sM, sNs); cls(kS, sHp, sNs + 6);   // HoldsPos in namespace "SimIFace": not ours by name
  typ(tV3, kV3, 0x11, 0); typ(tF, 0, 0x0C, 0); typ(tV4, kV4, 0x11, 0); typ(tM, kM, 0x11, 0); typ(tS, kS, 0x11, 0); typ(tObj, 0, 0x1C, 0);
  typ(tGen, 0, 0x15, 0); typ(tRef, kV3, 0x11, 0x40000000u); typ(tI4, 0, 0x08, 0);
  // fields (0x1C each): Vector4 x y z w floats; Matrix44 at, pos (Vector4); HoldsPos int, Vector3 p, static Vector3
  const DWORD fV4 = M + 0x500, fM = M + 0x580, fS = M + 0x5C0, tStatic = M + 0x448;
  typ(tStatic, kV3, 0x11, 0x10);
  for (int i = 0; i < 4; i++) { RD(fV4 + 0x1C * i) = tF; RD(fV4 + 0x1C * i + 8) = 4 + 4 * i; }
  RD(kV4 + 0x68) = 4; RD(kV4 + 0x88) = fV4;
  RD(fM) = tV4; RD(fM + 8) = 4; RD(fM + 0xC) = sAt; RD(fM + 0x1C) = tV4; RD(fM + 0x1C + 8) = 4 + 16; RD(fM + 0x1C + 0xC) = sPos;
  RD(kM + 0x68) = 2; RD(kM + 0x88) = fM;
  RD(fS) = tI4; RD(fS + 8) = 4; RD(fS + 0x1C) = tV3; RD(fS + 0x1C + 8) = 8; RD(fS + 0x38) = tStatic; RD(fS + 0x38 + 8) = 4;
  RD(kS + 0x68) = 3; RD(kS + 0x88) = fS;
  // the method: args 16 (arg 0 Vector3), eval 16, vt 16, locals 96
  const DWORD rm = M + 0x700, mm = M + 0x760, hdr = M + 0x7C0, sig = M + 0x800, lo = M + 0x840, ao = M + 0x880, c = M + 0x8C0, st = M + 0x900, ar = M + 0xA80, box = M + 0xC00, vt = M + 0xC20;
  const DWORD A = 16, E = 16, V = 16, L = 96, LB = A + E + V;
  auto w16 = [&](DWORD at, DWORD v) { *(WORD*)(DWORD_PTR)at = (WORD)v; };   // the area sizes are u16 side by side
  RD(rm + 8) = mm; w16(rm + 0x38, A + E + V + L); w16(rm + 0x3E, A); w16(rm + 0x34, E); w16(rm + 0x36, V); w16(rm + 0x3C, L); w16(rm + 0x40, 1); RD(rm + 0x20) = lo; RD(rm + 0x1C) = ao;
  RD(mm + 0xC) = sig; RD(mm + 0x18) = sRun; RD(mm + 0x20) = hdr;
  RD(sig + 4) = 1; RD(sig + 0x10) = tV3; RD(ao) = 0;
  const DWORD lt[] = { tV3, tF, tF, tF, tS, tObj, tM, tGen, tRef }, lof[] = { 0, 12, 16, 20, 24, 40, 44, 76, 88 };
  RD(hdr + 0x10) = 9; for (int i = 0; i < 9; i++) { RD(hdr + 0x18 + 4 * i) = lt[i]; RD(lo + 4 * i) = lof[i]; }
  RD(c) = rm; RD(c + 4) = mm; RD(c + 0x20) = ar; RD(c + 0x24) = A + E + V + L;
  RD(st + 0x140) = 0; RD(st + 0x3C) = c;
  RD(box) = vt; RD(vt) = kV3;   // the boxed Vector3: vtable -> class, payload at +4
  auto v3 = [&](DWORD a, float x, float y, float z) { float* f = (float*)(DWORD_PTR)a; f[0] = x; f[1] = y; f[2] = z; };
  v3(ar + 0, 5000.5f, 1.0f, 6000.25f);                // arg 0
  v3(ar + LB + 0, 4100.0f, 2.0f, 4200.0f);           // local 0
  v3(ar + LB + 12, 4300.0f, 3.0f, 4400.0f);          // locals 1-3: three floats (a look-alike)
  RD(ar + LB + 24) = 0x7FC00000u;                    // local 4: HoldsPos.n (NaN bits: no look-alike with local 3)
  v3(ar + LB + 24 + 4, 4500.0f, 4.0f, 4600.0f);      // local 4: HoldsPos.p (field offset 8 - header 4)
  RD(ar + LB + 40) = box; v3(box + 4, 4700.0f, 5.0f, 4800.0f);   // local 5: a boxed Vector3
  v3(ar + LB + 44 + 16, 4900.0f, 6.0f, 5100.0f);     // local 6: Matrix44 pos row
  RD(ar + LB + 88) = ar + LB + 0;                    // local 8: byref to local 0 (not followed)
  const Win w = { 4096, 8192, 4096, 8192 };
  TlHit h; int fr = 0;
  g_tlSlN = 0; g_tlLook = 0; memset(g_tlSlK, 0, sizeof g_tlSlK);
  Chk(TlScanState(st, w, &h, &fr) == 0 && g_tlSlN == 5 && g_tlSlK[0] == 1 && g_tlSlK[1] == 1 && g_tlSlK[2] == 2 && g_tlSlK[3] == 1 && g_tlLook == 1,
      "task locals typed: 5 slots (local, arg, struct field, Matrix44 pos, box), the float triple is a look-alike, no unknown hit");
  v3(ar + LB + 76, 4100.0f, 1.0f, 4100.0f); g_tlSlN = 0; g_tlLook = 0; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) >= 1 && !strcmp(h.why, "local 7 type 0x15"), "task locals typed: a generic-instance local is an unknown layout (why logged)");
  v3(ar + LB + 76, 0, 0, 0);
  v3(ar + A, 4100.0f, 1.0f, 4100.0f); RD(c + 0xC) = 1; g_tlSlN = 0; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) >= 1 && !strcmp(h.why, "eval stack"), "task locals typed: a live eval slot is an unknown layout");
  RD(c + 0xC) = 0; g_tlSlN = 0; g_tlLook = 0; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == 0 && g_tlLook == 3, "task locals typed: past the eval top the slot is dead (a look-alike)");
  v3(ar + A, 0, 0, 0);
  v3(ar + A + E, 4100.0f, 1.0f, 4100.0f); RD(c + 0x10) = 12; g_tlSlN = 0; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) >= 1 && !strcmp(h.why, "vt stack"), "task locals typed: a live vt-stack slot is an unknown layout");
  RD(c + 0x10) = 0; v3(ar + A + E, 0, 0, 0);
  RD(sig + 4) = 2; g_tlSlN = 0; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == 5 && !strcmp(h.why, "arg types"), "task locals typed: params that do not match the runtime method: the whole cell is unknown");
  RD(sig + 4) = 1;
  const DWORD x0 = RD(ar + LB), zv0 = RD(ar + LB + 8);
  v3(ar + LB, 0, 0, 0); g_tlSlN = 0; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == 0 && g_tlSlN == 4, "task locals typed: a zero Vector3 (unset, Vector3.Zero) is no position");
  RD(ar + LB) = x0; ((float*)(DWORD_PTR)ar)[LB / 4 + 1] = 2.0f; RD(ar + LB + 8) = zv0;
  // the slide: round trip there and back, then one-way at the commit
  DWORD* sS = g_tlSet; DWORD* sI = g_tlId; const int sCap = g_tlCap, sN = g_tlN, sD = g_tlDel; const LONG sF = g_tlFull; const int sOn = g_tlOn, sComp = g_tlComplete;
  g_tlSet = g_tlId = NULL; g_tlCap = g_tlN = g_tlDel = 0; g_tlFull = 0; g_tlOn = 1; g_tlComplete = 1;
  TlIns(st, 0, 0);
  BYTE before[A + E + V + L]; memcpy(before, (void*)(DWORD_PTR)ar, sizeof before); const DWORD b0 = RD(box + 4);
  Chk(TlGate(w, 2048.0f, 0.0f, 0) == 0 && !memcmp(before, (void*)(DWORD_PTR)ar, sizeof before) && RD(box + 4) == b0 && g_tlBack == 5, "task locals typed: round trip moved 5 slots there and back, bits as read");
  Chk(TlGate(w, 2048.0f, -1024.0f, 1) == 0 && g_tlSlN == 5, "task locals typed: one-way gate finds 5 slots");
  TlCommit(w, 2048.0f, -1024.0f);
  const float* fa = (const float*)(DWORD_PTR)ar;
  Chk(fa[0] == 7048.5f && fa[2] == 4976.25f && fa[LB / 4] == 6148.0f && fa[LB / 4 + 2] == 3176.0f && fa[(LB + 28) / 4] == 6548.0f && fa[(LB + 36) / 4] == 3576.0f
      && ((const float*)(DWORD_PTR)(box + 4))[0] == 6748.0f && fa[(LB + 60) / 4] == 6948.0f && fa[(LB + 68) / 4] == 4076.0f,
      "task locals typed: one-way commit shifted the local, arg, struct field, box and Matrix44 pos by the step");
  Chk(fa[(LB + 12) / 4] == 4300.0f && fa[(LB + 20) / 4] == 4400.0f && fa[(LB + 4) / 4] == 2.0f && RD(ar + LB + 88) == ar + LB, "task locals typed: look-alike floats, y and the byref untouched");
  Chk(g_tlSlN == 0, "task locals typed: the commit empties the slot list");
  TlClear(); free(g_tlSl); g_tlSl = NULL; g_tlSlCap = 0;
  g_tlSet = sS; g_tlId = sI; g_tlCap = sCap; g_tlN = sN; g_tlDel = sD; g_tlFull = sF; g_tlOn = sOn; g_tlComplete = sComp;
  free(mem);
}
// offline: fake states, cells, runtime methods and arenas
static void SelfCheckTl() {
  const int sOn = g_tlOn, sComp = g_tlComplete;
  BYTE* mem = (BYTE*)calloc(1, 0x1000); const DWORD M = (DWORD)(DWORD_PTR)mem;
  const DWORD st = M, c0 = M + 0x200, c1 = M + 0x240, rm0 = M + 0x300, rm1 = M + 0x360, mm = M + 0x3C0, nm = M + 0x400, a0 = M + 0x500, a1 = M + 0x600;
  memcpy((void*)(DWORD_PTR)nm, "Run", 4);
  RD(mm + 0x18) = nm; RD(mm + 0x20 + 0x18) = nm;   // frame 0 and frame 1 methods, both named Run
  RD(rm0 + 8) = mm; RD(rm0 + 0x38) = 0x40; RD(rm1 + 8) = mm + 0x20; RD(rm1 + 0x38) = 0x20;
  RD(c0) = rm0; RD(c0 + 4) = mm; RD(c0 + 0x20) = a0; RD(c0 + 0x24) = 0x40;
  RD(c1) = rm1; RD(c1 + 4) = mm + 0x20; RD(c1 + 0x20) = a1; RD(c1 + 0x24) = 0x20;
  RD(st + 0x140) = 1; RD(st + 0x3C) = c0; RD(st + 0x40) = c1;
  const Win w = { 0, 2048, 0, 2048 };
  float* f0 = (float*)(DWORD_PTR)a0; float* f1 = (float*)(DWORD_PTR)a1;
  TlHit h; int fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == 0 && fr == 2, "task locals: miss (zeroed arenas: 0 and denormals are no position)");
  f1[2] = 100.5f; f1[3] = 5.0f; f1[4] = 200.25f; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == 1 && h.depth == 1 && h.off == 8 && h.x == Bits(100.5f) && h.z == Bits(200.25f) && !strcmp(h.name, "Run"), "task locals: hit found (frame 1, cell +8, method name)");
  f1[2] = 3000.0f; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == 0, "task locals: look-alike outside the window is no hit");
  f1[2] = 100.5f; f1[3] = 1e9f; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == 0, "task locals: y out of range is no hit");
  f1[3] = 5.0f; RD(c1 + 0x24) = 0; RD(rm1 + 0x38) = 0; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == 0 && fr == 2, "task locals: arena size 0 scans nothing");
  RD(c1 + 0x24) = 0x20; RD(rm1 + 0x38) = 0x20;
  f1[5] = 0; f1[6] = 0; f1[7] = 0; f0[15] = 0;
  { // last 12 bytes of the block: in; one float past the end: not read
    f0[13] = 10.0f; f0[14] = 1.0f; f0[15] = 20.0f; f1[2] = 0; fr = 0;
    Chk(TlScanState(st, w, &h, &fr) == 1 && h.depth == 0 && h.off == 0x34, "task locals: block bounds (last pattern of the block found)");
    f0[13] = 0; f0[14] = 0; f0[15] = 0; f1[2] = 100.5f; }
  RD(st + 0x140) = kTlMaxDepth + 1; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == -1, "task locals: depth past 62 is not a yielded state");
  RD(st + 0x140) = (DWORD)-1;
  Chk(TlScanState(st, w, &h, &fr) == -1, "task locals: depth -1 with a cell is not a yielded state");
  RD(st + 0x140) = 2; fr = 0;
  Chk(TlScanState(st, w, &h, &fr) == -1, "task locals: null cell inside the depth is not a yielded state");
  RD(st + 0x140) = 1; RD(c1 + 4) = mm;
  Chk(TlScanState(st, w, &h, &fr) == -1, "task locals: a cell whose MonoMethod is not its runtime method's is refused");
  RD(c1 + 4) = mm + 0x20; RD(st + 0x3C) = 0;
  Chk(TlScanState(st, w, &h, &fr) == -2, "task locals: slot 0 empty (running or resumed) is skipped");
  RD(st + 0x3C) = c0;
  // the set and the scan of every state in it
  DWORD* sS = g_tlSet; DWORD* sI = g_tlId; const int sCap = g_tlCap, sN = g_tlN, sD = g_tlDel; const LONG sF = g_tlFull;
  g_tlSet = g_tlId = NULL; g_tlCap = g_tlN = g_tlDel = 0; g_tlFull = 0;
  TlIns(st, 0x1234, 0x5678); TlIns(st, 0, 0); TlIns(M + 0x800, 0, 0);
  Chk(g_tlN == 2, "task locals: set inserts once per state");
  RD(M + 0x800 + 0x3C) = 0;   // second state: running
  Chk(TlScanAll(w) == 1 && g_tlHitN == 1 && g_tlHit[0].idLo == 0x1234 && g_tlHit[0].idHi == 0x5678 && g_tlYielded == 1 && g_tlFrames == 2 && g_tlBad == 0,
      "task locals: scan of the set: one task with a hit, owner id kept (a save without an owner keeps it)");
  TlDel(st);
  Chk(g_tlN == 1 && TlScanAll(w) == 0, "task locals: a freed state leaves the set");
  for (int i = 0; i < 5000; i++) TlIns(M + 0x10000 + 8 * i, 0, 0);
  for (int i = 0; i < 5000; i++) TlDel(M + 0x10000 + 8 * i);
  Chk(g_tlN == 1 && g_tlCap >= 8192, "task locals: set grows and deletes");
  g_tlFull = 1; Chk(TlScanAll(w) == -3, "task locals: an incomplete set refuses the scan"); g_tlFull = 0;
  g_tlOn = 0; Chk(IcTaskLocals(0, 0) == -1, "task locals: TaskLocals=0 answers off");
  SelfCheckTlTyped();
  TlClear();
  g_tlSet = sS; g_tlId = sI; g_tlCap = sCap; g_tlN = sN; g_tlDel = sD; g_tlFull = sF;
  g_tlOn = sOn; g_tlComplete = sComp;
  free(mem);
}
