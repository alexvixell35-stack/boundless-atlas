// [Rebase] StripBackground (default 0; docs/022 §8.8.38), included by rebase.cpp after rebase-split.inl. Needs
// StripBuild=1. Off: the R-9 strip is built in the gate as before (rebase-strip-step.inl). On: the gate's strip step only
// takes the wrapped cells' physics shapes out of the physics world (cheap, main thread, before the commit, so no
// collision or height raycast ever hits the leaving terrain at its old numbers); after the commit the frame-begin hook
// (rebase-split.inl, installed for this switch too) builds the cells in SliceMs slices on the main thread with the same
// code (R9BuildSome / R9One), then R9Check, held roads and ponds, sea tiles. Until the last slice the strip's tiles are
// pending (StripPendingTile, the cloud seam) and every reader of the strip's data that Atlas owns holds until it is
// built (AtlasRebaseStripWait): the next slide, P1 / loader A / born page-in, the window save, striphash. A failed or
// faulting background slice cannot roll back (the commit is done): the session is marked damaged (saves blocked) and the
// tiles stay pending.
//
// Thread rule [verified in this code]: every EA call of the build runs on the main thread (the hook checks g_isMain),
// as in the gate; the sim thread only arms it (at the commit, inside the gate) and waits on g_sbPending.
// EA height queries at the strip's slots (any thread) read scratch records until each cell is built (ShPick / ShDesc below).

static double g_sbHoldMs;
static LONG g_sbHolds, g_sbFromSim;
static int g_sbNext, g_sbNoShape, g_sbDx;
static float g_sbFx, g_sbFz;
// ---- the cloud seam: tiles not terrain-ready ----
// Lane C ([Rings] FogStages / CrossGate, rings.cpp) owns the fog and the crossing gate: the strip's 2048 m fog tiles are
// marked through AtlasFogMarkTile (pending at the commit, done with the terrain ms at the last slice; the script half
// takes the marks when FogStages=1). The 256 m cells stay here too (tile id = (z << 16) | x of the cell's corner in window
// metres, R9Plan's cells) for the native readers and the StripPending internal call.
void AtlasFogMarkTile(int tx, int tz, int pending, int terrainMs, int routingMs);   // rings.cpp
// every distinct 2048 m fog tile of the strip, once
static void StripFogMark(int pending, int terrainMs) {
  int done[kR9TileCap]; int nd = 0;
  for (int i = 0; i < g_r9.n; i++) {
    const int tx = g_r9.c[i].x / 2048, tz = g_r9.c[i].z / 2048, key = tz << 16 | tx;
    int k = 0; while (k < nd && done[k] != key) k++;
    if (k < nd) continue;
    done[nd++] = key; if (g_fogMark) g_fogMark(tx, tz, pending, terrainMs, -1);
  }
}
static void StripPendingTile(DWORD tileId, bool pending) {
  int i = 0; const int n = g_sbTileN; while (i < n && g_sbTiles[i] != tileId) i++;
  if (pending && i == n && n < kR9TileCap) { g_sbTiles[n] = tileId; InterlockedExchange(&g_sbTileN, n + 1); }
  else if (!pending && i < n) { g_sbTiles[i] = g_sbTiles[n - 1]; InterlockedExchange(&g_sbTileN, n - 1); }
}
// any thread: is (x, z) (window metres) on a tile of the strip that is still being built
bool AtlasStripTilePending(float x, float z) {
  if (!g_sbTileN || x < 0 || z < 0) return false;
  const DWORD id = ((DWORD)((int)z / 256 * 256) << 16) | (DWORD)((int)x / 256 * 256);   // 256 m cells as R9Plan
  for (int i = 0; i < g_sbTileN; i++) if (g_sbTiles[i] == id) return true;
  return false;
}

// ---- EA height queries at pending strip cells (docs/022 §8.8.38 "Height queries at pending cells", I-022-143) ----
// Every EA reader of a terrain descriptor's mesh shape (record +0x38) and frame (+0x20) [verified, capstone, Steam 1.67]:
//   0xC2A570 height (thiscall TD; float x, z; ret 8, ST0) and 0xC2A6D0 normal (TD; out*, x, z; ret 0xC, eax = out) index
//   TD+0xBC by (floor(x) >> 8, floor(z) >> 8) themselves and ray-cast through +0x38 (vt+0x10) from +0x20; the segment
//   tests 0xB5FCF0 and 0xC6C810 get the record from GetDescriptor 0xC2A470 (TD; int x, z; ret 8) and read +0x20 / +0x38.
//   Call sites: 13 of 0xC2A570, 2 of 0xC2A6D0, 1 each of 0xC2A470 in the two segment tests (kShSites); no pointer to
//   either query exists in the image. Other 0xC2A470 callers read paint / blend / lot-pass fields, not the shape.
// While a cell is pending its slot still holds the wrapped cell's record (old frame, old shape), and R9One swaps the
// shape mid-call, so a query there returned the leaving terrain or a miss. Now the four entry points are hooked at
// their call sites; with no strip pending the hook costs one compare (g_shOn). At a pending cell the query reads a
// scratch record instead: built on the main thread by EA's own builder 0xC2A840 on a scratch TD, from the same kd-tree
// resource (the held e.res), the same +0x10 / +0x14 R9One + R9GridDesc will give the live record, and the live TD's
// quantisation +0x34, so it answers what the finished cell answers (bit for bit: same builder, same inputs, same query
// code; the self-check proves the inputs equal, a live job the numbers). The scratch exists from the first slice (after
// the grid half, which its frame needs); a query between the commit and that slice waits for it on a non-main thread
// (sim, route worker: the main thread keeps running frames) or builds it inline on the main thread. Any thread works:
// no EA state is written on the query path. Scratch records live until the next strip's gate or world quit (queries
// that took one may still run when the strip completes).
struct ShSite { DWORD at, to; };
static const ShSite kShSites[] = {
  { 0x00AC344E, 0xC2A570 }, { 0x00C61358, 0xC2A570 }, { 0x00C613D2, 0xC2A570 }, { 0x00C61533, 0xC2A570 }, { 0x00C615CB, 0xC2A570 },
  { 0x00C6A48B, 0xC2A570 }, { 0x00C6A50A, 0xC2A570 }, { 0x00C6A729, 0xC2A570 }, { 0x00C6A81A, 0xC2A570 }, { 0x00C6A8AA, 0xC2A570 },
  { 0x00C87543, 0xC2A570 }, { 0x00D423FA, 0xC2A570 }, { 0x00D428D9, 0xC2A570 },
  { 0x00C618F7, 0xC2A6D0 }, { 0x00C6AC92, 0xC2A6D0 },
  { 0x00B60028, 0xC2A470 }, { 0x00C6C996, 0xC2A470 } };
static const int kShSiteN = (int)(sizeof kShSites / sizeof kShSites[0]);
static const BYTE kShDescFn[10] = { 0x8B, 0x54, 0x24, 0x04, 0x8B, 0x81, 0xCC, 0x00, 0x00, 0x00 };   // 0xC2A470: mov edx,[esp+4]; mov eax,[ecx+0xCC]
static DWORD g_shOrigH = 0xC2A570, g_shOrigN = 0xC2A6D0, g_shOrigD = 0xC2A470;   // the self-check points them at fakes
static volatile LONG g_shOn;      // 1 while a strip has pending cells: the hooks' one compare
static volatile LONG g_shReady;   // 0 scratch not built yet, 1 built, -1 the strip failed before it (answer live)
static DWORD g_shLive;            // the live TD the scratch shadows
static int g_shCols, g_shRows, g_shN;
static BYTE *g_shTd, *g_shDesc, *g_shPend;   // scratch TD (0xD4), scratch records (0x70 each), pending flag per slot
static DWORD* g_shTab;                       // scratch TD+0xBC: the live table with the strip slots on the scratch records
static LONG g_shServed, g_shWaits, g_shSites; static double g_shWaitMs;   // world totals
static void (*g_shRelease)(DWORD rec);       // a scratch record's shape and kd-tree references (a fake in the self-check)
static void EaShRelease(DWORD rec) {
  if (RD(rec + 0x38)) ((DWORD(__fastcall*)(P, P))(DWORD_PTR)0x682760)((P)(DWORD_PTR)RD(rec + 0x38), 0);   // as 0xC2A891
  for (int o = 0x30; o <= 0x34; o += 4) if (RD(rec + o)) ((DWORD(__fastcall*)(P, P))(DWORD_PTR)RD(RD(RD(rec + o)) + 4))((P)(DWORD_PTR)RD(rec + o), 0);   // vt+4, as 0xC2A8C2
}
// floor(v) as 0xC2A58D..0xC2A5A7 computes it (fist, then -1 when v - n < 0); NaN / out of int range lands out of the grid either way
static inline int ShFloor(float v) { const int n = (int)v; return n - ((float)n > v ? 1 : 0); }
static void ShFree() {   // main thread (next gate) or world quit: the previous strip's scratch
  InterlockedExchange(&g_shOn, 0);
  for (int i = 0; i < g_shN; i++) if (g_shRelease) g_shRelease(A32(g_shDesc) + 0x70 * (DWORD)i);
  if (g_shTd) _aligned_free(g_shTd); if (g_shDesc) _aligned_free(g_shDesc); if (g_shPend) free(g_shPend); if (g_shTab) free(g_shTab);
  g_shTd = g_shDesc = g_shPend = NULL; g_shTab = NULL; g_shN = 0; g_shLive = 0; g_shReady = 0;
}
// commit (sim thread, in the gate, R-8 done): the slots of the strip are pending; the scratch records come in StripPrep
static void ShArm() {
  ShFree();
  const DWORD td = g_r9.td; const int cols = (int)RD(td + 0xCC), rows = (int)RD(td + 0xD0);
  if (cols <= 0 || rows <= 0 || cols * rows > 1 << 20) { Log("R-9 background: height queries not covered (TD grid %d x %d)", cols, rows); return; }
  g_shTd = (BYTE*)_aligned_malloc(0xE0, 16); g_shDesc = (BYTE*)_aligned_malloc(0x70 * (size_t)(g_r9.n ? g_r9.n : 1), 16);
  g_shPend = (BYTE*)calloc((size_t)cols * rows, 1); g_shTab = (DWORD*)malloc(4 * (size_t)cols * rows);
  if (!g_shTd || !g_shDesc || !g_shPend || !g_shTab) { ShFree(); g_sbFails++; SetDamaged("R-9 background: no memory for the pending-cell height records"); return; }
  memset(g_shTd, 0, 0xE0); memset(g_shDesc, 0, 0x70 * (size_t)(g_r9.n ? g_r9.n : 1));
  memcpy(g_shTab, (const void*)(DWORD_PTR)RD(td + 0xBC), 4 * (size_t)cols * rows);
  RD(A32(g_shTd) + 0x34) = RD(td + 0x34); RD(A32(g_shTd) + 0xBC) = A32(g_shTab); RD(A32(g_shTd) + 0xCC) = (DWORD)cols; RD(A32(g_shTd) + 0xD0) = (DWORD)rows;
  g_shCols = cols; g_shRows = rows; g_shLive = td;
  for (int i = 0; i < g_r9.n; i++) if (g_r9.c[i].slot < cols * rows) g_shPend[g_r9.c[i].slot] = 1;
  InterlockedExchange(&g_shReady, 0);
  InterlockedExchange(&g_shOn, g_r9.n ? 1 : 0);
}
// main thread, after the grid half: one scratch record per entered cell, as R9One will leave the live one (position
// +0..+0xC, frame +0x10 / +0x14 from R9GridXZ or R9One's shift), then EA's descriptor build on the scratch TD
static void ShBuild() {
  if (!g_shTd) return;
  for (int i = 0; i < g_r9.n; i++) {
    const R9Cell& e = g_r9.c[i]; const DWORD d = RD(g_r9.td + 0xAC) + 0x70 * (DWORD)e.slot, r = A32(g_shDesc) + 0x70 * (DWORD)i;
    RD(r) = (DWORD)e.x; RD(r + 4) = (DWORD)e.z; RD(r + 8) = RD(d + 8); RD(r + 0xC) = RD(d + 0xC);
    float f10 = Sh(RF(d + 0x10), (float)(e.x - (int)RD(d))), f14 = Sh(RF(d + 0x14), (float)(e.z - (int)RD(d + 4)));
    R9GridXZ(g_r9, e, &f10, &f14);
    RF(r + 0x10) = f10; RF(r + 0x14) = f14;
    g_shTab[e.slot] = r; g_shN = i + 1;
    if (!g_r9DescBuild(A32(g_shTd), e.x, e.z, e.res) || !RD(r + 0x38)) { g_shTab[e.slot] = RD(RD(g_r9.td + 0xBC) + 4 * (DWORD)e.slot); g_shPend[e.slot] = 0; }   // no tree: EA skips too
  }
  InterlockedExchange(&g_shReady, 1);
}
// main thread: the grid half, then the scratch records (first slice, or a main-thread query before it). 1 ok.
static int StripPrep() {
  if (g_shReady) return g_shReady > 0;
  if (R9GridLive() && !g_r9Prepped) {
    const double t = g_now(); const char* w = R9GridPrep(g_r9); g_sbc.cells += g_now() - t;
    if (w) { Log("R-9 REFUSED %s: grid half not moved, no cell built (background: damaged)", w); return 0; }
  }
  g_r9Prepped = 1;
  const double t = g_now(); ShBuild(); g_sbc.meshes += g_now() - t;
  return 1;
}
static void StripBgEnd(int ok);
// Any thread, at (cx, cz) of TD td: the slot when it is pending, else -1
static inline int ShSlot(DWORD td, int cx, int cz) {
  if (td != g_shLive || (DWORD)cx >= (DWORD)g_shCols || (DWORD)cz >= (DWORD)g_shRows) return -1;
  const int i = cz * g_shCols + cx; return g_shPend && g_shPend[i] ? i : -1;
}
// a pending cell's query: wait for (or build) the scratch, then 1 = read it, 0 = read live
static int ShServe(int i) {
  if (!g_shReady) {
    if (g_isMain()) {
      if (InterlockedCompareExchange(&g_sbPending, 2, 1) == 1) {
        int ok = 0;
        __try { ok = StripPrep(); if (!ok) StripBgEnd(0); }
        __except (Fault("strip height prep", GetExceptionInformation())) { ok = 0; g_sbFails++; Log("RESULT FAIL R-9 background height prep fault (damaged; do not save)"); }
        if (!ok && !g_shReady) InterlockedExchange(&g_shReady, -1);
        InterlockedExchange(&g_sbPending, ok && g_sbRun ? 1 : 0);
      }
    } else {
      const double t0 = g_now();
      while (!g_shReady && g_shOn) {
        if (g_now() - t0 >= kCeilingMs) { Log("ERROR height query: the pending strip's scratch records not built after %.0f ms (main thread not running frames)", kCeilingMs); break; }
        Sleep(1);
      }
      InterlockedIncrement(&g_shWaits); g_shWaitMs += g_now() - t0;
    }
  }
  if (g_shReady != 1 || !g_shPend || !g_shPend[i]) return 0;
  InterlockedIncrement(&g_sbc.heights); InterlockedIncrement(&g_shServed);
  return 1;
}
// 0xC2A570 / 0xC2A6D0 call sites: the TD the original reads
static DWORD __cdecl ShPick(DWORD td, float x, float z) {
  const int i = ShSlot(td, ShFloor(x) >> 8, ShFloor(z) >> 8);
  return i >= 0 && ShServe(i) ? A32(g_shTd) : td;
}
// 0xC2A470 call sites (thiscall, ret 8: __fastcall with the unused edx)
static DWORD __fastcall ShDesc(DWORD td, DWORD, int x, int z) {
  if (g_shOn) { const int i = ShSlot(td, x >> 8, z >> 8); if (i >= 0 && ShServe(i)) return g_shTab[i]; }
  return ((DWORD(__fastcall*)(DWORD, DWORD, int, int))(DWORD_PTR)g_shOrigD)(td, 0, x, z);
}
__declspec(naked) static void ShStubH() {   // call site of 0xC2A570: [esp+4] x, [esp+8] z
  __asm {
    cmp g_shOn, 0
    jne slow
    jmp dword ptr [g_shOrigH]
  slow:
    push ecx
    push dword ptr [esp + 12]
    push dword ptr [esp + 12]
    push ecx
    call ShPick
    add esp, 12
    pop ecx
    mov ecx, eax
    jmp dword ptr [g_shOrigH]
  }
}
__declspec(naked) static void ShStubN() {   // call site of 0xC2A6D0: [esp+4] out, [esp+8] x, [esp+12] z
  __asm {
    cmp g_shOn, 0
    jne slow
    jmp dword ptr [g_shOrigN]
  slow:
    push ecx
    push dword ptr [esp + 16]
    push dword ptr [esp + 16]
    push ecx
    call ShPick
    add esp, 12
    pop ecx
    mov ecx, eax
    jmp dword ptr [g_shOrigN]
  }
}
// slices: the cells [from, to) are built, their queries read live again
static void ShDone(int from, int to) { if (g_shPend) for (int k = from; k < to && k < g_r9.n; k++) if (g_r9.c[k].slot < g_shCols * g_shRows) g_shPend[g_r9.c[k].slot] = 0; }
// a call site: E8 rel32 to `to` becomes E8 rel32 to `hook`. 1 patched, 0 other bytes there (nothing written).
static int ShPatchSite(BYTE* at, DWORD to, DWORD hook) {
  if (at[0] != 0xE8 || (DWORD)(A32(at) + 5 + *(LONG*)(at + 1)) != to) return 0;
  DWORD old; if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
  *(LONG*)(at + 1) = (LONG)(hook - (A32(at) + 5));
  VirtualProtect(at, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), at, 5);
  return 1;
}
// start-up (StripBackground=1): every site checked first, then all patched; 1 ok (else StripBackground goes off)
static int ShInstall() {
  g_shRelease = EaShRelease;
  if (!Readable(0xC2A470, sizeof kShDescFn) || memcmp((const void*)(DWORD_PTR)0xC2A470, kShDescFn, sizeof kShDescFn)) { Log("ERROR StripBackground: GetDescriptor 0xC2A470 not as expected"); return 0; }
  for (int i = 0; i < kShSiteN; i++) {
    const BYTE* a = (const BYTE*)(DWORD_PTR)kShSites[i].at;
    if (!Readable(kShSites[i].at, 5) || a[0] != 0xE8 || kShSites[i].at + 5 + *(const LONG*)(a + 1) != kShSites[i].to) { Log("ERROR StripBackground: height query call site 0x%08lX not a call of 0x%08lX", kShSites[i].at, kShSites[i].to); return 0; }
  }
  for (int i = 0; i < kShSiteN; i++) {
    const DWORD to = kShSites[i].to, hook = to == 0xC2A570 ? A32((void*)ShStubH) : to == 0xC2A6D0 ? A32((void*)ShStubN) : A32((void*)ShDesc);
    g_shSites += ShPatchSite((BYTE*)(DWORD_PTR)kShSites[i].at, to, hook);
  }
  Log("StripBackground: %ld of %d EA height-query call sites hooked (0xC2A570 x13, 0xC2A6D0 x2, 0xC2A470 in the segment tests 0xB5FCF0 / 0xC6C810); a pending strip cell answers from its scratch record", g_shSites, kShSiteN);
  return g_shSites == kShSiteN;
}

// gate, main thread (the strip step job): take the wrapped cells' shapes out of the physics world. 1 done.
static int StripBgDetach() {
  ShFree();   // the previous strip's scratch records (no query reads them any more)
  memset(&g_sbc, 0, sizeof g_sbc);
  const double t = g_now();
  for (int i = 0; i < g_r9.n; i++) {
    R9Cell& e = g_r9.c[i]; const DWORD c = RD(RD(g_r9.owner + 0xB0) + 4 * e.slot);
    if (RD(c + 0x70)) { g_r9ShapeRemove(RD(c + 0x70)); e.det = RD(c + 0x70); }
  }
  g_sbc.cells += g_now() - t;
  Log("R-9 background: %d wrapped cells out of the physics world at the commit; the strip is built after it", g_r9.n);
  return 1;
}
// rollback (main thread) of a run whose strip was only detached: the shapes go back in. 1 done.
static int StripBgReattach() {
  int n = 0;
  for (int i = 0; i < g_r9.n; i++) if (g_r9.c[i].det) { g_r9ShapeAdd(g_r9.c[i].det); g_r9.c[i].det = 0; n++; }
  if (n) Log("R-9 background: rollback put %d detached cell shapes back", n);
  return 1;
}
// gate, sim thread, after the commit: the build is handed to the frame-begin hook; the strip's tiles are clouded
static int g_sbPrepped;   // StripPrebuild's sliced build: the grid half is moved (rebase-strip-pre.inl)
static int StripRunSliced(double budgetMs); static void StripPreFrame(double ms); static void StripPreQuit();   // rebase-strip-pre.inl
static void StripBgArm(int dx, int dz) {
  g_sbRun = 1; g_sbNext = 0; g_sbPrepped = 0; g_sbNoShape = 0; g_sbDx = dx; g_sbFx = (float)dx; g_sbFz = (float)dz; g_sbc.tUp = g_now();
  for (int i = 0; i < g_r9.n; i++) StripPendingTile((DWORD)g_r9.c[i].z << 16 | (DWORD)g_r9.c[i].x, true);
  StripFogMark(1, -1);
  ShArm();   // EA height queries at the strip's slots read scratch records until each cell is built
  InterlockedExchange(&g_sbPending, 1);
  Log("R-9 background: %d cells of column %s %d pending (not terrain-ready) until built by the frame-begin hook", g_r9.n, dx ? "x" : "z",
      g_r9.n ? (dx ? g_r9.c[0].x : g_r9.c[0].z) : 0);
}
static void StripBgEnd(int ok) {
  if (ok) InterlockedExchange(&g_shOn, 0); else if (!g_shReady) InterlockedExchange(&g_shReady, -1);   // failed: scratch (if built) keeps answering
  StripCostLine(g_sbDx, 1, ok);
  if (ok) { for (int i = 0; i < g_r9.n; i++) StripPendingTile((DWORD)g_r9.c[i].z << 16 | (DWORD)g_r9.c[i].x, false); g_sbBuilt++;
            StripFogMark(0, (int)(g_sbc.cells + g_sbc.meshes + g_sbc.kd + g_sbc.keys + g_sbc.roads + 0.5)); }
  else { g_sbFails++; SetDamaged("R-9 background strip build failed after the commit (its tiles stay not terrain-ready)"); }
  R9Free(); g_sbRun = 0;
}
// one slice: cells until the budget ends, then the finish on the last one. 1 = going on or done, 0 = failed.
static int StripRun(double budgetMs) {
  if (g_stripPre) return StripRunSliced(budgetMs);   // [Rebase] StripPrebuild: units under StripFrameMs, grid loads one per slice
  g_sbc.slices++;
  if (!g_sbNext && !StripPrep()) { StripBgEnd(0); return 0; }   // grid half + scratch records, before any cell
  const int next = R9BuildSome(g_sbNext, budgetMs, &g_sbNoShape);
  if (next < 0) { StripBgEnd(0); return 0; }
  ShDone(g_sbNext, next);
  g_sbNext = next;
  if (next < g_r9.n) return 1;
  g_r9Built++;
  Log("R-9: entered strip built in the background, %d cells over %d slices, without a shape %d", g_r9.n, g_sbc.slices, g_sbNoShape);
  const int ok = !g_sbNoShape && R9Finish(1, g_sbFx, g_sbFz);
  WrRunEnd(); SeaRunEnd();   // F2: this re-entry and these sea tiles belong to no later run's rollback
  StripBgEnd(ok);
  return ok;
}
// the frame-begin hook (main thread), from SplitTick: one slice of SliceMs
static void StripTick() {
  if (!g_isMain()) { InterlockedIncrement(&g_sbFromSim); return; }
  if (InterlockedCompareExchange(&g_sbPending, 2, 1) != 1) return;
  int ok = 0;
  const double t0 = g_now();
  __try { ok = StripRun(g_stripPre ? (double)g_spFrameMs : (double)g_sliceMs); }
  __except (Fault("strip background", GetExceptionInformation())) { ok = 0; g_sbFails++; Log("RESULT FAIL R-9 background slice fault (damaged; do not save)"); }
  if (g_stripPre) StripPreFrame(g_now() - t0);
  InterlockedExchange(&g_sbPending, ok && g_sbRun ? 1 : 0);
}
// Every Atlas reader of the strip's data, before it reads: hold until the strip is built. 0 ready, -1 the 30 s ceiling
// (the main thread stopped running frames: a safety net, not a known case). On the main thread itself the rest is built
// inline (the hook could not run while we wait).
int AtlasRebaseStripWait(const char* who) {
  if (!g_sbPending) return 0;
  const double t0 = g_now();
  if (g_isMain()) { while (g_sbPending == 1) { InterlockedExchange(&g_sbPending, 2); const int ok = StripRun(-1.0); InterlockedExchange(&g_sbPending, ok && g_sbRun ? 1 : 0); } }
  while (g_sbPending) { if (g_now() - t0 >= kCeilingMs) { Log("ERROR %s: the R-9 background strip is still pending after %.0f ms (main thread not running frames)", who, kCeilingMs); return -1; } Sleep(1); }
  const double ms = g_now() - t0; g_sbHolds++; g_sbHoldMs += ms;
  Log("R-9 background: %s held %.2f ms until the entered strip was built", who, ms);
  return 0;
}
// world quit (sim thread): EA unloads every cell; a pending strip is dropped (the running slice finishes first)
static void StripBgQuit() {
  while (g_sbPending == 2) Sleep(1);
  if (InterlockedCompareExchange(&g_sbPending, 0, 1) == 1) { Log("R-9 background: world quit with %d of %d cells not built (dropped with the world)", g_r9.n - g_sbNext, g_r9.n); R9Free(); g_sbRun = 0; }
  g_sbTileN = 0; ShFree();
  if (g_stripBg) Log("R-9 background counters at world quit: built %ld, failed %ld, holds %ld (%.2f ms), off the main thread %ld, height queries answered while pending %ld (waited %ld, %.2f ms)",
                     g_sbBuilt, g_sbFails, g_sbHolds, g_sbHoldMs, g_sbFromSim, g_shServed, g_shWaits, g_shWaitMs);
  StripPreQuit();   // [Rebase] StripPrebuild: every strip built ahead is freed with the world
}

// ---- self-check (SelfCheckR9's fake world, rebase-strip-check.inl): background == gate, tiles pending until the end ----
static int StripBgSelfRun(int x, int z, int* notReady) {   // slices of one cell (budget 0) until done; tiles checked before each
  int slices = 0;
  while (g_sbPending == 1 && slices < 4 * kR9Cap) {
    if (!AtlasStripTilePending((float)x + 1.0f, (float)z + 1.0f)) *notReady = 0;
    InterlockedExchange(&g_sbPending, 2); const int ok = StripRun(0.0); InterlockedExchange(&g_sbPending, ok && g_sbRun ? 1 : 0); slices++;
  }
  return slices;
}

// ---- self-check of the pending-cell height queries (called by rebase-strip-check.inl on its fresh fake world) ----
// EA's two readers as fakes that do what the disassembly says: the record at (floor(x) >> 8, floor(z) >> 8) of the TD
// given (0xC2A570 / 0xC2A6D0 inline, 0xC2A470 for the segment tests), then a "ray" that depends on every input the real
// one reads: the frame +0x20 / +0x24 / +0x28, the shape (+0x38: its frame +0x10 / +0x18) and the kd-tree (+0x30).
static float ShFkRay(DWORD r, float x, float z) {
  const DWORD s = r ? RD(r + 0x38) : 0;
  if (!s) return -2.0e9f;   // no record or no shape: EA's miss constant
  return (x - RF(r + 0x20)) * 0.25f + (z - RF(r + 0x28)) * 0.5f + RF(r + 0x24) + RF(s + 0x10) + RF(s + 0x18) * 3.0f + (float)(RD(r + 0x30) & 0xFFFFF);
}
static DWORD __fastcall ShFkD(DWORD td, DWORD, int x, int z) {
  const int cx = x >> 8, cz = z >> 8;
  if ((DWORD)cx >= RD(td + 0xCC) || (DWORD)cz >= RD(td + 0xD0)) return 0;
  return RD(RD(td + 0xBC) + 4 * (DWORD)(cz * (int)RD(td + 0xCC) + cx));
}
static float ShFkH(DWORD td, float x, float z) { return ShFkRay(ShFkD(td, 0, ShFloor(x), ShFloor(z)), x, z); }
static float ShQueryH(DWORD td, float x, float z) { return ShFkH(g_shOn ? ShPick(td, x, z) : td, x, z); }   // = ShStubH, then 0xC2A570
static float ShQueryD(DWORD td, float x, float z) { return ShFkRay(ShDesc(td, 0, ShFloor(x), ShFloor(z)), x, z); }   // = a segment test's cell
static DWORD g_shSelfMainTid; static bool ShSelfIsMain() { return GetCurrentThreadId() == g_shSelfMainTid; }
static LONG g_shSelfRel;
static void ShFkRelease(DWORD) { g_shSelfRel++; }
enum { SHS_PEND, SHS_PREP, SHS_DTOR, SHS_CTOR, SHS_BUILT, SHS_DESC, SHS_N };
static float g_shGot[SHS_N][kR9Cap], g_shPx[kR9Cap], g_shPz[kR9Cap];
static DWORD g_shSelfTd; static void (*g_shSelfDtor0)(DWORD); static void (*g_shSelfCtor0)(DWORD);
static void ShSelfDtor(DWORD c) { const int i = g_r9.built; g_shSelfDtor0(c); g_shGot[SHS_DTOR][i] = ShQueryH(g_shSelfTd, g_shPx[i], g_shPz[i]); }   // old cell gone, record not rebuilt
static void ShSelfCtor(DWORD c) {   // record rebuilt by EA, cell not yet constructed
  const int i = g_r9.built; g_shGot[SHS_CTOR][i] = ShQueryH(g_shSelfTd, g_shPx[i], g_shPz[i]); g_shGot[SHS_DESC][i] = ShQueryD(g_shSelfTd, g_shPx[i], g_shPz[i]); g_shSelfCtor0(c);
}
static DWORD WINAPI ShSelfWaiter(void*) { g_shGot[SHS_PREP][0] = ShQueryH(g_shSelfTd, g_shPx[0], g_shPz[0]); return 0; }
// after StripBgArm: stale values with the hook off (the mutation), a non-main waiter, then the slices with probes inside
// R9One; finished values after. Returns the slices run (StripBgSelfRun's count).
static int ShSelfRun(DWORD td, int x, int z, int* notReady) {
  const DWORD od = g_shOrigD; bool (*im)() = g_isMain; void (*rel)(DWORD) = g_shRelease;
  g_shOrigD = A32((void*)ShFkD); g_shRelease = ShFkRelease; g_shSelfRel = 0; g_shSelfMainTid = GetCurrentThreadId(); g_isMain = ShSelfIsMain; g_shSelfTd = td;
  const int n = g_r9.n; float stale[kR9Cap];
  for (int i = 0; i < n; i++) { g_shPx[i] = (float)g_r9.c[i].x + 37.5f; g_shPz[i] = (float)g_r9.c[i].z + 101.25f; }
  Chk(g_shOn == 1 && g_shReady == 0 && g_shLive == td, "strip heights: the commit arms the pending-cell records (one compare on, scratch not built)");
  const LONG h0n = g_sbc.heights, on = g_shOn; g_shOn = 0;   // mutation: the fix removed
  for (int i = 0; i < n; i++) stale[i] = ShQueryH(td, g_shPx[i], g_shPz[i]);
  g_shOn = on;
  // a non-main thread asks before the first slice: it waits for the scratch, then reads it
  HANDLE th = CreateThread(NULL, 0, ShSelfWaiter, NULL, 0, NULL); Sleep(30);
  const bool waiting = th && WaitForSingleObject(th, 0) == WAIT_TIMEOUT;
  // the main thread asks before the first slice: it builds the scratch inline (grid half + records, no cell) and reads it
  for (int i = 0; i < n; i++) g_shGot[SHS_PEND][i] = ShQueryH(td, g_shPx[i], g_shPz[i]);
  const bool inlinePrep = g_shReady == 1 && g_r9.built == 0 && g_sbPending == 1;
  const bool woke = th && WaitForSingleObject(th, 5000) == WAIT_OBJECT_0;
  g_shSelfDtor0 = g_r9Dtor; g_shSelfCtor0 = g_r9Ctor; g_r9Dtor = ShSelfDtor; g_r9Ctor = ShSelfCtor;
  const int slices = StripBgSelfRun(x, z, notReady);
  g_r9Dtor = g_shSelfDtor0; g_r9Ctor = g_shSelfCtor0;
  if (th) CloseHandle(th);
  for (int i = 0; i < n; i++) g_shGot[SHS_BUILT][i] = ShQueryH(td, g_shPx[i], g_shPz[i]);
  bool same = n > 0, diff = n > 0, desc = n > 0, miss = false;
  for (int i = 0; i < n; i++) {
    const float f = g_shGot[SHS_BUILT][i];
    miss |= f <= -1.0e9f;
    same &= !memcmp(&g_shGot[SHS_PEND][i], &f, 4) && !memcmp(&g_shGot[SHS_DTOR][i], &f, 4) && !memcmp(&g_shGot[SHS_CTOR][i], &f, 4);
    desc &= !memcmp(&g_shGot[SHS_DESC][i], &f, 4);
    diff &= memcmp(&stale[i], &f, 4) != 0;
  }
  Chk(waiting && woke && !memcmp(&g_shGot[SHS_PREP][0], &g_shGot[SHS_BUILT][0], 4), "strip heights: a non-main query before the scratch exists waits for it, then answers the finished value");
  Chk(inlinePrep, "strip heights: a main-thread query before the first slice builds the scratch inline (no cell built, strip still pending)");
  Chk(!miss && same, "strip heights: queries at pending cells (before any slice, old cell torn down, record rebuilt, cell not yet built) answer the finished value bit for bit");
  Chk(desc, "strip heights: the segment tests' record (0xC2A470 sites) at a cell being built answers the finished value");
  Chk(diff, "strip heights: mutation: with the hook off a pending-cell query answers the leaving terrain (stale)");
  Chk(g_sbc.heights - h0n == 4 * n + 1 && g_shOn == 0, "strip heights: Strip cost counter = queries answered while pending; nothing pending after the last slice");
  ShFree(); Chk(g_shSelfRel == n && !g_shTd, "strip heights: the scratch records are released (shape and kd-tree references) at the next gate");
  g_shOrigD = od; g_isMain = im; g_shRelease = rel;
  return slices;
}
// the site patch on a fake call site: E8 to the target is retargeted, other bytes are left alone
static void ShSelfSites() {
  BYTE* b = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!b) { Chk(false, "strip heights: site buffer"); return; }
  const DWORD at = A32(b), to = at + 0x100, hook = at + 0x200;
  b[0] = 0xE8; *(LONG*)(b + 1) = (LONG)(to - (at + 5));
  Chk(ShPatchSite(b, to, hook) == 1 && (DWORD)(at + 5 + *(LONG*)(b + 1)) == hook, "strip heights: a call site of the query is retargeted to the hook");
  Chk(ShPatchSite(b, to, hook) == 0 && (DWORD)(at + 5 + *(LONG*)(b + 1)) == hook, "strip heights: a site that no longer calls the query is left alone");
  b[0] = 0xE9; Chk(ShPatchSite(b, hook, to) == 0, "strip heights: a jmp is not a call site");
  VirtualFree(b, 0, MEM_RELEASE);
}
