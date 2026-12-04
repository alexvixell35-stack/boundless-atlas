// [Rebase] StripPrebuild (default 0; docs/022 §8.8.41), included by rebase.cpp after rebase-strip-bg.inl. Needs
// StripBackground=1. Off: nothing here runs (every entry point checks g_stripPre) and the strip build is as in §8.8.38.
// On:
//  - Pick (main thread, the frame-begin hook): up to StripPrebuildMax of the four one-way steps (+-256 m on x or z), from
//    the viewer points the Rings pager sends (camera target first, then household, selected and unknown-scope Sims: read
//    only, nobody is moved or delayed) and their heading: an edge is a candidate when the nearest viewer is within
//    kSpEdgeM of it, less kSpLookS seconds of the household centroid's speed toward it. Nearest first; ties in the fixed
//    order -x edge, +x edge, -z edge, +z edge.
//  - Prebuild: for each picked step the plan R9Gate would make (same R9Plan), then, off the main thread, a worker reads
//    the source regions' world files through the OS (plain ReadFile, no EA state: it only warms the file cache for EA's
//    reader); on the main thread, under StripFrameMs per frame, one unit at a time: each source region's scratch
//    TerrainData (R9GridLoad, EA's readers), each entered cell's resource held (g_r9GetRes). Units that touch the live
//    window (teardown, ctor, descriptor and kd-tree build, physics, scene model, R-7) cannot run before the commit and stay
//    in the install. At most StripPrebuildMax strips, their bytes counted; freed when stale (terrain shift, strip pack or
//    cell grid changed), when evicted for a newer pick, and at world quit (live bytes back to 0, logged).
//  - At the slide (R9Gate, sim thread): a ready strip for that step is taken (hit): its held resources and regions go to
//    the run, so the gate holds no new cell resource and the install loads no region. Otherwise (miss) the gate and the
//    install do it as before, under the same cloud and crossing gate (no refusal for a strip not built ahead).
//  - Install (main thread, after the commit): StripRunSliced runs the background build as units (region load, grid
//    move, one cell, finish) under StripFrameMs per frame: the first unit of a frame always runs, a later one only when
//    the time so far plus the largest cost seen for its kind still fits, so no frame goes over unless one indivisible EA
//    unit is larger than the budget (then `frame ms max` on the cost line shows it).
// Cost line fields (appended to `Strip cost:`): `strip prebuilt hit N miss M, frame ms max X, build total ms T, prebuilt
// K (B bytes)`. Bytes: our own block per strip plus each loaded region's world file size (stand-in for the scratch
// TerrainData on EA's heap; the held cell resources are EA's and not counted).

static const float kSpEdgeM = 512.0f;   // shortcut: two terrain cells and 20 s of heading, fixed; make them ini values if live runs pick too late or too often
static const float kSpLookS = 20.0f;
static const int kSpCap = 4;            // StripPrebuildMax is clamped to 1..4
static LONG g_spMade, g_spStale, g_spEvict, g_spFail;   // g_spHit, g_spMiss, g_spN: rebase-strip.inl
static volatile LONG g_spLive;          // live bytes
static double g_spFrameMax;             // largest main-thread strip slice since the last cost line
static double g_spAdoptMs;              // main-thread ms the strip the gate took cost ahead
static SRWLOCK g_spLock = SRWLOCK_INIT; // the list: the tick (main) and the gate (sim)

// ---- pick (pure) ----
struct SpStep { int dx, dz; float score; };
// wx, wz: window size in metres; points: viewer points in window metres (0 = camera); (vx, vz): household heading, m/s.
// Returns up to max steps, nearest first.
static int StripPick(float wx, float wz, const float* x, const float* z, int n, float vx, float vz, SpStep* out, int max) {
  static const int kDx[4] = { 256, -256, 0, 0 }, kDz[4] = { 0, 0, 256, -256 };   // a step moves content by (dx, dz): -x edge -> +256
  SpStep c[4]; int m = 0;
  for (int e = 0; e < 4 && n > 0; e++) {
    float d = 1e30f;
    for (int i = 0; i < n; i++) {
      float t = e == 0 ? x[i] : e == 1 ? wx - x[i] : e == 2 ? z[i] : wz - z[i];
      if (t < 0) t = 0;
      if (t < d) d = t;
    }
    const float a = e == 0 ? -vx : e == 1 ? vx : e == 2 ? -vz : vz;
    const float s = d - (a > 0 ? a * kSpLookS : 0.0f);
    if (s > kSpEdgeM) continue;
    int k = m; while (k > 0 && c[k - 1].score > s) { c[k] = c[k - 1]; k--; }   // stable: equal scores keep the edge order
    c[k].dx = kDx[e]; c[k].dz = kDz[e]; c[k].score = s; m++;
  }
  if (m > max) m = max;
  for (int i = 0; i < m; i++) out[i] = c[i];
  return m;
}

// ---- viewer points (rings.cpp IcStripView, sim thread, every pager update) ----
static const int kSpViews = 16;
struct SpViews { int n; float x[kSpViews], z[kSpViews], vx, vz; };
static SpViews g_spView; static SRWLOCK g_spViewLock = SRWLOCK_INIT;
static float g_spCx, g_spCz; static int g_spCn; static ULONGLONG g_spCt;   // last household centroid
// metres as int (Rings' viewer ABI); viewer 0 is the camera target, the rest household-scope Sims
void AtlasStripViewers(const int* x, const int* z, int n, ULONGLONG nowMs) {
  if (!g_stripPre) return;
  SpViews v; memset(&v, 0, sizeof v);
  v.n = n < kSpViews ? n : kSpViews;
  for (int i = 0; i < v.n; i++) { v.x[i] = (float)x[i]; v.z[i] = (float)z[i]; }
  float cx = 0, cz = 0; const int hn = n - 1 < kSpViews - 1 ? n - 1 : kSpViews - 1;
  for (int i = 1; i <= hn; i++) { cx += v.x[i]; cz += v.z[i]; }
  if (hn > 0) { cx /= hn; cz /= hn; }
  const double dt = (double)(nowMs - g_spCt) / 1000.0;
  if (hn > 0 && hn == g_spCn && dt >= 0.2 && dt <= 10.0) { v.vx = (float)((cx - g_spCx) / dt); v.vz = (float)((cz - g_spCz) / dt); }
  g_spCx = cx; g_spCz = cz; g_spCn = hn; g_spCt = nowMs;
  AcquireSRWLockExclusive(&g_spViewLock); g_spView = v; ReleaseSRWLockExclusive(&g_spViewLock);
}
int AtlasStripPrebuildOn() { return g_stripPre; }

// ---- budget slicer ----
// Units while they fit: the first unit of a call always runs (progress), a later one only when the time so far plus the
// largest cost seen for its kind stays within the budget (a kind not seen yet waits for the next call). budget < 0: all.
// next: kind 0..3 of the next unit, -1 none now. run: 1 go on, 0 all done, -1 failed. Returns 1 more later, 0 done, -1 failed.
struct SpSlicer { double est[4]; };
static int SpSlice(SpSlicer& sl, double budgetMs, int (*next)(void*), int (*run)(void*, int), void* ctx) {
  const double t0 = g_now(); int units = 0;
  for (;;) {
    const int k = next(ctx); if (k < 0) return 1;
    if (units && budgetMs >= 0 && (sl.est[k] <= 0 || g_now() - t0 + sl.est[k] > budgetMs)) return 1;
    const double u0 = g_now(); const int r = run(ctx, k); const double c = g_now() - u0;
    if (c > sl.est[k]) sl.est[k] = c;
    units++;
    if (r <= 0) return r;
  }
}
static void StripPreFrame(double ms) { if (ms > g_spFrameMax) g_spFrameMax = ms; }

// ---- a strip built ahead ----
struct StripPre {
  int dx, dz, shift[2], cols, rows; DWORD db;
  int stage;            // 0 the worker warms the files, 1 regions, 2 cells, 3 ready
  int gN, gDone, next, frames; double ms; LONG bytes;
  R9Grid g[4]; wchar_t path[4][MAX_PATH];
  HANDLE worker; volatile LONG warmDone, cancel; LONGLONG warmBytes;
  R9State s;
};
static StripPre* g_spList[kSpCap];
static struct { int dx, dz, s0, s1; DWORD db; } g_spBad[8]; static int g_spBadN;   // picks that failed: not retried until the shift changes
static int EaSpGrid(int* c, int* r) {
  const DWORD o = R7OwnerLive(Readable(kWorldMgrPP, 4) ? RD(kWorldMgrPP) : 0);
  if (!o || !Readable(o + 0xC0, 8)) return 0;
  *c = (int)RD(o + 0xC0); *r = (int)RD(o + 0xC4);
  return *c > 0 && *r > 0 && *c <= 64 && *r <= 64;
}

// worker (no EA state): read each region file once through the OS so EA's reader finds it in the file cache
static DWORD WINAPI SpWarm(LPVOID a) {
  StripPre* p = (StripPre*)a;
  BYTE* buf = (BYTE*)malloc(1 << 20);
  for (int i = 0; buf && i < 4 && p->path[i][0] && !p->cancel; i++) {
    HANDLE f = CreateFileW(p->path[i], GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) continue;
    DWORD got = 0;
    while (!p->cancel && ReadFile(f, buf, 1 << 20, &got, NULL) && got) p->warmBytes += got;
    CloseHandle(f);
  }
  free(buf);
  InterlockedExchange(&p->warmDone, 1);
  return 0;
}
static void SpWarmStart(StripPre* p) {
  if (!p->path[0][0]) { p->warmDone = 1; return; }
  p->worker = CreateThread(NULL, 0, SpWarm, p, 0, NULL);
  if (!p->worker) p->warmDone = 1;   // no worker: EA reads cold, nothing else changes
}
static LONGLONG SpFileBytes(const wchar_t* f) { WIN32_FILE_ATTRIBUTE_DATA a; return GetFileAttributesExW(f, GetFileExInfoStandard, &a) ? ((LONGLONG)a.nFileSizeHigh << 32 | a.nFileSizeLow) : 0; }

// every resource, region and the worker of p released; p freed
static void SpFree(StripPre* p, const char* why) {
  if (!p) return;
  if (p->worker) { InterlockedExchange(&p->cancel, 1); WaitForSingleObject(p->worker, INFINITE); CloseHandle(p->worker); }
  int held = 0;
  for (int i = 0; i < p->s.n; i++) if (p->s.c[i].res) { if (g_r9Release) g_r9Release(p->s.c[i].res); p->s.c[i].res = 0; held++; }
  for (int i = 0; i < p->gN; i++) {
    __try { R9TdRelease(p->g[i].td); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("R-9 ERROR prebuild: scratch release faulted (region (%d, %d))", p->g[i].rx, p->g[i].rz); }
    __try { if (p->g[i].pkg) R9PkgClose(p->g[i].pkg); } __except (EXCEPTION_EXECUTE_HANDLER) {}
  }
  InterlockedExchangeAdd(&g_spLive, -p->bytes);
  if (why) Log("R-9 prebuild: step (%d, %d) strip freed (%s): %d cell resources and %d regions released, %ld bytes", p->dx, p->dz, why, held, p->gN, p->bytes);
  free(p);
}
static void SpBad(const StripPre* p) {
  if (g_spBadN < 8) { g_spBad[g_spBadN].dx = p->dx; g_spBad[g_spBadN].dz = p->dz; g_spBad[g_spBadN].s0 = p->shift[0]; g_spBad[g_spBadN].s1 = p->shift[1]; g_spBad[g_spBadN].db = p->db; g_spBadN++; }
}
static bool SpIsBad(int dx, int dz) {
  for (int i = 0; i < g_spBadN; i++) if (g_spBad[i].dx == dx && g_spBad[i].dz == dz && g_spBad[i].s0 == g_ttShift[0] && g_spBad[i].s1 == g_ttShift[1] && g_spBad[i].db == g_r9Db) return true;
  return false;
}
// the plan R9Gate makes for (dx, dz) now; NULL when that step has no strip to build (out of range, too large, not square)
static StripPre* SpMake(int dx, int dz, int cols, int rows) {
  if (cols != rows) return NULL;
  if (MkPart()) return NULL;   // MW-2: strips are built ahead for the whole window's next step only
  StripPre* p = (StripPre*)calloc(1, sizeof(StripPre));
  if (!p) return NULL;
  p->dx = dx; p->dz = dz; p->shift[0] = g_ttShift[0]; p->shift[1] = g_ttShift[1]; p->cols = cols; p->rows = rows; p->db = g_r9Db;
  if (R9Plan(cols, rows, dx, dz, p->shift, p->s) <= 0) { free(p); return NULL; }
  for (int i = 0; i < p->s.n; i++) if (p->s.c[i].sx < 0 || p->s.c[i].sz < 0 || p->s.c[i].sx > 0xFF00 || p->s.c[i].sz > 0xFF00) { free(p); return NULL; }   // R9Gate's r9-source-range
  if (!g_r9GridTest && g_r9Pack[0]) {   // the grid half: each source region once (R9GridPrep's rule)
    const int gm = cols * 256;
    for (int i = 0; i < p->s.n; i++) {
      const int rx = p->s.c[i].sx / gm, rz = p->s.c[i].sz / gm; int k = 0;
      while (k < p->gN && (p->g[k].rx != rx || p->g[k].rz != rz)) k++;
      if (k < p->gN) continue;
      if (p->gN >= 4) { free(p); return NULL; }
      p->g[p->gN].rx = rx; p->g[p->gN].rz = rz;
      if (!R9RegionPath(rx, rz, p->path[p->gN])) p->path[p->gN][0] = 0;
      p->gN++;
    }
  }
  p->bytes = (LONG)sizeof(StripPre); InterlockedExchangeAdd(&g_spLive, p->bytes);
  SpWarmStart(p);
  g_spMade++;
  Log("R-9 prebuild: step (%d, %d) planned at shift (%d, %d): %d cells, %d regions (worker warms %s)", dx, dz, p->shift[0], p->shift[1], p->s.n, p->gN, p->worker ? "the region files" : "nothing");
  return p;
}
static int SpNext(void* c) {
  StripPre* p = (StripPre*)c;
  if (p->stage == 0) { if (!p->warmDone) return -1; p->stage = 1; }
  if (p->stage == 1) { if (p->gDone < p->gN) return 0; p->stage = 2; }
  if (p->stage == 2) { if (p->next < p->s.n) return 1; p->stage = 3;
    Log("R-9 prebuild: step (%d, %d) strip ready: %d cells, %d regions, %.2f ms on the main thread over %d frames, %ld bytes, worker read %lld bytes",
        p->dx, p->dz, p->s.n, p->gN, p->ms, p->frames, p->bytes, p->warmBytes); }
  return -1;
}
static int SpRun(void* c, int k) {
  StripPre* p = (StripPre*)c;
  const double t = g_now(); int ok;
  if (k == 0) {
    R9Grid& g = p->g[p->gDone];
    __try { ok = R9GridLoad(g); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; Log("R-9 ERROR prebuild: region (%d, %d) load faulted", g.rx, g.rz); }
    if (ok) { const LONG b = (LONG)SpFileBytes(p->path[p->gDone]); p->bytes += b; InterlockedExchangeAdd(&g_spLive, b); p->gDone++; }
  } else {
    R9Cell& e = p->s.c[p->next];
    e.res = g_r9GetRes(e.sx, e.sz); ok = e.res != 0;
    if (ok) p->next++;
  }
  p->ms += g_now() - t;
  if (!ok) Log("R-9 prebuild: step (%d, %d) %s failed: the strip is not built ahead (the slide builds it under the cloud)", p->dx, p->dz, k ? "cell resource" : "region load");
  return ok ? 1 : -1;
}

// the frame-begin hook (main thread), when no strip is being installed: stale strips out, picks in, one budget of work
static void StripPreWork() {
  if (!g_stripPre || g_busy || g_sbPending) return;
  if (!TryAcquireSRWLockExclusive(&g_spLock)) return;
  const double t0 = g_now();
  int cols = 0, rows = 0; const int world = g_spGrid && g_spGrid(&cols, &rows);
  for (int i = 0; i < g_spN; i++) {   // stale: the window moved, the pack or the grid changed
    StripPre* p = g_spList[i];
    if (world && p->shift[0] == g_ttShift[0] && p->shift[1] == g_ttShift[1] && p->db == g_r9Db && p->cols == cols && p->rows == rows) continue;
    g_spList[i--] = g_spList[--g_spN]; g_spStale++; SpFree(p, "stale: shift, strip pack or cell grid changed");
  }
  if (g_spBadN && (g_spBad[0].s0 != g_ttShift[0] || g_spBad[0].s1 != g_ttShift[1] || g_spBad[0].db != g_r9Db)) g_spBadN = 0;
  SpStep pick[kSpCap]; int np = 0;
  if (world) {
    SpViews v; AcquireSRWLockShared(&g_spViewLock); v = g_spView; ReleaseSRWLockShared(&g_spViewLock);
    np = StripPick(256.0f * cols, 256.0f * rows, v.x, v.z, v.n, v.vx, v.vz, pick, g_spMax);
  }
  StripPre* work = NULL;
  for (int k = 0; k < np; k++) {
    StripPre* have = NULL;
    for (int i = 0; i < g_spN; i++) if (g_spList[i]->dx == pick[k].dx && g_spList[i]->dz == pick[k].dz) have = g_spList[i];
    if (!have && !SpIsBad(pick[k].dx, pick[k].dz)) {
      if (g_spN >= g_spMax) {   // evict one not picked now
        int e = -1;
        for (int i = 0; i < g_spN && e < 0; i++) { bool picked = false; for (int q = 0; q < np; q++) picked |= g_spList[i]->dx == pick[q].dx && g_spList[i]->dz == pick[q].dz; if (!picked) e = i; }
        if (e < 0) break;
        StripPre* p = g_spList[e]; g_spList[e] = g_spList[--g_spN]; g_spEvict++; SpFree(p, "evicted for a nearer edge");
      }
      have = SpMake(pick[k].dx, pick[k].dz, cols, rows);
      if (have) g_spList[g_spN++] = have;
    }
    if (have && have->stage < 3 && !work) work = have;
  }
  if (work) {
    static SpSlicer sl; work->frames++;
    if (SpSlice(sl, (double)g_spFrameMs, SpNext, SpRun, work) < 0) {
      for (int i = 0; i < g_spN; i++) if (g_spList[i] == work) g_spList[i] = g_spList[--g_spN];
      g_spFail++; SpBad(work); SpFree(work, "failed");
    }
  }
  if (work) StripPreFrame(g_now() - t0);
  ReleaseSRWLockExclusive(&g_spLock);
}
static void StripPreTick() { if (g_stripPre && g_isMain()) StripPreWork(); }
static int SpReady(int dx, int dz) { for (int i = 0; i < g_spN; i++) if (g_spList[i]->dx == dx && g_spList[i]->dz == dz && g_spList[i]->stage == 3) return 1; return 0; }

// ---- the gate's side (sim thread, R9Gate) ----
static StripPre* StripPreTake(int dx, int dz, const R9State& s) {
  StripPre* got = NULL;
  if (MkPart()) return NULL;   // MW-2: a strip built ahead is the whole window's; one slot's step builds its own
  AcquireSRWLockExclusive(&g_spLock);
  for (int i = 0; i < g_spN && !got; i++) {
    StripPre* p = g_spList[i];
    if (p->dx != dx || p->dz != dz || p->stage != 3 || p->shift[0] != g_ttShift[0] || p->shift[1] != g_ttShift[1] || p->db != g_r9Db || p->cols != s.cols || p->rows != s.rows || p->s.n != s.n) continue;
    bool same = true;
    for (int k = 0; k < s.n; k++) same &= p->s.c[k].slot == s.c[k].slot && p->s.c[k].sx == s.c[k].sx && p->s.c[k].sz == s.c[k].sz;
    if (!same) continue;
    got = p; g_spList[i] = g_spList[--g_spN];
  }
  ReleaseSRWLockExclusive(&g_spLock);
  if (got) g_spHit++; else { g_spMiss++; g_spAdoptMs = 0; }
  Log("R-9 prebuild: step (%d, %d) %s", dx, dz, got ? "hit: the strip built ahead is taken (cell resources held, regions loaded)" : "miss: no strip built ahead for this step (built after the commit under the cloud)");
  return got;
}
static DWORD StripPreRes(StripPre* p, int i) { const DWORD r = p->s.c[i].res; p->s.c[i].res = 0; return r; }
static void StripPreDone(StripPre* p, int adopt) {
  if (!p) return;
  if (adopt && !g_r9gN && p->gDone == p->gN) {   // the regions go to the run: R9Free releases them with it
    for (int i = 0; i < p->gN; i++) g_r9g[i] = p->g[i];
    g_r9gN = p->gN; p->gN = 0;
  }
  g_spAdoptMs = adopt ? p->ms : 0.0;
  SpFree(p, adopt ? NULL : "the gate refused");
}
static void StripPreCost(char* out, int cap, double installMs) {
  _snprintf(out, cap, ", strip prebuilt hit %ld miss %ld, frame ms max %.2f, build total ms %.2f, prebuilt %ld (%ld bytes)",
            g_spHit, g_spMiss, g_spFrameMax, g_spAdoptMs + installMs, g_spN, g_spLive);
  out[cap - 1] = 0;
  g_spFrameMax = 0; g_spAdoptMs = 0;
}
static void StripPreQuit() {
  if (!g_stripPre) return;
  AcquireSRWLockExclusive(&g_spLock);
  const int n = g_spN;
  while (g_spN) { StripPre* p = g_spList[--g_spN]; SpFree(p, NULL); }
  g_spBadN = 0;
  ReleaseSRWLockExclusive(&g_spLock);
  AcquireSRWLockExclusive(&g_spViewLock); memset(&g_spView, 0, sizeof g_spView); g_spCn = 0; ReleaseSRWLockExclusive(&g_spViewLock);
  Log("R-9 prebuild counters at world quit: made %ld, hits %ld, misses %ld, stale %ld, evicted %ld, failed %ld; freed %d strips, live bytes %ld",
      g_spMade, g_spHit, g_spMiss, g_spStale, g_spEvict, g_spFail, n, g_spLive);
}

// ---- the install, sliced (StripRun with StripPrebuild on): region loads, StripPrep (grid move and the scratch height
// records), one cell, the finish ----
static int SbMissingRegion() {
  if (g_r9gTest) return -1;
  const int gm = g_r9.cols * 256;
  for (int i = 0; i < g_r9.n; i++) if (!R9GridOf(g_r9.c[i].sx, g_r9.c[i].sz, gm)) return g_r9gN < 4 ? i : -1;   // full: R9GridPrep refuses it
  return -1;
}
static int SbNext(void*) {
  if (!g_sbPrepped) return R9GridLive() && !g_r9Prepped && SbMissingRegion() >= 0 ? 0 : 1;
  return g_sbNext < g_r9.n ? 2 : 3;
}
static int SbRun(void*, int k) {
  if (k == 0) {   // one source region into a scratch TerrainData (R9GridPrep's load, one per unit)
    const double t = g_now(); const int i = SbMissingRegion(), gm = g_r9.cols * 256;
    R9Grid& g = g_r9g[g_r9gN++]; memset(&g, 0, sizeof g); g.rx = g_r9.c[i].sx / gm; g.rz = g_r9.c[i].sz / gm;
    const int ok = R9GridLoad(g); g_sbc.cells += g_now() - t;
    if (!ok) { Log("R-9 REFUSED r9-grid-load: grid half not moved, no cell built (background)"); StripBgEnd(0); return -1; }
    return 1;
  }
  if (k == 1) {   // StripPrep: the grid half's moves (every region loaded now), then the scratch height records
    g_sbPrepped = 1;
    if (!StripPrep()) { StripBgEnd(0); return -1; }
    return 1;
  }
  if (k == 2) { R9Cell& e = g_r9.c[g_sbNext]; g_sbNoShape += !R9One(g_r9, e, e.x, e.z, e.sx, e.sz, e.res); g_r9.built = g_sbNext + 1; ShDone(g_sbNext, g_sbNext + 1); g_sbNext++; return 1; }
  g_r9Built++;
  Log("R-9: entered strip built in the background, %d cells over %d slices, without a shape %d", g_r9.n, g_sbc.slices, g_sbNoShape);
  const int ok = !g_sbNoShape && R9Finish(1, g_sbFx, g_sbFz);
  WrRunEnd(); SeaRunEnd();   // F2: this re-entry and these sea tiles belong to no later run's rollback
  StripBgEnd(ok);
  return ok ? 0 : -1;
}
static int StripRunSliced(double budgetMs) {
  static SpSlicer sl;
  g_sbc.slices++;
  return SpSlice(sl, budgetMs, SbNext, SbRun, NULL) >= 0;
}

// ---- self-check (offline): the slicer, the pick, stale / evict / quit with live bytes, the gate's take, the worker ----
static double g_spFkT; static double SpFkNow() { return g_spFkT; }
struct SpFkWork { int n, done; double cost[12]; DWORD h; };
static int SpFkNext(void* c) { SpFkWork* w = (SpFkWork*)c; return w->done < w->n ? (w->done & 1) : -1; }   // kinds 0 and 1 by turns
static int SpFkRun(void* c, int) { SpFkWork* w = (SpFkWork*)c; g_spFkT += w->cost[w->done]; w->h = (w->h ^ (DWORD)w->done) * 16777619u; return ++w->done < w->n ? 1 : 0; }
static LONG g_spFkHeld; static DWORD SpFkGetRes(int x, int z) { g_spFkHeld++; return 0x40000000u | (DWORD)(z << 16) | (DWORD)x; }
static void SpFkRelease(DWORD r) { if (r) g_spFkHeld--; }
static int SpFk16(int* c, int* r) { *c = 16; *r = 16; return 1; }
static void SpFkViews(int x, int z) { const int vx[1] = { x }, vz[1] = { z }; AtlasStripViewers(vx, vz, 1, 0); }
static void SelfCheckStripPre() {
  double (*now0)() = g_now; DWORD (*gr0)(int, int) = g_r9GetRes; void (*rl0)(DWORD) = g_r9Release; int (*gg0)(int*, int*) = g_spGrid;
  const int sp0 = g_stripPre, mx0 = g_spMax, fm0 = g_spFrameMs, gt0 = g_r9GridTest; const int sh0 = g_ttShift[0], sh1 = g_ttShift[1];
  // slicer: each kind's largest cost comes first, so no slice goes over the 2 ms budget; all done; same result as unsliced
  g_now = SpFkNow;
  { static const double kC[12] = { 1.2, 1.5, 0.5, 0.7, 1.0, 0.3, 0.2, 0.4, 0.6, 1.0, 0.9, 1.1 };
    SpFkWork a; memset(&a, 0, sizeof a); a.n = 12; memcpy(a.cost, kC, sizeof kC); a.h = 2166136261u; SpFkWork b = a;
    SpSlicer sl; memset(&sl, 0, sizeof sl); double worst = 0, total = 0; int slices = 0, r = 1;
    while (r == 1 && slices < 100) { const double t = g_spFkT; r = SpSlice(sl, 2.0, SpFkNext, SpFkRun, &a); slices++; if (g_spFkT - t > worst) worst = g_spFkT - t; total += g_spFkT - t; }
    SpSlicer sl2; memset(&sl2, 0, sizeof sl2); const double t2 = g_spFkT; const int r2 = SpSlice(sl2, -1.0, SpFkNext, SpFkRun, &b);
    Chk(r == 0 && a.done == 12 && worst <= 2.0 && slices > 5, "strip pre slicer: 12 units over budget 2 ms: done, no slice over 2 ms");
    Chk(r2 == 0 && b.done == 12 && a.h == b.h && fabs((g_spFkT - t2) - total) < 1e-9, "strip pre slicer: the sliced result and total time equal the unsliced run");
    SpFkWork c; memset(&c, 0, sizeof c); c.n = 2; c.cost[0] = 3.0; c.cost[1] = 0.1; SpSlicer sl3; memset(&sl3, 0, sizeof sl3);
    const double t3 = g_spFkT; const int r3 = SpSlice(sl3, 2.0, SpFkNext, SpFkRun, &c);
    Chk(r3 == 1 && c.done == 1 && fabs(g_spFkT - t3 - 3.0) < 1e-9, "strip pre slicer: one indivisible unit over the budget runs alone in its slice (shown as frame ms max)"); }
  // pick: window 4096 m
  { SpStep s[4]; float x[2], z[2];
    x[0] = 2048; z[0] = 2048; Chk(StripPick(4096, 4096, x, z, 1, 0, 0, s, 2) == 0, "strip pre pick: camera in the middle: none");
    Chk(StripPick(4096, 4096, x, z, 0, 0, 0, s, 2) == 0, "strip pre pick: no viewer point (no household, not live): none");
    x[0] = 100; Chk(StripPick(4096, 4096, x, z, 1, 0, 0, s, 2) == 1 && s[0].dx == 256 && s[0].dz == 0, "strip pre pick: camera alone (no household) 100 m from the -x edge: +256 on x");
    x[0] = 2048; x[1] = 4000; z[1] = 2048; Chk(StripPick(4096, 4096, x, z, 2, 0, 0, s, 2) == 1 && s[0].dx == -256, "strip pre pick: a household Sim 96 m from the +x edge, camera in the middle: -256 on x");
    x[0] = 100; z[0] = 100; Chk(StripPick(4096, 4096, x, z, 1, 0, 0, s, 2) == 2 && s[0].dx == 256 && s[1].dz == 256, "strip pre pick: corner, equal distances: both steps, -x edge first (fixed order)");
    Chk(StripPick(4096, 4096, x, z, 1, 0, 0, s, 1) == 1 && s[0].dx == 256, "strip pre pick: corner with StripPrebuildMax=1: the first in the fixed order");
    Chk(StripPick(4096, 4096, x, z, 1, 0, -5, s, 2) == 2 && s[0].dz == 256 && s[1].dx == 256, "strip pre pick: corner, household heading -z at 5 m/s: the -z edge first");
    x[0] = 300; z[0] = 2048; x[1] = 2048; z[1] = 3796; Chk(StripPick(4096, 4096, x, z, 2, 0, 0, s, 2) == 2 && s[0].dx == 256 && s[1].dz == -256, "strip pre pick: camera and household on different edges at equal distance: fixed edge order");
    x[0] = 600; z[0] = 2048; Chk(StripPick(4096, 4096, x, z, 1, 5, 0, s, 2) == 0 && StripPick(4096, 4096, x, z, 1, -5, 0, s, 2) == 1 && s[0].dx == 256, "strip pre pick: 600 m out: none moving away, picked heading toward the edge");
    x[0] = -50; z[0] = 2048; Chk(StripPick(4096, 4096, x, z, 1, 0, 0, s, 2) == 1 && s[0].score == 0.0f, "strip pre pick: a viewer past the edge counts as at it"); }
  // heading from the household centroid between two updates
  g_stripPre = 1;
  { const int x0[2] = { 0, 1000 }, z0[2] = { 0, 1000 }, x1[2] = { 0, 1010 }, x2[3] = { 0, 1020, 1020 };
    AtlasStripViewers(x0, z0, 2, 1000); AtlasStripViewers(x1, z0, 2, 2000);
    Chk(g_spView.n == 2 && g_spView.vx == 10.0f && g_spView.vz == 0.0f, "strip pre heading: household centroid 10 m in 1 s: 10 m/s on x");
    AtlasStripViewers(x2, z0, 2, 2100); Chk(g_spView.vx == 0.0f, "strip pre heading: updates closer than 0.2 s give no heading");
    AtlasStripViewers(x2, x2, 3, 3100); Chk(g_spView.vx == 0.0f, "strip pre heading: another household count gives no heading"); }
  // prebuild on a 16 x 16 cell window at shift (-1024, -1024) (every step has a source): picks, max N, evict, stale, quit
  g_now = now0; g_r9GetRes = SpFkGetRes; g_r9Release = SpFkRelease; g_spGrid = SpFk16; g_spMax = 2; g_spFrameMs = 2; g_r9GridTest = 1;
  g_ttShift[0] = g_ttShift[1] = -1024; g_spFkHeld = 0; const LONG live0 = g_spLive;
  auto work = [&](int dx1, int dz1, int dx2, int dz2) { bool maxOk = true;
    for (int k = 0; k < 400 && !(SpReady(dx1, dz1) && SpReady(dx2, dz2)); k++) { StripPreWork(); maxOk &= g_spN <= g_spMax; }
    return maxOk && SpReady(dx1, dz1) && SpReady(dx2, dz2); };
  SpFkViews(4000, 4000);
  Chk(work(-256, 0, 0, -256) && g_spN == 2 && g_spFkHeld == 32 && g_spLive - live0 == 2 * (LONG)sizeof(StripPre), "strip pre: +x / +z corner: two strips built ahead, 32 cell resources held, bytes counted");
  { const LONG ev = g_spEvict; SpFkViews(100, 100);
    Chk(work(256, 0, 0, 256) && g_spN == 2 && g_spEvict == ev + 2 && g_spFkHeld == 32 && g_spLive - live0 == 2 * (LONG)sizeof(StripPre), "strip pre: viewer to the other corner: both evicted (resources released), at most 2 kept"); }
  { const LONG st = g_spStale; g_ttShift[0] -= 256; StripPreWork();
    Chk(g_spStale == st + 2 && g_spN <= 2, "strip pre: the terrain shift changed: both strips dropped as stale");
    Chk(work(256, 0, 0, 256), "strip pre: rebuilt for the new shift"); g_ttShift[0] += 256; }
  { R9State s; memset(&s, 0, sizeof s); g_ttShift[0] -= 256; s.cols = s.rows = 16; R9Plan(16, 16, 256, 0, g_ttShift, s);
    const LONG h = g_spHit, m = g_spMiss; StripPre* p = StripPreTake(256, 0, s);
    bool same = p != NULL; for (int i = 0; p && i < s.n; i++) same &= StripPreRes(p, i) == (0x40000000u | (DWORD)(s.c[i].sz << 16) | (DWORD)s.c[i].sx);
    Chk(same && g_spHit == h + 1 && g_spN == 1, "strip pre take: the gate's plan matches, every cell's held resource handed over (hit)");
    for (int i = 0; i < s.n; i++) g_spFkHeld--;   // the run releases what it was handed (R9Free)
    StripPreDone(p, 1);
    Chk(StripPreTake(-256, 0, s) == NULL && g_spMiss == m + 1, "strip pre take: no strip for that step: a miss, nothing handed");
    g_ttShift[1] += 256; Chk(StripPreTake(0, 256, s) == NULL && g_spMiss == m + 2, "strip pre take: a strip of another shift is not taken"); g_ttShift[1] -= 256; g_ttShift[0] += 256; }
  StripPreQuit();
  Chk(g_spN == 0 && g_spLive == live0 && g_spFkHeld == 0, "strip pre quit: every strip freed, live bytes back to 0, every held resource released");
  // the worker: reads a region file through the OS (no EA state), cancel-safe free
  { wchar_t dir[MAX_PATH], f[MAX_PATH]; GetTempPathW(MAX_PATH, dir); GetTempFileNameW(dir, L"spw", 0, f);
    HANDLE h = CreateFileW(f, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD put = 0; const DWORD kN = (3u << 20) + 5;
    BYTE* buf = (BYTE*)calloc(1, kN); if (h != INVALID_HANDLE_VALUE) { WriteFile(h, buf, kN, &put, NULL); CloseHandle(h); } free(buf);
    StripPre* p = (StripPre*)calloc(1, sizeof(StripPre)); wcscpy(p->path[0], f);
    SpWarmStart(p); if (p->worker) WaitForSingleObject(p->worker, 10000);
    Chk(p->worker && p->warmDone && p->warmBytes == (LONGLONG)kN && put == kN, "strip pre worker: the region file read on the worker, every byte");
    SpFree(p, NULL); DeleteFileW(f); }
  g_now = now0; g_r9GetRes = gr0; g_r9Release = rl0; g_spGrid = gg0; g_stripPre = sp0; g_spMax = mx0; g_spFrameMs = fm0; g_r9GridTest = gt0;
  g_ttShift[0] = sh0; g_ttShift[1] = sh1; g_spHit = g_spMiss = g_spMade = g_spStale = g_spEvict = g_spFail = 0; g_spBadN = 0;
}
