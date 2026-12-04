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
// [inferred: no terrain or level height reaches it]. The locals' offsets inside a runtime method are not read, so no
// hit is provably a position: every hit is reported and the script hub waits (Rebase.cs TaskLocalsWait).

static int g_tlOn;                 // [Rebase] TaskLocals (default 0)
static int g_tlComplete;           // both hooks in, before the first world load
static SRWLOCK g_tlLock = SRWLOCK_INIT;
static DWORD* g_tlSet; static DWORD* g_tlId; static int g_tlCap, g_tlN, g_tlDel;   // open addressing: state 0 empty, 1 deleted; id lo, hi per slot
static volatile LONG g_tlFull;     // an insert found no memory: the set is incomplete until the next world load
static LONG g_tlAdds, g_tlDels, g_tlScans;
struct TlHit { DWORD st, idLo, idHi; int depth, off, hits; DWORD x, y, z; char name[48]; };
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

static bool TlPos(const Win& w, DWORD x, DWORD y, DWORD z) {
  const DWORD ex = x & 0x7F800000u, ez = z & 0x7F800000u, ey = y & 0x7F800000u;
  if (!ex || ex == 0x7F800000u || !ez || ez == 0x7F800000u || ey == 0x7F800000u) return false;   // x, z normal; y finite
  float fx, fy, fz; memcpy(&fx, &x, 4); memcpy(&fy, &y, 4); memcpy(&fz, &z, 4);
  return fy > -8192.0f && fy < 8192.0f && In(w, fx, fz);
}
// one state: -1 not a yielded state (a cell missing, depth out of range, a cell that is not the save's), 0 yielded with
// no hit, else the hits; the first goes to *h. Frames are added to *frames.
static int TlScanState(DWORD st, const Win& w, TlHit* h, int* frames) {
  if (!RD(st + 0x3C)) return -2;   // fresh or running (the resume zeroed the slots): not yielded
  const int depth = (int)RD(st + 0x140);
  if (depth < 0 || depth > kTlMaxDepth) return -1;
  int hits = 0;
  for (int d = 0; d <= depth; d++) {
    const DWORD c = RD(st + 0x3C + 4 * d); if (!c) return -1;
    const DWORD rm = RD(c), size = RD(c + 0x24), base = RD(c + 0x20);
    if (!rm || RD(rm + 8) != RD(c + 4) || (RD(rm + 0x38) & 0xFFFF) != size) return -1;
    (*frames)++;
    if (!base || size < 12) continue;
    for (DWORD off = 0; off + 12 <= size; off += 4) {
      const DWORD x = RD(base + off), y = RD(base + off + 4), z = RD(base + off + 8);
      if (!TlPos(w, x, y, z)) continue;
      if (!hits++) {
        h->st = st; h->depth = d; h->off = (int)off; h->x = x; h->y = y; h->z = z; h->name[0] = 0;
        const DWORD mm = RD(c + 4), nm = mm ? RD(mm + 0x18) : 0;   // MonoMethod +0x18 name [verified 0xE5358E-0xE53591]
        if (nm) { int k = 0; for (; k < 47; k++) { const char ch = *(const volatile char*)(DWORD_PTR)(nm + k); if (!ch) break; h->name[k] = ch >= 32 && ch < 127 ? ch : '_'; } h->name[k] = 0; }
      }
    }
  }
  return hits;
}
// the scan of every state in the set: tasks with a hit (also past kTlHitCap), < 0 refused
static int TlScanAll(const Win& w) {
  g_tlHitN = g_tlTasks = g_tlFrames = g_tlBad = g_tlYielded = 0; g_tlScans++;
  if (g_tlFull) return -3;
  AcquireSRWLockShared(&g_tlLock);
  for (int i = 0; i < g_tlCap; i++) {
    const DWORD st = g_tlSet[i]; if (st <= 1) continue;
    TlHit h; int fr = 0, r;
    __try { r = TlScanState(st, w, &h, &fr); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -1; }
    if (r == -2) continue;
    if (r == -1) { g_tlBad++; continue; }   // not the save's cells: not a yielded state (every save writes them all)
    g_tlYielded++; g_tlFrames += fr;
    if (r > 0) { if (g_tlHitN < kTlHitCap) { h.idLo = g_tlId[2 * i]; h.idHi = g_tlId[2 * i + 1]; h.hits = r; g_tlHit[g_tlHitN++] = h; } g_tlTasks++; }
  }
  ReleaseSRWLockShared(&g_tlLock);
  return g_tlTasks;
}
// icall TaskLocals(op, i): op 0 scans (tasks with a hit; -1 off, -2 fault, -3 set incomplete). i = -1: 1 yielded tasks
// scanned, 2 frames, 3 states skipped as not yielded-shaped. i = hit index: 1 state, 2 owner id low, 3 high, 4 frame
// depth, 5 cell offset, 6 x bits, 7 y bits, 8 z bits, 9 hits in the task, 100 + k character k of the method name
static float __cdecl IcWindow(int i);
static int __cdecl IcTaskLocals(int op, int i) {
  if (!g_tlOn || !g_tlComplete) return -1;
  if (op == 0) {
    Win w = { IcWindow(0), IcWindow(1), IcWindow(2), IcWindow(3) };
    if (!(w.x1 > w.x0) || !(w.z1 > w.z0)) return -1;   // no world
    int r = -2; __try { r = TlScanAll(w); } __except (OurFault(GetExceptionInformation()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { r = -2; }
    return r;
  }
  if (i == -1) return op == 1 ? g_tlYielded : op == 2 ? g_tlFrames : op == 3 ? g_tlBad : 0;
  if (i < 0 || i >= g_tlHitN) return 0;
  const TlHit& h = g_tlHit[i];
  if (op >= 100 && op < 148) return (int)(unsigned char)h.name[op - 100];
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
  Log("G-690 task locals on: TaskLocals=1, sites %d/%d, hooks frame save 0x%08lX and state free 0x%08lX in (every hit waits: local offsets not read)", ok, n, kTlSave, kTlFree);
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
  TlClear();
  g_tlSet = sS; g_tlId = sI; g_tlCap = sCap; g_tlN = sN; g_tlDel = sD; g_tlFull = sF;
  g_tlOn = sOn; g_tlComplete = sComp;
  free(mem);
}
