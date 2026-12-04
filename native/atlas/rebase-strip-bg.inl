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

// gate, main thread (the strip step job): take the wrapped cells' shapes out of the physics world. 1 done.
static int StripBgDetach() {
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
static void StripBgArm(int dx, int dz) {
  g_sbRun = 1; g_sbNext = 0; g_sbNoShape = 0; g_sbDx = dx; g_sbFx = (float)dx; g_sbFz = (float)dz; g_sbc.tUp = g_now();
  for (int i = 0; i < g_r9.n; i++) StripPendingTile((DWORD)g_r9.c[i].z << 16 | (DWORD)g_r9.c[i].x, true);
  StripFogMark(1, -1);
  InterlockedExchange(&g_sbPending, 1);
  Log("R-9 background: %d cells of column %s %d pending (not terrain-ready) until built by the frame-begin hook", g_r9.n, dx ? "x" : "z",
      g_r9.n ? (dx ? g_r9.c[0].x : g_r9.c[0].z) : 0);
}
static void StripBgEnd(int ok) {
  StripCostLine(g_sbDx, 1, ok);
  if (ok) { for (int i = 0; i < g_r9.n; i++) StripPendingTile((DWORD)g_r9.c[i].z << 16 | (DWORD)g_r9.c[i].x, false); g_sbBuilt++;
            StripFogMark(0, (int)(g_sbc.cells + g_sbc.meshes + g_sbc.kd + g_sbc.keys + g_sbc.roads + 0.5)); }
  else { g_sbFails++; SetDamaged("R-9 background strip build failed after the commit (its tiles stay not terrain-ready)"); }
  R9Free(); g_sbRun = 0;
}
// one slice: cells until the budget ends, then the finish on the last one. 1 = going on or done, 0 = failed.
static int StripRun(double budgetMs) {
  g_sbc.slices++;
  const int next = R9BuildSome(g_sbNext, budgetMs, &g_sbNoShape);
  if (next < 0) { StripBgEnd(0); return 0; }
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
  __try { ok = StripRun((double)g_sliceMs); }
  __except (Fault("strip background", GetExceptionInformation())) { ok = 0; g_sbFails++; Log("RESULT FAIL R-9 background slice fault (damaged; do not save)"); }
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
  g_sbTileN = 0;
  if (g_stripBg) Log("R-9 background counters at world quit: built %ld, failed %ld, holds %ld (%.2f ms), off the main thread %ld", g_sbBuilt, g_sbFails, g_sbHolds, g_sbHoldMs, g_sbFromSim);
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
