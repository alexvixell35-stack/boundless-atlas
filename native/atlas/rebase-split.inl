// [Rebase] SplitRender (default 0; docs/022 §8.8.26): the slide without holding the main thread.
//
// S-set (read by the sim thread, or not proven render-only): written in the gate. Passes O, Rt and M run on the sim
// thread itself (budget 0, one go); P, T and L (lots), whose EA follow-ups (realm reinsert, road recompute, lot post)
// are main-thread callers or have main-thread readers that walk the structures, run in ONE main-thread job (budget 0)
// while the sim thread waits in the gate. Verify and rollback of the S-set run as before.
// R-set (render-only: root scene models of pass V, UH-6 effects and UH-5 fog [verified, docs/022 §8.8.36]; the camera
// has sim readers and stays S-set in the main S job, docs/022 §8.8.26 table): never read or written by the sim thread
// while SplitRender is on. Effects and fog run in the R-set's first chunk, before the first model. After the S-set verified, the gate hands it to the main thread
// through g_rq and returns; the main thread's frame-begin hook (SplitTick) walks the camera and the models, writes the
// camera and the models nearest the camera first, the rest in chunks of SplitBudgetMs per frame. Every chunk reads its
// own writes back at once (no frame between); a write that did not land is written once more, then the session is marked
// damaged (render and sim never stay apart silently). The model target is absolute (gate value + step), so a retry or an
// EA rewrite between frames from the already slid object cannot double the step. The next gate waits for the R-set.

static int g_splitBudgetMs = 2;          // [Rebase] SplitBudgetMs: R-set work per frame after the first (camera + nearest)
static volatile LONG g_rq;               // 0 idle, 1 handed to the main thread, 2 R-set running on the main thread
static volatile LONG g_vsPending;        // G-691 vacated-range scan (rebase-wr.inl): 0 idle, 1 armed or between slices, 2 a slice running
static LONG g_rFromSim;                  // R-set code entered on a thread other than the main thread (must stay 0)
static LONG g_rDone, g_rRetried, g_rDamaged;
static bool RealIsMain() { return GetCurrentThreadId() == RD(kMainIdP); }
static bool (*g_isMain)() = RealIsMain;
struct SplitCost { double sSimMs, sMainMs, rMs, rFirstMs, holdMs, uhMs; int rFrames, rChunks, rModels, rMis, rInView, rFrustum; LONG f0;
  LONG camFrame; int viewLate; float viewNear;   // §8.8.29 'Rd view': the S main job's frame, in-view models written later
  int cModels, uhLate; double cMs;   // §8.8.29 step 3: in-view models written in the commit frame, effects + fog after it, its ms
  int born;                           // models listed after the commit frame (kModelBorn: never shifted)
  // §8.8.29 "No stale model at draw": frames drawn while the R-set was unfinished, in-view unmoved models they showed (must
  // be 0), the most in one frame, frames whose cull frustum was not seen, models written ahead of their chunk
  int viewFrames, viewStale, viewMaxStale, viewUntested, viewAhead;
  // the same for the culls with their own cameras (mirror pre-pass, shadow, reflection, second shadow; kinds PK_*): unmoved
  // models they saw (must be 0), the most in one frame, per kind, culls seen, models the pass catch-up wrote, inline frames
  int passStale, passMaxStale, passKind[5], passCulls, passAhead, passInline;
  long bornFx, bornFog; int gateList; };   // I-022-145 late start: effects / fog made since the S commit; 1 gate list used
// §8.8.29 item 5 (NoBlackLayer): without a frustum (view test off), "in view" = within this many metres of the camera point
static const float kViewM = 150.0f;
static SplitCost g_sc;
static float g_camX, g_camZ;             // the camera point the R-set sorts by (slot +0x650 of the first controller [inferred])
static int g_rRes;
// [Rebase] HoldFallback (default 0; docs/022 §8.8.30): the gate waits for the R-set; a split run that cannot finish
// cleanly is rolled back (S and the R models written so far, to their gate values) and runs again under HoldMain.
// Triggers: 1 an R write that did not land after its retry, 2 R-set code entered off the main thread, 3 the model list
// changed while the R-set ran, 4 a worker thread woke while the R-set was pending, 5 the frame-begin hook did not fire
// within FirstSliceMs. [Rebase] ForceFallback=n (test only; refused with [Kit] Release=1) forces trigger n once.
static int g_holdFb, g_forceFb;
static volatile LONG g_rWait;            // the sim thread waits in the gate for this R-set (HoldFallback)
static volatile LONG g_fbTrig;           // the trigger the R-set ended with (0 none)
static LONG g_rFromSim0, g_fallbacks;
static const int kFbRerun = -20;        // Session: rolled back clean for the fallback; RunImpl runs the slide again under HoldMain
static const char* const kFbName[6] = { "-", "r-readback", "r-from-sim", "list-changed", "cross-thread", "frame-hook-timeout" };
static bool FbForced(int n) { if (g_forceFb != n) return false; g_forceFb = 0; Log("fallback: ForceFallback=%d forces %s once (test only)", n, kFbName[n]); return true; }
static DWORD g_rSomPP = 0x011D1CF8, g_rCamPP = 0x011E9400;   // kSomPP, kCamSvcPP (the self-check points them at fakes)                       // the gate's result, printed on the cost line at the R-set end

// view test (docs/022 §8.8.36) [verified, capstone on the Steam 1.67 copy]: F = 0x96B850() (cdecl; the camera's frustum
// camera+0x280 via [0x11E9400] -> +0x14 -> +0x8C -> +0xC, null without a camera); sphere test 0x68D130 (thiscall ecx = F,
// one arg: 16-byte-aligned {x, y, z, r}, ret 4, al = 1 inside every plane; no lock). At the frame-begin hook the frustum
// is the last consume's (pre-slide), so a model is tested at its gate position and at gate + step; in view if either is.
static const DWORD kViewFrustumFn = 0x0096B850, kViewSphereFn = 0x0068D130;
static const BYTE kViewFrustumBytes[5] = { 0xA1, 0x00, 0x94, 0x1E, 0x01 };                       // mov eax, [0x11E9400]
static const BYTE kViewSphereBytes[9] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x10 };  // push ebp ... sub esp, 0x10
static const float kViewR = 16.0f;   // conservative model radius for the order; the draw catch-up also tests EA's bound sphere +0x70
static int g_viewOk = -1;            // both functions' bytes as above (checked once; 0 = distance order only)
static DWORD RealViewF() {
  if (g_viewOk < 0) g_viewOk = Readable(kViewFrustumFn, 5) && !memcmp((const void*)(DWORD_PTR)kViewFrustumFn, kViewFrustumBytes, 5)
                            && Readable(kViewSphereFn, 9) && !memcmp((const void*)(DWORD_PTR)kViewSphereFn, kViewSphereBytes, 9);
  return g_viewOk ? ((DWORD(__cdecl*)())(DWORD_PTR)kViewFrustumFn)() : 0;
}
static bool RealInView(DWORD f, const float* s) { return (BYTE)T1(kViewSphereFn, f, (DWORD)(DWORD_PTR)s) != 0; }
static DWORD (*g_viewF)() = RealViewF;
static bool (*g_inView)(DWORD, const float*) = RealInView;
// NoBlackLayer (§8.8.29 step 3): the commit frame draws with the slid camera, so a model is in view if its moved place is
// (gate value in the pre-slide view) or, while not yet moved, its stale gate value is (gate - step in the pre-slide view);
// without a frustum the same two points within kViewM of the gate-frame camera point. NoBlackLayer=0 keeps the earlier
// test (gate, gate + step; no frustum = distance order only).
static bool ModelInView(DWORD f, const Item& it) {
  const float sg = g_noBlack ? -1.0f : 1.0f, x = Flt(it.ox), z = Flt(it.oz), x2 = x + sg * g_r.d[0][0], z2 = z + sg * g_r.d[0][1];
  if (!f) {
    const float ax = x - g_camX, az = z - g_camZ, bx = x2 - g_camX, bz = z2 - g_camZ;
    return ax * ax + az * az < kViewM * kViewM || bx * bx + bz * bz < kViewM * kViewM;
  }
  __declspec(align(16)) float s[4] = { x, RF(it.p + 0xB4), z, kViewR };
  if (g_inView(f, s)) return true;
  s[0] = g_noBlack ? x2 : Sh(x, g_r.d[0][0]); s[2] = g_noBlack ? z2 : Sh(z, g_r.d[0][1]);
  return g_inView(f, s);
}
static int ByCamDist(const void* a, const void* b);
// the R-set's order: models in view first, then the rest, each part nearest the camera first; returns how many in view
static int SplitOrder(Item* v, int n) {
  const DWORD f = n > 1 ? g_viewF() : 0; int nIn = 0;
  g_sc.rFrustum = f != 0;
  if (f || g_noBlack) for (int i = 0; i < n; i++) if (ModelInView(f, v[i])) { const Item t = v[i]; v[i] = v[nIn]; v[nIn++] = t; }
  if (nIn > 1) qsort(v, (size_t)nIn, sizeof(Item), ByCamDist);
  if (n - nIn > 1) qsort(v + nIn, (size_t)(n - nIn), sizeof(Item), ByCamDist);
  return nIn;
}
static int SplitUhR(RunState& r, int d);
static int ByCamDist(const void* a, const void* b) {
  const Item* x = (const Item*)a; const Item* y = (const Item*)b;
  const float ax = Flt(x->ox) - g_camX, az = Flt(x->oz) - g_camZ, bx = Flt(y->ox) - g_camX, bz = Flt(y->oz) - g_camZ;
  const float da = ax * ax + az * az, db = bx * bx + bz * bz;
  return da < db ? -1 : da > db ? 1 : 0;
}
// the model's value after direction dir (absolute: a retry writes the same value)
static DWORD ModelWant(const Item& it, int dir, int axis) {
  const DWORD o = axis ? it.oz : it.ox;
  if (g_r.nDirs == 2 && dir == 1) return o;
  return Bits(Sh(Flt(o), g_r.d[0][axis]));
}
// read back models [lo, hi) of direction dir right after their write (same call, no frame between)
static void ModelCheck(int dir, int lo, int hi) {
  for (int i = lo; i < hi; i++) {
    const Item& it = g_r.items[PS_V][i];
    if (it.a == kModelBorn || !HeldIn(it, g_r.win[0], Flt(it.ox), Flt(it.oz))) continue;
    const DWORD wx = ModelWant(it, dir, 0), wz = ModelWant(it, dir, 1);
    if (RD(it.p + 0xB0) == wx && RD(it.p + 0xB8) == wz) continue;
    __declspec(align(16)) float m[16]; memcpy(m, (const void*)(DWORD_PTR)(it.p + 0x80), 64);
    m[12] = Flt(wx); m[14] = Flt(wz); if (g_modelWrite) g_modelWrite(it.p, m);
    g_rRetried++;
    if (RD(it.p + 0xB0) != wx || RD(it.p + 0xB8) != wz) { g_sc.rMis++; Mismatch(kHolder[H_MODEL], it.id, 0xB0, wx, RD(it.p + 0xB0), false); }
  }
}
static void CostLine(int res);
// HoldFallback: the walk's list goes to the gate (its rollback writes each model back, FreeRun frees it)
static void SplitKeepList() { if (g_r.items[PS_V] != g_items[3]) { free(g_items[3]); g_items[3] = g_r.items[PS_V]; } }
static void SplitEnd(const char* why) {
  if (why) { g_rDamaged++; SetDamaged(why); }
  UhFrameEnd(!why && g_r.oneWay && g_uhFrame);
  g_sc.rMs = g_now() - g_sc.rMs; g_sc.rFrames = (int)(g_frame() - g_sc.f0) + 1;
  Log("split R done: %s, models %d (in view %d, frustum %s), chunks %d over %d frames, %.2f ms (first %.2f ms, effects + fog %.2f ms), retried %ld, mismatches %d, R from sim %ld",
      why ? why : "ok", g_sc.rModels, g_sc.rInView, g_sc.rFrustum ? "yes" : "no", g_sc.rChunks, g_sc.rFrames, g_sc.rMs, g_sc.rFirstMs, g_sc.uhMs, g_rRetried, g_sc.rMis, g_rFromSim);
  g_rDone++;
  if (g_r.nDirs == 1)
    Log("Rd view: %d in-view models not moved in the commit frame (camera in the S job of frame %ld, first R chunk at frame %ld, nearest %.0f m; in view = %s); "
        "commit frame: models %d (%.2f ms), effects + fog %s; late kinds: %s; at draw: in-view unmoved %d over %d frames (max %d, no frustum %d), "
        "moved ahead of their chunk %d",
        g_sc.viewLate, g_sc.camFrame, g_sc.f0, g_sc.viewNear < 0 ? 0.0f : g_sc.viewNear, g_sc.rFrustum ? "frustum" : "within 150 m of the camera",
        g_sc.cModels, g_sc.cMs, g_sc.uhLate ? "no" : "yes",
        g_sc.viewLate && g_sc.uhLate ? "models, effects + fog" : g_sc.viewLate ? "models" : g_sc.uhLate ? "effects + fog" : "none",
        g_sc.viewStale, g_sc.viewFrames, g_sc.viewMaxStale, g_sc.viewUntested, g_sc.viewAhead);
  if (g_r.nDirs == 1)
    Log("Rd passes: unmoved models in mirror / shadow / reflection culls %d over %d frames (max %d; mirror %d, shadow %d, reflection %d, shadow2 %d; culls seen %d), "
        "moved ahead by the pass catch-up %d, inline cull frames %d",
        g_sc.passStale, g_sc.viewFrames, g_sc.passMaxStale, g_sc.passKind[1], g_sc.passKind[2], g_sc.passKind[3], g_sc.passKind[4], g_sc.passCulls,
        g_sc.passAhead, g_sc.passInline);
  if (g_rWait) SplitKeepList();   // the waiting gate prints the cost line and frees the run
  else { CostLine(g_rRes); if (g_r.items[PS_V] != g_items[3]) free(g_r.items[PS_V]); FreeRun(); }   // a commit-frame list is g_items[3]
  g_passMask = (1 << PS_N) - 1;
  InterlockedExchange(&g_rq, 0);
}
// The models walked again; r.items[PS_V] keeps only the ones still listed, in their order (a model erased since the
// R-set's walk is never written again); r.cursor and the in-view count follow the kept ones. add (§8.8.29 step 3, the R-set
// after a commit-frame start): models listed since are appended as kModelBorn, so the list equals a walk at the R-set start
// (HoldFallback's trigger 3 compares the same thing) but they are never shifted: the commit-frame walk ran after every
// S-set pass, so a model made since (R-9 background slice on this hook, park restore, page-in, EA streaming) was placed
// from new-frame data; shifting it again would move it twice. A rollback moves them back by the step (RollbackBody).
// 1 = the list changed, 0 = the same, -1 = the walk failed (or no memory for add).
static int ByPtr(const void* a, const void* b) { const DWORD x = ((const Item*)a)->p, y = ((const Item*)b)->p; return x < y ? -1 : x > y; }
static int SplitRelist(bool add = false) {
  RunState& r = g_r; int att = 0, cap = r.n[PS_V] + 64; Item* now = NULL;
  const int n = Walk([&](Item* o, int c) { return EnumModels(RD(g_rSomPP), o, c, &att); }, &now, &cap, kWalkMax);
  if (n < 0) { free(now); return -1; }
  Item* v = r.items[PS_V]; const int n0 = r.n[PS_V]; int k = 0, kc = 0, ki = 0;
  if (n > 1) qsort(now, (size_t)n, sizeof(Item), ByPtr);
  for (int i = 0; i < n; i++) now[i].a = 0;   // a = 1: still in our list
  for (int i = 0; i < n0; i++) {
    Item* h = n ? (Item*)bsearch(&v[i], now, (size_t)n, sizeof(Item), ByPtr) : NULL;
    if (!h || h->id != v[i].id) continue;
    h->a = 1; kc += i < r.cursor; ki += i < g_sc.rInView; v[k++] = v[i];
  }
  const int nNew = n - k;
  if (add && nNew > 0) {
    Item* nv = (Item*)malloc((size_t)(k + nNew) * sizeof(Item));
    if (!nv) { free(now); return -1; }
    memcpy(nv, v, (size_t)k * sizeof(Item));
    for (int i = 0, j = k; i < n; i++) if (!now[i].a) { nv[j] = now[i]; nv[j++].a = kModelBorn; }
    g_sc.born += nNew;
    if (g_items[3] == v) g_items[3] = nv;
    free(v); r.items[PS_V] = nv; k += nNew;
  }
  free(now); r.n[PS_V] = k; r.cursor = kc; g_sc.rInView = ki;
  return k != n0 || n != n0;
}
// HoldFallback: the R-set stops; the gate rolls back (models from r.items[PS_V] at their walk values) and runs again
static void SplitFallbackEnd(int t) {
  g_sc.rMs = g_now() - g_sc.rMs; g_sc.rFrames = (int)(g_frame() - g_sc.f0) + 1;
  Log("split R: fallback %s after %d chunks (%d models back to their gate values in the rollback)", kFbName[t], g_sc.rChunks, g_r.n[PS_V]);
  // effects and fog are main-thread lists: put back here (the gate's rollback runs on the sim thread; its second undo is a no-op)
  if (g_uhFx) UhFxUndo(g_r.oneWay);
  if (g_uhScene) { const int fb = UhFogUndo(RD(g_rSomPP)); if (fb) Log("UH-5 rollback (fallback): fog records written back %d", fb); }
  SplitKeepList();
  g_passMask = (1 << PS_N) - 1;
  InterlockedExchange(&g_fbTrig, t);
  InterlockedExchange(&g_rq, 0);
}
// the R-set start (main thread): models walked and ordered, then UH-6 effects and UH-5 fog, every direction, before the
// first model (R-class, §8.8.36). 1 = started; 0 = the walk failed (nothing written, v freed); -1 = an effect or fog list
// of unknown shape (r.abortWhy set; some may be written)
// I-022-145 (docs/022 §8.8.29 "Late path: born kept apart"): the late R-set start (NoBlackLayer=0, or the commit frame
// skipped: S job on the sim thread, list walk failed) has the gate list of the S job's end: models sorted by pointer (id
// checked), effects and fog in rebase-uh.inl (UhGateTake). -1 = none (round trip, or the walk failed: every model counts).
static Item* g_gateM; static int g_gateMN = -1; static bool g_gateTried;
static void SplitGateFree() { free(g_gateM); g_gateM = NULL; g_gateMN = -1; g_gateTried = false; UhGateFree(); }
static void SplitGateTake() {
  SplitGateFree(); g_gateTried = true;
  int att = 0, cap = 16384; Item* v = NULL;
  const int n = Walk([&](Item* o, int c) { return EnumModels(RD(g_rSomPP), o, c, &att); }, &v, &cap, kWalkMax);
  if (n < 0) { free(v); Log("WARN split R: gate list at the S commit: model lists of unexpected shape (the late start cannot tell born models)"); }
  else { if (n > 1) qsort(v, (size_t)n, sizeof(Item), ByPtr); g_gateM = v; g_gateMN = n; }
  UhGateTake(RD(g_rSomPP));
  Log("split R: gate list at the S commit for the late start: models %d, effects %d, fog records %d", g_gateMN, g_uhGateFxN, g_uhGateFogN);
}
static bool SplitCamNow(float* x, float* z) {   // the camera point (controller +0x650 / +0x658), new frame after pass L
  const DWORD cs = RD(g_rCamPP), glue = cs ? RD(cs + 0x14) : 0, c = glue ? RD(glue + 0x94) : 0;
  if (!c || RD(c) != kCamVt) return false;
  *x = RF(c + 0x650); *z = RF(c + 0x658); return true;
}
static int SplitBegin(RunState& r) {
  int attached = 0, capV = 16384;
  Item* v = NULL;
  const int nV = Walk([&](Item* o, int c) { return EnumModels(RD(g_rSomPP), o, c, &attached); }, &v, &capV, kWalkMax);
  if (nV < 0) { free(v); return 0; }
  g_camX = g_camZ = 0;   // the camera slid with the S-set: its point now is the new frame's
  SplitCamNow(&g_camX, &g_camZ);
  // the models' ox / oz are gate (old-frame) values: compare them with the camera in the same frame (a one-way slide's
  // camera already moved by the step, unless the run left it unshifted)
  if (r.nDirs == 1 && !r.camSkip) { g_camX -= r.d[0][0]; g_camZ -= r.d[0][1]; }
  g_sc.rChunks = 0; g_sc.rMis = 0; g_sc.viewLate = 0; g_sc.viewNear = -1;
  g_sc.viewFrames = g_sc.viewStale = g_sc.viewMaxStale = g_sc.viewUntested = g_sc.viewAhead = 0;
  g_sc.passStale = g_sc.passMaxStale = g_sc.passCulls = g_sc.passAhead = g_sc.passInline = 0; memset(g_sc.passKind, 0, sizeof g_sc.passKind);
  g_sc.born = 0; g_sc.bornFx = g_sc.bornFog = 0;
  // I-022-145: a late start (no commit frame) with the S commit's gate list: a model not in it was placed since, in the new
  // frame (script tail, EA streaming): kept as born (never written, a rollback moves it back by the step), as SplitRelist
  if (g_gateMN >= 0)
    for (int i = 0; i < nV; i++) {
      const Item* g = (const Item*)bsearch(&v[i], g_gateM, (size_t)g_gateMN, sizeof(Item), ByPtr);
      if (!g || g->id != v[i].id) { v[i].a = kModelBorn; g_sc.born++; }
    }
  g_sc.rInView = SplitOrder(v, nV);
  r.items[PS_V] = v; r.n[PS_V] = nV; g_sc.rModels = nV;
  r.dir = r.step = r.cursor = 0; r.done = 0; r.abortWhy = NULL;
  const double tu = g_now();
  g_uhGateUse = g_gateMN >= 0;   // effects and fog: only the ones listed at the S commit (UhGateTake)
  for (int d = 0; !r.load && d < r.nDirs; d++) if (SplitUhR(r, d) < 0) { g_uhGateUse = 0; return -1; }
  g_uhGateUse = 0; g_sc.bornFx = g_uhBornFx; g_sc.bornFog = g_uhBornFog;
  g_sc.uhMs = g_now() - tu;
  return 1;
}
// [Rebase] NoBlackLayer (§8.8.29 step 3): set by SplitDriveS around the main S job of a one-way split slide. When that job's
// passes are done (pass L wrote the camera), the R-set starts in the same main-thread job: effects, fog and every in-view
// model (SplitOrder's in-view part) are written before Renderer_BeginFrame of the camera's frame, so that frame draws the
// camera and what it sees in one frame. The rest of the models follow in the frame-begin chunks (out of view). A failed S
// verify rolls them back with the S-set: RollbackBody writes r.items[PS_V] back to the gate values and undoes effects and
// fog, on the main thread (pass V has a slice, MainOnlyPending). Main thread only: an S job on the sim thread (the
// frozen-main fallback) leaves it to the R-set as before (no frame is drawn meanwhile).
static bool g_rPre;   // the R-set started in the commit frame (SplitStep continues it)
// g_rPreLive (rebase.cpp): commit frame written, R-set not yet handed over (S verify window): the hook runs SplitViewTick
static void SplitCommitFrame() {
  RunState& r = g_r;
  if (!g_commitR || r.nDirs != 1) return;
  if (g_commitR == 2 || !g_isMain()) { SplitGateTake(); return; }   // I-022-145: late start, born kept apart there
  const double t = g_now();
  const int b = SplitBegin(r);
  if (b == 0) { Log("split R: commit frame: model lists of unexpected shape; the R-set walks them at its start (late)"); SplitGateTake(); return; }
  g_sc.rMs = t; g_sc.f0 = g_frame();
  SplitKeepList();   // g_items[3] owns the list: a failed S verify rolls it back, FreeRun frees it
  g_rPre = true; g_sc.uhLate = 0;
  Stats& st = r.st[0][PS_V]; st.slices++;   // MainOnlyPending: a rollback of this run waits for the main thread
  if (b < 0) { Log("ERROR split R commit frame: %s; the S-set rolls back", r.abortWhy); return; }   // RunOver: the gate's rollback undoes it
  // in-view models, through pass V's writer (absolute target: the later chunks may write them once more, same value)
  const double ps = g_now();
  g_modelWin = r.win[0]; g_modelBack = 0; r.wrote = 1;
  const int nIn = g_sc.rInView;
  for (int i = 0; i < nIn; i++) { st.shifted += Apply(r.items[PS_V][i], r.win[0], r.d[0][0], r.d[0][1]); st.items++; }
  st.ms += g_now() - ps;
  ModelCheck(0, 0, nIn);
  for (r.step = 0; PassAt(0, r.step) != PS_V; r.step++) {}
  r.dir = 0; r.cursor = nIn;
  g_sc.cModels = nIn; g_sc.rChunks = 1; g_sc.cMs = g_sc.rFirstMs = g_now() - t;
  g_rPreLive = true;   // the commit frame draws next; the pre-draw hook covers every frame until the R-set ends
}
// §8.8.29 "No stale model at draw" (case 2; exact since 2026-12-04, I-022-147 closed): every frame while a one-way R-set
// is unfinished (from the commit frame on, the S verify window included), the frustum the cull will use is known before
// anything is drawn. Frame order [verified, capstone, Steam 1.67]: MainLoop step 4 (0x588E00 at 0xECAA50: the S job, then
// RenderSystemService_Update 0x6E3620: FrameDb consume 0x693780 = this frame's camera, camera follow-ups 0x6E8500), then
// Renderer_BeginFrame 0x6EBB70 at 0xECAAE9 (pre-passes on their own stack cameras, then the cull jobs), and the main cull
// Renderer_CullMainView 0x6F1B00 builds its frustum with CullFrustum_FromCamera 0x68D9E0 (this = frustum, arg = camera
// [SceneManager+0x24], SceneManager = [0x11D1860]) at 0x6F1B1B and culls with it.
// Catch-up (SplitDrawTick, main thread, right before every Renderer_BeginFrame call: 0xECAAE9, 0xECA047 video capture,
// 0xECA2D4 window-message frame, 0x7EBBBD): the frustum is built by EA's 0x68D9E0 from that camera, the same function on the
// same input the cull uses; every unmoved model whose stale place or moved place (gate + step) is in it, and the rest of
// SplitOrder's in-view part, is written now, ahead of its chunk (absolute target: a later write is the same value). A
// place is in view if a 16 m sphere at the model's position or EA's own world bound sphere (model +0x70, the sphere the
// cull tests [verified docs/049]) at that place is. No camera: nothing is drawn [inferred], nothing to do.
// Detector (SplitCullSeen, at 0x6F1B1B after 0x68D9E0 returns, any thread): every gate model still at its gate value is
// tested against the frustum the cull just built; the most in one cull of the frame is what the frame drew stale. The
// frame-begin hook logs it for the frame before (line per frame; must be 0).
// No exact view (a site's bytes differ, or 0x68D9E0 / 0x68D130 not as expected): the rest is written at the next
// frame-begin (one longer frame, never drawn stale; the commit frame's in-view part as before).
static const DWORD kCullFrFn = 0x0068D9E0, kScenePP = 0x011D1860;
static const BYTE kCullFrBytes[12] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00 };
static int g_drawP;                      // 1: every pre-draw site hooked and 0x68D9E0 as above (the exact catch-up runs)
static bool g_viewCatch = true;          // self-check contrast only (false = detector alone)
static __declspec(align(16)) BYTE g_drawFr[0x600];   // 0x68D9E0 writes up to +0x41F [verified: its stores and 0x68C360's]
static DWORD RealDrawF() {
  const DWORD s = RD(kScenePP), cam = s ? RD(s + 0x24) : 0;
  if (!cam) return 0;
  T1(kCullFrFn, (DWORD)(DWORD_PTR)g_drawFr, cam);
  return (DWORD)(DWORD_PTR)g_drawFr;
}
static DWORD (*g_drawF)() = RealDrawF;
static bool ViewExact() { return g_drawP && g_viewOk != 0; }
// is the model drawn at its gate place moved by (mx, mz)? 16 m at the position, and EA's bound sphere moved with it
static bool DrawnAt(DWORD f, const Item& it, float mx, float mz) {
  const float x = Flt(it.ox), z = Flt(it.oz), px = x + mx, pz = z + mz;
  __declspec(align(16)) float s[4] = { px, RF(it.p + 0xB4), pz, kViewR };
  if (g_inView(f, s)) return true;
  const float r = RF(it.p + 0x7C);
  if (!(r > 0.0f)) return false;
  s[0] = RF(it.p + 0x70) - RF(it.p + 0xB0) + px; s[1] = RF(it.p + 0x74); s[2] = RF(it.p + 0x78) - RF(it.p + 0xB8) + pz; s[3] = r;
  return g_inView(f, s);
}
static void SplitViewTick(RunState& r, DWORD f) {
  if (r.nDirs != 1 || r.dir != 0 || r.step > PS_V || (r.step < PS_V && r.cursor)) return;
  r.step = PS_V;   // dir 0: step = pass; a late start's Slice would skip the passes before V (passMask)
  Item* v = r.items[PS_V]; const int n = r.n[PS_V];
  if (!g_viewCatch || r.cursor >= n) return;
  int k = r.cursor > g_sc.rInView ? r.cursor : g_sc.rInView; if (k > n) k = n;
  if (!ViewExact()) k = n;
  else if (!f) return;
  else
    for (int i = k; i < n; i++) {
      const Item& it = v[i];
      if (it.a == kModelBorn || !HeldIn(it, r.win[0], Flt(it.ox), Flt(it.oz))) continue;
      const float x = Flt(it.ox), z = Flt(it.oz);
      if (DrawnAt(f, it, 0, 0) || DrawnAt(f, it, Sh(x, r.d[0][0]) - x, Sh(z, r.d[0][1]) - z)) { const Item t = v[i]; v[i] = v[k]; v[k++] = t; }
    }
  if (k <= r.cursor) return;
  Stats& st = r.st[0][PS_V]; const double ps = g_now();
  g_modelWin = r.win[0]; g_modelBack = 0; r.wrote = 1;
  for (int i = r.cursor; i < k; i++) { st.shifted += Apply(v[i], r.win[0], r.d[0][0], r.d[0][1]); st.items++; }
  st.ms += g_now() - ps;
  g_sc.viewAhead += k - r.cursor; r.cursor = k;
}
// §8.8.29 case 2b (docs/022 "Shadow, reflection and mirror culls"): the culls with their own cameras [verified, capstone,
// Steam 1.67; roles per the modernization repo docs/46, names inferred]. Each builds its frustum with the same
// 0x68D9E0 right before its cull, from a camera it does not share with the main view:
//   PK_RTT     0x6DF907 in SceneCullFilter_Render 0x6DF8E0 <- pre-pass 0x6DFEC0 (planar reflection render-to-texture, e.g.
//              mirrors [inferred: shares the reflection helper 0x6DF560 with 0x6EDC70]) <- Renderer_BeginFrame 0x6EBC62, main
//              thread, every frame with !Renderer+0x2A2, after the pre-draw hook
//   PK_SHADOW  0x6EBEBE in Renderer_CullShadowView 0x6EBE30: camera +0x2C fitted to the view in the same call (0x723BE0)
//   PK_REFL    0x6EA2FB in Renderer_CullReflectionView 0x6EA260: camera +0x30, set by 0x6EDC70 in Renderer_DrawScene
//   PK_SHADOW2 0x6EC023 in Renderer_CullShadow2View 0x6EBF50: camera +0x34 fitted in the same call (0x723BE0)
// The last three are frame jobs (310 / 314 / 320) submitted by Renderer_BeginFrame when Renderer+0x28F (= +0x26C threaded
// render and the jobs made, Renderer_ChooseFrameJobs 0x6EBA90) is set, else run inline on the main thread in
// Renderer_DrawScene 0x6F3F90 (shadow, main, reflection, shadow2, sort, then the draws). Their cameras do not exist before
// the cull (fitted in the job, or set after the submit), so no pre-draw frustum can cover them; and a model write from a
// job thread would race the other culls. So while the R-set is unfinished the job choice hook (0x6EBC71, right after
// 0x6EBA90 returns) clears +0x28F for that frame when one of the three is on: EA's own inline mode (every reader of
// +0x28F, EndFrame's waits included, takes the inline path [verified: 0x6E8839, 0x6ED0C0, 0x6F102C, 0x6F14A0, 0x6F1F0F,
// 0x6F3C93, 0x6F3D33, 0x6F3FAE]); the next frame's 0x6EBA90 sets it again. Then every pass cull runs on the main thread
// and its frustum hook writes, before that cull, every unmoved model whose stale or moved place is in the pass's own
// frustum (SplitViewTick on that frustum), then counts what the cull sees. A model written by a later pass had neither
// place in any earlier frustum (that pass would have written it), so no earlier cull's result changes.
enum { PK_MAIN, PK_RTT, PK_SHADOW, PK_REFL, PK_SHADOW2, PK_N };
static const DWORD kPassSite[PK_N] = { 0x006F1B1B, 0x006DF907, 0x006EBEBE, 0x006EA2FB, 0x006EC023 };
static const DWORD kChooseSite = 0x006EBC71, kChooseFn = 0x006EBA90;   // `call 0x6EBA90` in Renderer_BeginFrame, ecx = esi = Renderer
static int g_passP;                      // 1: the four pass sites and the job choice hooked (the pass catch-up runs)
static bool g_passCatch = true;          // self-check mutation only (false = detector alone)
// detector state: armed by the pre-draw hook (g_dFrame: its frame), read and cleared at the next frame-begin
static LONG g_dFrame;
static volatile LONG g_dArm, g_dBusy, g_dSt, g_dUn, g_dCalls, g_dFault, g_pSt[PK_N], g_pCalls[PK_N], g_pInline;
static volatile DWORD g_dLastF; static volatile LONG g_dLastK;   // the last cull seen (the stub self-check)
static void AtomMax(volatile LONG* p, LONG v) { LONG o; while ((o = *p) < v && InterlockedCompareExchange(p, v, o) != o) {} }
// a pass cull's frustum, main thread, R-set unfinished: write the unmoved models in it before the cull reads them
static void SplitPassCatch(DWORD f) {
  __try {
    RunState& r = g_r; const int c0 = r.cursor;
    SplitViewTick(r, f);
    if (r.cursor > c0) { ModelCheck(0, c0, r.cursor); g_sc.passAhead += r.cursor - c0; }
  }
  __except (Fault("split R pass view", GetExceptionInformation())) { g_rPreLive = false; g_rDamaged++; Log("RESULT FAIL split R pass view fault (damaged; do not save)"); }
}
static void __cdecl SplitCullSeen(DWORD f, int kind) {
  g_dLastF = f; g_dLastK = kind;
  if (kind != PK_MAIN && f && g_passCatch && g_passP && (g_rPreLive || g_rq == 2) && ViewExact() && g_isMain()) SplitPassCatch(f);
  if (!g_dArm) return;
  InterlockedIncrement(&g_dBusy);
  if (g_dArm) {
    __try {
      const RunState& r = g_r; const Item* v = r.items[PS_V]; const int n = v ? r.n[PS_V] : 0; LONG st = 0, un = 0;
      for (int i = 0; i < n; i++) {
        const Item& it = v[i];
        if (it.a == kModelBorn || !HeldIn(it, r.win[0], Flt(it.ox), Flt(it.oz)) || RD(it.p + 0xB0) != it.ox || RD(it.p + 0xB8) != it.oz) continue;
        un++;
        if (DrawnAt(f, it, 0, 0)) st++;
      }
      if (kind == PK_MAIN) { AtomMax(&g_dSt, st); AtomMax(&g_dUn, un); InterlockedIncrement(&g_dCalls); }
      else { AtomMax(&g_pSt[kind], st); InterlockedIncrement(&g_pCalls[kind]); }
    } __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_dFault); }
  }
  InterlockedDecrement(&g_dBusy);
}
// right after Renderer_ChooseFrameJobs (main thread, R = the renderer): the pass culls of this frame run inline
static void __cdecl SplitJobsTick(DWORD R) {
  if (!R || !g_passCatch || !g_passP || !(g_rPreLive || g_rq == 2) || !ViewExact() || !g_isMain()) return;
  __try {
    volatile BYTE* b = (volatile BYTE*)(DWORD_PTR)R;
    if (!b[0x28F] || !(b[0x28E] || RD(R + 0x294) || b[0x29C])) return;   // inline already, or no pass job this frame
    b[0x28F] = 0; g_sc.passInline++; g_pInline = 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// frame-begin: the frame the pre-draw hook armed is drawn; its count goes to the line and the summary
static void SplitViewFlush() {
  if (!g_dArm) return;
  const LONG fr = g_dFrame;
  InterlockedExchange(&g_dArm, 0);
  while (g_dBusy) YieldProcessor();   // a cull still counting (it reads the R-set lists)
  const int stale = g_dSt, un = g_dUn; const bool seen = g_dCalls > 0 && !g_dFault;
  g_sc.viewFrames++; g_sc.viewStale += stale; if (stale > g_sc.viewMaxStale) g_sc.viewMaxStale = stale; if (!seen) g_sc.viewUntested++;
  Log("split R view: frame %ld drawn with %d in-view models unmoved (unmoved %d, frustum %s)", fr, stale, un, seen ? "yes" : "no");
  int ps = 0, pc = 0;
  for (int k = PK_RTT; k < PK_N; k++) { ps += g_pSt[k]; pc += g_pCalls[k]; g_sc.passKind[k] += g_pSt[k]; }
  g_sc.passStale += ps; g_sc.passCulls += pc; if (ps > g_sc.passMaxStale) g_sc.passMaxStale = ps;
  Log("split R passes: frame %ld culls saw %d unmoved models (mirror %ld, shadow %ld, reflection %ld, shadow2 %ld; culls %d, inline %s)",
      fr, ps, g_pSt[PK_RTT], g_pSt[PK_SHADOW], g_pSt[PK_REFL], g_pSt[PK_SHADOW2], pc, g_pInline ? "yes" : "no");
}
// right before Renderer_BeginFrame (main thread): the exact catch-up, then the detector is armed for this frame's culls
static void SplitDrawTick() {
  if (!(g_rPreLive || g_rq == 2) || !g_isMain()) return;
  __try {
    RunState& r = g_r; const int c0 = r.cursor;
    if (ViewExact()) SplitViewTick(r, g_drawF());
    if (r.cursor > c0) ModelCheck(0, c0, r.cursor);
    if (!g_dArm) { g_dSt = g_dUn = g_dCalls = g_dFault = g_pInline = 0; for (int k = 0; k < PK_N; k++) g_pSt[k] = g_pCalls[k] = 0; g_dFrame = g_frame(); InterlockedExchange(&g_dArm, 1); }
  }
  __except (Fault("split R view", GetExceptionInformation())) { g_rPreLive = false; g_rDamaged++; Log("RESULT FAIL split R view fault (damaged; do not save)"); }
}
// one frame of R-set work, main thread only
static void SplitStep() {
  RunState& r = g_r;
  const double t = g_now();
  if (g_rq == 1) {
    if (InterlockedCompareExchange(&g_rq, 2, 1) != 1) return;   // HoldFallback: the gate took it back (trigger 5)
    g_rPreLive = false;
    if (g_rPre) {   // started in the commit frame: the list again as at this start (R-9's step and EA ran since)
      const int ch = SplitRelist(true);
      if (ch < 0 && g_rWait) { SplitFallbackEnd(3); return; }
      if (ch < 0) { SplitEnd("split R lists of unexpected shape"); return; }
      Log("split R: models born since the commit frame %d (placed in the new frame, never shifted), list %d", g_sc.born, r.n[PS_V]);
      g_sc.rModels = r.n[PS_V]; r.done = 0;
    } else {
      g_sc.rMs = t; g_sc.f0 = g_frame();
      g_sc.uhLate = r.nDirs == 1 && !r.load && (g_uhFx || g_uhScene);   // effects + fog after the commit frame
      const int b = SplitBegin(r);
      if (r.nDirs == 1 && g_gateTried)
        Log("split R: late start: born since the S commit: models %d, effects %ld, fog records %ld (placed in the new frame, never shifted)%s",
            g_sc.born, g_sc.bornFx, g_sc.bornFog, g_gateMN < 0 ? "; no gate model list: models cannot be told" : "");
      g_sc.gateList = g_gateMN >= 0; SplitGateFree();
      if (b == 0 && g_rWait) { SplitFallbackEnd(3); return; }   // nothing written yet
      if (b == 0) { r.items[PS_V] = NULL; SplitEnd("split R lists of unexpected shape"); return; }
      if (b < 0) { SplitEnd(r.abortWhy); return; }   // unknown shape: damaged
    }
    g_passMask = 1 << PS_V;
  }
  // models: budget per frame (the first frame also has the camera, so the models nearest it land with it)
  const int d0 = r.dir, c0 = r.cursor;
  if (!ViewExact()) SplitViewTick(r, 0);   // no exact view: the rest now (with it, the pre-draw hook catches up)
  const int done = Slice((double)g_splitBudgetMs);
  g_sc.rChunks++;
  // each direction's range of this chunk, minus what a later direction of the same chunk wrote again (from 0)
  int covered = 0;
  for (int k = (r.dir < r.nDirs ? r.dir : r.nDirs - 1); k >= d0; k--) {
    const int lo = k == d0 ? c0 : 0, hi = k == r.dir ? r.cursor : r.n[PS_V];
    if (hi > lo && hi > covered) ModelCheck(k, lo > covered ? lo : covered, hi);
    if (hi > covered) covered = hi;
  }
  if (g_sc.rChunks == 1) g_sc.rFirstMs = g_now() - t;   // a commit-frame start counted as chunk 1
  // §8.8.29: every R chunk runs at a frame-begin after the S main job's frame (the remote-call job runs at frame step 4,
  // before Renderer_BeginFrame; the hook is the loop's first call), so a one-way slide's in-view models are counted here
  if (r.nDirs == 1 && d0 == 0)
    for (int i = c0; i < (r.dir == 0 ? r.cursor : r.n[PS_V]); i++) {
      const Item& it = r.items[PS_V][i];
      if (it.a == kModelBorn || !HeldIn(it, r.win[0], Flt(it.ox), Flt(it.oz))) continue;
      const float ax = Flt(it.ox) - g_camX, az = Flt(it.oz) - g_camZ, dd = sqrtf(ax * ax + az * az);
      if (g_sc.rFrustum || g_noBlack ? i >= g_sc.rInView : dd >= kViewM) continue;   // SplitOrder put the in-view models first
      g_sc.viewLate++;
      if (g_sc.viewNear < 0 || dd < g_sc.viewNear) g_sc.viewNear = dd;
    }
  if (r.abortWhy) { SplitEnd(r.abortWhy); return; }   // UH-6 / UH-5 shapes changed under us: unknown state, damaged
  if (g_rWait) {   // HoldFallback: triggers 1, 2, 4 after every chunk, 3 at the end
    int f = g_sc.rMis || FbForced(1) ? 1 : g_rFromSim != g_rFromSim0 || FbForced(2) ? 2 : (g_park && !g_park->idle) || MonoBusy() || FbForced(4) ? 4 : 0;
    if (f || done) {
      const int ch = SplitRelist();
      if (ch < 0) { SplitEnd("split R lists of unexpected shape"); return; }
      if (!f && (ch || FbForced(3))) f = 3;
      if (f) { SplitFallbackEnd(f); return; }
    }
  }
  if (done) SplitEnd(g_sc.rMis ? "split R write did not land" : NULL);
}
// the frame-begin hook (main thread): nothing to do costs one load
static void StripTick();   // rebase-strip-bg.inl: [Rebase] StripBackground slices on the same hook
static void (*g_stripTick)() = StripTick;   // the self-check's fake strip slice (it makes a model before the R-set start)
static void StripPreTick();   // rebase-strip-pre.inl: [Rebase] StripPrebuild, the strip of the next likely slide built ahead
static int VsTick();   // rebase-wr.inl: [Rebase] VacatedScan, one scan slice alone in its frame (G-691)
static void SplitTick() {
  if (g_vsPending == 1 && VsTick()) {}
  else if (g_sbPending == 1) g_stripTick();
  else if (g_stripPre) StripPreTick();
  if (g_dArm && g_isMain()) SplitViewFlush();   // the frame the pre-draw hook armed is drawn
  if (!g_rq) {
    if (!g_rPreLive || !g_isMain() || ViewExact()) return;
    __try { const int c0 = g_r.cursor; SplitViewTick(g_r, 0); if (g_r.cursor > c0) ModelCheck(0, c0, g_r.cursor); }
    __except (Fault("split R view", GetExceptionInformation())) { g_rPreLive = false; g_rDamaged++; Log("RESULT FAIL split R view fault (damaged; do not save)"); }
    return;
  }
  if (!g_isMain()) { InterlockedIncrement(&g_rFromSim); return; }
  __try { SplitStep(); }
  __except (Fault("split R", GetExceptionInformation())) { InterlockedExchange(&g_rq, 0); g_rDamaged++; Log("RESULT FAIL split R fault (damaged; do not save)"); }
}
// HoldFallback, sim thread, after the S verify: wait for the R-set. 0 done (or damaged), 1..5 the trigger, -1 the R-set
// started and the main thread stopped running it for 30 s (its writer is main-only: nothing to roll back from here)
static int SplitAwaitR() {
  const double t0 = g_now();
  for (;;) {
    if (!g_rq) return g_fbTrig;
    const bool late = g_now() - t0 >= (double)(g_firstSliceMs > 0 ? g_firstSliceMs : g_fallbackMs);
    if (g_rq == 1 && (late || g_forceFb == 5) && InterlockedCompareExchange(&g_rq, 0, 1) == 1) {   // never started: nothing written
      if (!late) FbForced(5);
      return 5;
    }
    if (g_now() - t0 >= kCeilingMs) return -1;
    Sleep(1);
  }
}
// sim thread, top of Session: the last run's R-set first (it owns g_r until its end). 0 = idle; -1 = still pending at
// the 30 s ceiling (the main thread stopped running frames: a safety net, not a known case)
static int SplitWaitIdle() {
  if (!g_rq) return 0;
  const double t0 = g_now();
  while (g_rq) { if (g_now() - t0 >= kCeilingMs) return -1; Sleep(1); }
  Log("split: waited %.2f ms for the last run's R-set", g_now() - t0);
  return 0;
}
// the S-set: sim-thread passes in one go, then the main-thread passes in one job (no frame between their slots and
// their EA follow-ups); 0 done, 2 ceiling (Drive's codes; Drive's first-write refusal cannot happen: the sim part wrote)
static const int kSplitSimPasses = 1 << PS_O | 1 << PS_RT | 1 << PS_M;
static const int kSplitMainPasses = 1 << PS_P | 1 << PS_T | 1 << PS_RD | 1 << PS_L;
static int SplitDriveS() {
  RunState& r = g_r; const int sliceMs = g_sliceMs; int d = 0;
  g_passMask = kSplitSimPasses;
  double t = g_now();
  r.simSlices++; RunSliceGuarded(0, "sim");
  g_sc.sSimMs = g_now() - t;
  if (!r.fault && !r.abortWhy) {
    r.dir = r.step = r.cursor = 0; InterlockedExchange(&r.done, 0);
    g_passMask = kSplitMainPasses; g_sliceMs = 0;
    g_rPre = false; g_rPreLive = false; g_sc.cModels = 0; g_sc.cMs = 0; g_sc.uhLate = 0; SplitGateFree();
    // §8.8.29 step 3: 1 = the R-set starts in this job (SplitCommitFrame); 2 = late start, the job's end takes the gate list
    g_commitR = r.nDirs != 1 ? 0 : g_noBlack && !g_holdMain ? 1 : 2;
    t = g_now(); d = Drive(); g_sc.sMainMs = g_now() - t;
    g_commitR = 0;
    g_sc.camFrame = g_lastFrame;   // the main thread's frame when it took the S job (pass L: the camera)
    g_sliceMs = sliceMs;
  }
  g_passMask = (1 << PS_N) - 1;
  return d;
}

// ---- self-check: class coverage, split equal to serial, chunked R completes, no R-set work off the main thread ----
static bool g_fakeIsMain;
static bool FakeIsMain() { return g_fakeIsMain; }
static LONG FakeFrame0() { return 0; }
static double g_slowT;
static double SlowNow() { return g_slowT += 0.6; }   // 0.6 ms per clock read: a 1 ms budget ends a chunk at the next read
// docs/022 §8.8.26 table: every holder the gate writes has a class (S sim-read or unproven, R render-only, D none here)
static const char kHolderClass[H_N + 1] = "SSSSRSSSSSSS";   // object shape lot camera MODEL track road bridge pond pnode body cell
static DWORD FakeViewF() { return 0x1234; }
static bool FakeInView(DWORD f, const float* s) { return f == 0x1234 && s[0] >= 300.0f && s[3] > 0.0f; }   // half-space x >= 300
static bool FakeInSlab(DWORD f, const float* s) { return f == 0x1234 && s[0] >= 300.0f && s[0] <= 400.0f && s[3] > 0.0f; }
static float g_fkLo, g_fkHi;   // §8.8.29 case 2: a view slab in x that moves per frame (camera turn); the sphere radius counts
static float g_fkP[PK_N][2];   // §8.8.29 case 2b: each pass cull's own slab (frustum 0x2000 + kind)
// the stub self-check's stand-ins: 0x68D9E0 (thiscall, one arg, ret 4) and 0x6EBA90 (thiscall, no arg)
static volatile DWORD g_ffEcx, g_ffArg, g_ffEspIn, g_ffEspOut, g_ffEsi;
static void __fastcall FakeFr(DWORD ecx, DWORD, DWORD arg) { g_ffEcx = ecx; g_ffArg = arg; }
static void HookRel(BYTE* p, DWORD to); static int HookCullSite(DWORD site, DWORD frFn, int kind); static int HookJobChoice(DWORD site, DWORD fn);
static void __fastcall FakeChoose(DWORD ecx, DWORD) { ((BYTE*)(DWORD_PTR)ecx)[0x28F] = 1; ((BYTE*)(DWORD_PTR)ecx)[0x28E] = 1; }
static bool FakeInSlabR(DWORD f, const float* s) {
  const float* b = f == 0x1234 ? NULL : f > 0x2000 && f < 0x2000 + PK_N ? g_fkP[f - 0x2000] : NULL;
  if (f == 0x1234) return s[0] + s[3] >= g_fkLo && s[0] - s[3] <= g_fkHi;
  return b && s[0] + s[3] >= b[0] && s[0] - s[3] <= b[1];
}
// §8.8.29 step 3 + §8.8.38: the fake R-9 background slice (SplitTick runs it before the R-set start on the same hook) makes
// one scene model in the fake SOM at its new-frame place, as a strip slice, park restore or page-in would
static BYTE* g_fsModel; static DWORD g_fsSom;
static void FakeStripTick() {
  const DWORD b = RD(A(g_fsModel) + 0x10) % 0x409;
  RD(A(g_fsModel) + 8) = RD(g_fsSom + 4 + 4 * b); RD(g_fsSom + 4 + 4 * b) = A(g_fsModel) + 8;
  InterlockedExchange(&g_sbPending, 0);
}
static void SelfCheckSplit() {
  const LONG rfs = g_rFromSim, rfs0 = g_rFromSim0;   // its off-main SplitTick calls are fakes: the live `R from sim` counter must not keep them
  { int r = 0, s2 = 0; for (int h = 0; h < H_N; h++) { r += kHolderClass[h] == 'R'; s2 += kHolderClass[h] == 'S'; }
    Chk(r + s2 == H_N && kHolderClass[H_CAM] == 'S' && kHolderClass[H_MODEL] == 'R', "split: every holder has a class (R = scene models only)");
    const int all = (1 << PS_N) - 1;
    Chk((kSplitSimPasses | kSplitMainPasses | 1 << PS_V) == all && !(kSplitSimPasses & kSplitMainPasses) && !((kSplitSimPasses | kSplitMainPasses) & 1 << PS_V),
        "split: every pass in exactly one phase (sim S, main S job, R)"); }
  { // §8.8.36 view order: in view (gate or gate + step) first, each part nearest the camera first; no frustum = distance only
    DWORD (*vf)() = g_viewF; bool (*iv)(DWORD, const float*) = g_inView; const float cx = g_camX, cz = g_camZ; const int nb = g_noBlack; g_noBlack = 0;
    BYTE* mm = Z(0x100 * 5); Item it[5]; const float xs[5] = { 100.0f, 310.0f, 250.0f, 900.0f, 50.0f };
    ResetRun(); g_r.d[0][0] = 64.0f; g_r.d[0][1] = 0.0f; g_camX = g_camZ = 0.0f;
    for (int i = 0; i < 5; i++) { memset(&it[i], 0, sizeof(Item)); it[i].p = A(mm + 0x100 * i); it[i].ox = Bits(xs[i]); it[i].oz = Bits(0.0f); it[i].id = (u64)i; }
    g_viewF = FakeViewF; g_inView = FakeInView;
    const int nIn = SplitOrder(it, 5);   // in view: 310, 900 (gate) and 250 (gate + 64 = 314)
    Chk(nIn == 3 && it[0].id == 2 && it[1].id == 1 && it[2].id == 3 && it[3].id == 4 && it[4].id == 0 && g_sc.rFrustum == 1,
        "split view: models in view (gate or gate + step) first, then by camera distance");
    g_viewF = []() -> DWORD { return 0; };
    Chk(SplitOrder(it, 5) == 0 && it[0].id == 4 && it[4].id == 3 && g_sc.rFrustum == 0, "split view: no frustum = camera distance only");
    // NoBlackLayer (§8.8.29 step 3): in view in the commit frame = moved place (gate) or stale place seen from the slid
    // camera (gate - step); view slab 300..400, step +64: 310 by its gate, 450 by gate - step (386); 250 is not (gate + step
    // 314 was the old test's)
    g_noBlack = 1; g_viewF = FakeViewF; g_inView = FakeInSlab;
    const float xs2[5] = { 100.0f, 310.0f, 250.0f, 450.0f, 50.0f };
    for (int i = 0; i < 5; i++) { it[i].ox = Bits(xs2[i]); it[i].id = (u64)i; }
    Chk(SplitOrder(it, 5) == 2 && it[0].id == 1 && it[1].id == 3 && it[2].id == 4 && it[3].id == 0 && it[4].id == 2 && g_sc.rFrustum == 1,
        "split view (NoBlackLayer): in view = gate or gate - step in the pre-slide view, then by camera distance");
    // no frustum: within 150 m of the gate-frame camera point at gate or gate - step (50, 100); then the rest by distance
    g_viewF = []() -> DWORD { return 0; };
    Chk(SplitOrder(it, 5) == 2 && it[0].id == 4 && it[1].id == 0 && it[2].id == 2 && it[3].id == 1 && it[4].id == 3 && g_sc.rFrustum == 0,
        "split view (NoBlackLayer): no frustum = within 150 m at gate or gate - step first");
    g_noBlack = nb; g_viewF = vf; g_inView = iv; g_camX = cx; g_camZ = cz; _aligned_free(mm); ResetRun(); g_sc = SplitCost(); }
  double (*nw)() = g_now; g_now = SlowNow;
  void (*mw)(DWORD, const float*) = g_modelWrite; bool (*im)() = g_isMain; LONG (*fr)() = g_frame; const DWORD sp = g_rSomPP, cp = g_rCamPP; const int bud = g_splitBudgetMs;
  g_modelWrite = FakeModelWrite; g_isMain = FakeIsMain; g_frame = FakeFrame0;
  const int NM = 1200; BYTE* som = Z(0x1200); BYTE* models = Z((size_t)NM * 0x220); float* gate = (float*)calloc(NM * 2, sizeof(float)); float* ser = (float*)calloc(NM * 2, sizeof(float));
  static DWORD somP, camP; somP = A(som); camP = 0; g_rSomPP = A(&somP); g_rCamPP = A(&camP);
  for (int i = 0; i < NM; i++) {
    BYTE* m = models + i * 0x220; *(DWORD*)(m + 0x10) = 7000 + i;
    float* mat = (float*)(m + 0x80); mat[0] = mat[5] = mat[10] = mat[15] = 1.0f;
    mat[12] = gate[2 * i] = 100.0f + (i % 40) * 11.5f; mat[14] = gate[2 * i + 1] = 200.0f + (i / 40) * 7.25f;
    DWORD b = (7000 + i) % 0x409; *(DWORD*)(m + 8) = *(DWORD*)(som + 4 + 4 * b); *(DWORD*)(som + 4 + 4 * b) = A(m + 8);
  }
  const Win w = { 0, 512, 0, 512 };
  auto plan = [&](int nDirs) { ResetRun(); g_r.nDirs = nDirs; g_r.oneWay = nDirs == 1; g_r.win[0] = w; g_r.d[0][0] = 64; g_r.d[0][1] = -32; g_r.win[1] = Moved(w, 64, -32); g_r.d[1][0] = -64; g_r.d[1][1] = 32; };
  auto reset = [&]() { for (int i = 0; i < NM; i++) { float* mat = (float*)(models + i * 0x220 + 0x80); mat[12] = gate[2 * i]; mat[14] = gate[2 * i + 1]; } };
  const int vok0 = g_viewOk, dp0 = g_drawP; DWORD (*vf0)() = g_viewF, (*df0)() = g_drawF; g_viewOk = 1; g_drawP = 1; g_viewF = g_drawF = []() -> DWORD { return 0; };   // no camera: chunks only
  for (int nDirs = 1; nDirs <= 2; nDirs++) {
    // serial: pass V through Slice in one go on the lists as the gate reads them
    plan(nDirs); int att = 0; Item* v = (Item*)calloc(NM + 1, sizeof(Item)); const int nV = EnumModels(A(som), v, NM, &att);
    g_r.items[PS_V] = v; g_r.n[PS_V] = nV; g_passMask = 1 << PS_V; Slice(0); g_passMask = (1 << PS_N) - 1; free(v);
    for (int i = 0; i < NM; i++) { const float* mat = (const float*)(models + i * 0x220 + 0x80); ser[2 * i] = mat[12]; ser[2 * i + 1] = mat[14]; }
    reset();
    // split: handed to the fake main thread, small budget so it takes several chunks
    plan(nDirs); g_splitBudgetMs = 1; g_sc = SplitCost(); g_rRetried = 0; const LONG fs0 = g_rFromSim, dm0 = g_rDamaged;
    // §8.8.36: UH-5 fog runs in the R-set (one fake record of the fog map SOM+0x1188)
    BYTE* fog = Z(0x80); DWORD fogBk = A(fog); const int uhs = g_uhScene, spl = g_split; UhFree(); g_uhScene = 1; g_split = 1;   // g_split: pass V leaves UH to the R-set
    RD(A(som) + 0x1188 + 4) = A(&fogBk); RD(A(som) + 0x1188 + 8) = 1; RD(A(fog)) = 0x51; RF(A(fog) + 0x10) = 100.0f; RF(A(fog) + 0x18) = 200.0f;
    InterlockedExchange(&g_rq, 1);
    g_fakeIsMain = false; SplitTick();
    Chk(g_rFromSim == fs0 + 1 && g_rq == 1, "split: R-set code off the main thread counts and does nothing");
    g_fakeIsMain = true; int ticks = 0, chunks = 0;
    while (g_rq && ticks < 1000) { SplitTick(); ticks++; if (g_rq) chunks = g_sc.rChunks; }
    Chk(!g_rq && ticks > 1 && g_rDamaged == dm0, nDirs == 1 ? "split: chunked R-set completes (slide)" : "split: chunked R-set completes (round trip)");
    bool same = true; for (int i = 0; i < NM; i++) { const float* mat = (const float*)(models + i * 0x220 + 0x80); same &= Bits(mat[12]) == Bits(ser[2 * i]) && Bits(mat[14]) == Bits(ser[2 * i + 1]); }
    Chk(same, nDirs == 1 ? "split: R-set result equals the serial pass V (slide)" : "split: R-set result equals the serial pass V (round trip)");
    Chk(chunks >= 3 && g_rRetried == 0, "split: every R chunk's writes read back at once");
    Chk(nDirs == 1 ? RF(A(fog) + 0x10) == 164.0f && RF(A(fog) + 0x18) == 168.0f && RF(A(fog) + 0x1C) == 164.0f : RF(A(fog) + 0x10) == 100.0f && RF(A(fog) + 0x18) == 200.0f,
        nDirs == 1 ? "split: UH-5 fog shifted in the R-set (slide)" : "split: UH-5 fog back in the R-set (round trip)");
    RD(A(som) + 0x1188 + 4) = 0; RD(A(som) + 0x1188 + 8) = 0; g_uhScene = uhs; g_split = spl; UhFree(); _aligned_free(fog);
    reset();
  }
  g_viewOk = vok0; g_viewF = vf0; g_drawF = df0;   // g_drawP stays 1 (the pre-draw sites hooked) until the end
  { // §8.8.29 step 3 (NoBlackLayer): the commit frame. The S job's end writes effects, fog and every in-view model (view:
    // x >= 300 at gate or gate - step) and nothing else; the frame-begin chunks write the rest; the result equals the serial
    // pass V; 'Rd view' counts 0 late models and no late effects / fog. Without the commit frame the same run counts every
    // in-view model and effects + fog late. A failed S verify after the commit frame rolls the models back on the main thread.
    DWORD (*vf)() = g_viewF; bool (*iv)(DWORD, const float*) = g_inView; const int nb = g_noBlack, hm = g_holdMain, uhs = g_uhScene, spl = g_split;
    g_viewF = FakeViewF; g_inView = FakeInView; g_noBlack = 1; g_holdMain = 0; g_split = 1; g_fakeIsMain = true; g_splitBudgetMs = 1;
    plan(1); { int att = 0; Item* v = (Item*)calloc(NM + 1, sizeof(Item)); const int nV = EnumModels(A(som), v, NM, &att);
      g_r.items[PS_V] = v; g_r.n[PS_V] = nV; g_passMask = 1 << PS_V; Slice(0); g_passMask = (1 << PS_N) - 1; free(v); }
    for (int i = 0; i < NM; i++) { const float* mat = (const float*)(models + i * 0x220 + 0x80); ser[2 * i] = mat[12]; ser[2 * i + 1] = mat[14]; }
    reset();
    auto inV = [&](int i) { const float x = gate[2 * i]; return x >= 300.0f || x - 64.0f >= 300.0f; };
    auto movedAt = [&](int i) { const float* mat = (const float*)(models + i * 0x220 + 0x80); return Bits(mat[12]) == Bits(ser[2 * i]) && Bits(mat[14]) == Bits(ser[2 * i + 1]); };
    auto gateAt = [&](int i) { const float* mat = (const float*)(models + i * 0x220 + 0x80); return Bits(mat[12]) == Bits(gate[2 * i]) && Bits(mat[14]) == Bits(gate[2 * i + 1]); };
    for (int pass = 0; pass < 3; pass++) {   // 0 commit frame, 1 no commit frame (the detector's contrast), 2 commit frame then rollback
      BYTE* fog = Z(0x80); DWORD fogBk = A(fog); UhFree(); g_uhScene = 1;
      RD(A(som) + 0x1188 + 4) = A(&fogBk); RD(A(som) + 0x1188 + 8) = 1; RD(A(fog)) = 0x51; RF(A(fog) + 0x10) = 100.0f; RF(A(fog) + 0x18) = 200.0f;
      plan(1); g_sc = SplitCost(); g_rRetried = 0; g_rPre = false; free(g_items[3]); g_items[3] = (Item*)calloc(1, sizeof(Item)); g_r.items[PS_V] = g_items[3];
      const LONG dm0 = g_rDamaged;
      g_commitR = pass != 1;
      SplitCommitFrame(); g_commitR = 0;
      if (pass != 1) {
        bool split = g_r.n[PS_V] == NM, inOk = true; int nIn = 0;
        for (int i = 0; i < NM; i++) { const bool want = inV(i); nIn += want; inOk &= want ? movedAt(i) : gateAt(i); }
        Chk(g_rPre && !g_rq && split && inOk && nIn > 0 && g_sc.cModels == nIn && g_sc.rInView == nIn && RF(A(fog) + 0x10) == 164.0f && RF(A(fog) + 0x18) == 168.0f,
            pass ? "commit frame (rollback case): in-view models, effects and fog written in the S job, nothing else"
                 : "commit frame: in-view models, effects and fog written in the S job, nothing else");
      }
      if (pass == 2) {
        const int uhs2 = g_uhScene; g_uhScene = 0;   // RollbackBody reads fog through the game's SOM pointer: models only here
        g_r.rollingBack = 1; const bool mop = MainOnlyPending(); const int rb = RollbackBody(); g_uhScene = uhs2;
        bool back = rb == 1; for (int i = 0; i < NM; i++) back &= gateAt(i);
        Chk(mop && back, "commit frame: a failed S verify rolls the in-view models back (main thread only)");
      } else {
        InterlockedExchange(&g_rq, 1); int ticks = 0;
        while (g_rq && ticks < 2000) { SplitTick(); ticks++; }
        bool same = true; for (int i = 0; i < NM; i++) same &= movedAt(i);
        Chk(!g_rq && g_rDamaged == dm0 && same, pass ? "no commit frame: R-set result equals the serial pass V" : "commit frame: R-set result equals the serial pass V");
        Chk(pass ? g_sc.viewLate > 0 && g_sc.uhLate == 1 && g_sc.cModels == 0 : g_sc.viewLate == 0 && g_sc.uhLate == 0 && g_sc.f0 == g_sc.camFrame,
            pass ? "Rd view: without the commit frame in-view models and effects + fog are counted late"
                 : "Rd view: 0 in-view models and no effects / fog late with the commit frame");
      }
      RD(A(som) + 0x1188 + 4) = 0; RD(A(som) + 0x1188 + 8) = 0; UhFree(); _aligned_free(fog);
      free(g_items[3]); g_items[3] = NULL; ResetRun(); reset();
    }
    // §8.8.29 step 3 + §8.8.38 (double shift): background strip + SplitRender + NoBlackLayer. After the commit frame a
    // model is made before the R-set start (park restore) and one by the strip slice on the same hook, both at their
    // new-frame place in the window. Every gate model moves exactly once (equals the serial pass V), the born ones never;
    // HoldFallback's end compare sees no change (they are listed); a rollback puts the gate models back and the born ones
    // one step back with the S-set they were placed from.
    {
      g_uhScene = 0; plan(1); g_sc = SplitCost(); g_rRetried = 0; g_rPre = false; free(g_items[3]); g_items[3] = (Item*)calloc(1, sizeof(Item)); g_r.items[PS_V] = g_items[3];
      const LONG dm0 = g_rDamaged;
      g_commitR = 1; SplitCommitFrame(); g_commitR = 0;
      BYTE* bm = Z(2 * 0x220); const float bx[2] = { 150.0f, 420.0f }, bz[2] = { 300.0f, 100.0f };
      for (int k = 0; k < 2; k++) { BYTE* m = bm + k * 0x220; *(DWORD*)(m + 0x10) = 9000 + k; float* mat = (float*)(m + 0x80); mat[0] = mat[5] = mat[10] = mat[15] = 1.0f; mat[12] = bx[k]; mat[14] = bz[k]; }
      g_fsSom = A(som); g_fsModel = bm; FakeStripTick();   // park restore between the commit and the R-set start
      g_fsModel = bm + 0x220; void (*st)() = g_stripTick; g_stripTick = FakeStripTick; InterlockedExchange(&g_sbPending, 1);   // strip slice on the hook
      InterlockedExchange(&g_fbTrig, 0); g_rFromSim0 = g_rFromSim; InterlockedExchange(&g_rWait, 1); InterlockedExchange(&g_rq, 1); int ticks = 0;
      while (g_rq && ticks < 2000) { SplitTick(); ticks++; }
      InterlockedExchange(&g_rWait, 0); g_stripTick = st;
      auto bornAt = [&](int k, float ddx, float ddz) { const float* mat = (const float*)(bm + k * 0x220 + 0x80); return Bits(mat[12]) == Bits(bx[k] + ddx) && Bits(mat[14]) == Bits(bz[k] + ddz); };
      bool once = true; for (int i = 0; i < NM; i++) once &= movedAt(i);
      Chk(!g_rq && g_rDamaged == dm0 && g_sbPending == 0 && once && bornAt(0, 0, 0) && bornAt(1, 0, 0) && g_sc.born == 2 && g_r.n[PS_V] == NM + 2 && g_fbTrig == 0,
          "double shift: background strip + SplitRender + NoBlackLayer, every gate model moved once, models born after the commit frame never");
      g_r.rollingBack = 1; const int rb = RollbackBody();
      bool back = rb == 1; for (int i = 0; i < NM; i++) back &= gateAt(i);
      Chk(back && bornAt(0, -64.0f, 32.0f) && bornAt(1, -64.0f, 32.0f), "double shift: a rollback puts gate models back and born models one step back");
      for (int k = 1; k >= 0; k--) { const DWORD b = (DWORD)(9000 + k) % 0x409; RD(A(som) + 4 + 4 * b) = RD(A(bm + k * 0x220) + 8); }   // unlink (pushed at the heads)
      _aligned_free(bm); free(g_items[3]); g_items[3] = NULL; ResetRun(); reset();
    }
    // §8.8.29 case 2 (no stale model at draw, exact): the view is an x slab (radius counted) that jumps to another part of
    // the window every frame (a turn of any size in one frame, 90 or 180 degrees included). Per frame: frame-begin hook
    // (detector line for the frame before, chunk), the pre-draw hook with the frustum the cull will use, the cull (detector)
    // with this frame's slab. Ground truth per drawn frame: gate models still at their gate value whose place is in that
    // frame's slab. Pass 0: 0 in every frame (commit frame, S verify window, every chunk), detector = truth = 0, result
    // equals the serial pass V. Pass 1 (catch-up off) and pass 2 (mutation: the pre-draw hook sees the last drawn frame's
    // slab, the PR #43 design): the turn shows stale models and the detector counts exactly them.
    // §8.8.29 case 2b: every frame also runs the pass culls with their own slabs, in EA's order (mirror pre-pass in
    // BeginFrame, the job choice, then inline shadow, main, reflection, shadow2). Truth per pass cull: gate models still at
    // their gate value in that cull's slab when it runs. Pass 0: 0 in every pass cull, every frame inline. Pass 3
    // (mutation: the pass catch-up off): the pass culls see unmoved models and the detector counts exactly them.
    {
      static const float slab[6][2] = { { 300, 400 }, { 110, 170 }, { 440, 510 }, { 200, 260 }, { 350, 420 }, { 120, 500 } };
      g_inView = FakeInSlabR; g_uhScene = 0; g_noBlack = 1; const int dp = g_drawP, pp = g_passP; DWORD (*df)() = g_drawF; g_drawP = 1; g_passP = 1; g_drawF = FakeViewF;
      static const float pslab[6][2] = { { 10, 40 }, { 60, 90 }, { 180, 200 }, { 270, 290 }, { 470, 490 }, { 140, 160 } };   // pass cameras: narrow, elsewhere
      BYTE* fakeR = Z(0x400);
      for (int pass = 0; pass < 5; pass++) {   // 3, 4: with the pass culls (3 = their catch-up off)
        g_viewCatch = pass != 1; g_passCatch = pass != 3; const bool pc = pass >= 3;
        plan(1); g_sc = SplitCost(); g_rRetried = 0; g_rPre = false; free(g_items[3]); g_items[3] = (Item*)calloc(1, sizeof(Item)); g_r.items[PS_V] = g_items[3];
        const LONG dm0 = g_rDamaged; int cur = 0, prev = 0, truth = 0, frames = 0, truthP = 0, truthK[PK_N] = {}, inl = 0;
        auto view = [&](int k) { g_fkLo = slab[k][0]; g_fkHi = slab[k][1]; };
        auto inSlab = [&](const float* sl) { int t = 0; for (int i = 0; i < NM; i++) { const float x = gate[2 * i]; t += x < 512.0f && gateAt(i) && x + kViewR >= sl[0] && x - kViewR <= sl[1]; } return t; };
        auto passCull = [&](int k) { g_fkP[k][0] = pslab[(cur + k) % 6][0]; g_fkP[k][1] = pslab[(cur + k) % 6][1]; SplitCullSeen(0x2000 + k, k); const int t = inSlab(g_fkP[k]); truthP += t; truthK[k] += t; };
        auto draw = [&]() {   // pre-draw hook, the mirror pre-pass, the job choice, then the inline culls with this frame's slabs
          view(pass == 2 ? prev : cur); SplitDrawTick();
          view(cur); if (pc) passCull(PK_RTT);
          if (pc) { fakeR[0x28F] = 1; fakeR[0x28E] = 1; SplitJobsTick(A(fakeR)); inl += fakeR[0x28F] == 0; }
          if (pc) passCull(PK_SHADOW);
          SplitCullSeen(0x1234, PK_MAIN); frames++; truth += inSlab(slab[cur]);
          if (pc) { passCull(PK_REFL); passCull(PK_SHADOW2); }
          prev = cur; cur = (cur + 1) % 6;
        };
        view(cur); g_commitR = 1; SplitCommitFrame(); g_commitR = 0; draw();   // the commit frame (S job at step 4)
        SplitTick(); draw();                                                     // S verify window (R-set not handed over yet)
        InterlockedExchange(&g_rq, 1); int ticks = 0;
        while (g_rq && ticks < 2000) { SplitTick(); ticks++; if (g_rq) draw(); }
        bool same = true; for (int i = 0; i < NM; i++) same &= movedAt(i);
        Log("self-check view turn pass %d: drawn stale %d, detector %d, frames %d / %d, ahead %d, same %d, ticks %d; pass culls: stale %d (mirror %d, shadow %d, reflection %d, shadow2 %d), detector %d (%d %d %d %d), culls %d, pass ahead %d, inline %d / %d",
            pass, truth, g_sc.viewStale, frames, g_sc.viewFrames, g_sc.viewAhead, (int)same, ticks, truthP, truthK[1], truthK[2], truthK[3], truthK[4],
            g_sc.passStale, g_sc.passKind[1], g_sc.passKind[2], g_sc.passKind[3], g_sc.passKind[4], g_sc.passCulls, g_sc.passAhead, g_sc.passInline, inl);
        const bool kindsEq = truthK[1] == g_sc.passKind[1] && truthK[2] == g_sc.passKind[2] && truthK[3] == g_sc.passKind[3] && truthK[4] == g_sc.passKind[4];
        if (pass == 0)
          Chk(!g_rq && g_rDamaged == dm0 && same && truth == 0 && g_sc.viewStale == 0 && g_sc.viewFrames == frames && g_sc.viewUntested == 0 && frames >= 3 && g_sc.viewAhead > 0,
              "no stale model at draw: the view jumps every frame (90 / 180 degree turns), every drawn frame shows 0 in-view unmoved models, result equals the serial pass V");
        else if (pass == 4) {
          Chk(!g_rq && same && truthP == 0 && g_sc.passStale == 0 && kindsEq && g_sc.passCulls == 4 * frames && frames >= 2 && g_sc.passAhead > 0 && g_sc.passInline == frames && inl == frames && truth == 0 && g_sc.viewStale == 0 && g_rDamaged == dm0,
              "no stale model in mirror, shadow and reflection culls: every pass cull of every frame sees 0 unmoved models (own frustum, inline), result equals the serial pass V");
        } else if (pass == 3) {
          Chk(!g_rq && same && truth == 0 && g_sc.viewStale == 0 && truthP > 0 && g_sc.passStale == truthP && kindsEq && g_sc.passInline == 0 && inl == 0,
              "no stale model in mirror, shadow and reflection culls: without the pass catch-up those culls see unmoved models and the detector counts them per kind (mutation)");
        } else
          Chk(!g_rq && same && truth > 0 && g_sc.viewStale == truth && g_sc.viewFrames == frames,
              pass == 1 ? "no stale model at draw: without the catch-up the turn shows stale models and the detector counts them (contrast)"
                        : "no stale model at draw: a catch-up on the last drawn frame's view (PR #43) shows stale models on a fast turn and the detector counts them (mutation)");
        free(g_items[3]); g_items[3] = NULL; ResetRun(); reset();
      }
      { // the cull-site and job-choice stubs on fake code (HookPut enters by jmp): the camera arg reaches the 0x68D9E0 stand-in
        // with ecx = the frustum, the detector gets (frustum, kind), the stack is balanced; the job choice stub calls the
        // stand-in of 0x6EBA90, then hands esi (the renderer) to SplitJobsTick, which clears +0x28F only while unfinished
        BYTE* code = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        BYTE* fr2 = Z(0x400); bool ok = code && fr2;
        if (ok) {
          BYTE* p = code; const DWORD frA = 0x2002, arg = 0x5A5A1234;
          *p++ = 0x89; *p++ = 0x25; *(DWORD*)p = A(&g_ffEspIn); p += 4;
          *p++ = 0x68; *(DWORD*)p = arg; p += 4;
          *p++ = 0xB9; *(DWORD*)p = frA; p += 4;
          const DWORD site1 = A(p); *p = 0xE8; HookRel(p, A(&FakeFr)); p += 5;
          *p++ = 0x89; *p++ = 0x25; *(DWORD*)p = A(&g_ffEspOut); p += 4; *p++ = 0xC3;
          p = code + 64;
          *p++ = 0x56; *p++ = 0xBE; *(DWORD*)p = A(fr2); p += 4; *p++ = 0x8B; *p++ = 0xCE;
          const DWORD site2 = A(p); *p = 0xE8; HookRel(p, A(&FakeChoose)); p += 5;
          *p++ = 0x89; *p++ = 0x35; *(DWORD*)p = A(&g_ffEsi); p += 4; *p++ = 0x5E; *p++ = 0xC3;
          const bool h1 = HookCullSite(site1, A(&FakeFr), PK_SHADOW) == 1, h2 = HookJobChoice(site2, A(&FakeChoose)) == 1;
          g_rPreLive = false; InterlockedExchange(&g_rq, 0); g_r.items[PS_V] = NULL; g_r.n[PS_V] = 0;
          for (int k = 0; k < PK_N; k++) g_pCalls[k] = 0;
          g_dArm = 1; g_dLastF = 0; g_dLastK = -1; ((void(__cdecl*)())(DWORD_PTR)A(code))(); g_dArm = 0;
          Chk(h1 && g_ffEcx == frA && g_ffArg == arg && g_ffEspIn == g_ffEspOut && g_dLastF == frA && g_dLastK == PK_SHADOW && g_pCalls[PK_SHADOW] == 1,
              "pass cull stub (jmp entry): the camera arg and frustum reach 0x68D9E0, the frustum and kind reach the detector, stack balanced");
          const int vok = g_viewOk; g_viewOk = 1; g_fakeIsMain = true; g_passCatch = true;
          ((void(__cdecl*)())(DWORD_PTR)A(code + 64))(); const bool idle = fr2[0x28F] == 1;
          g_rPreLive = true; ((void(__cdecl*)())(DWORD_PTR)A(code + 64))(); const bool live = fr2[0x28F] == 0 && g_pInline == 1 && g_ffEsi == A(fr2);
          g_rPreLive = false; g_viewOk = vok; g_sc = SplitCost(); g_pInline = 0;
          Chk(h2 && idle && live, "job choice stub: renderer +0x28F cleared after 0x6EBA90 only while the R-set is unfinished (EA's inline culls), registers kept");
        } else Chk(false, "pass cull stub: no executable page for the stub self-check");
        if (code) VirtualFree(code, 0, MEM_RELEASE);
        _aligned_free(fr2);
      }
      { // EA's bound sphere (+0x70) counts at the tested place: a model whose position is out of view but whose sphere reaches in
        BYTE* bm = Z(0x220); RF(A(bm) + 0xB0) = 50.0f; RF(A(bm) + 0xB8) = 200.0f; RF(A(bm) + 0x70) = 330.0f; RF(A(bm) + 0x78) = 200.0f;
        Item it = {}; it.p = A(bm); it.ox = RD(A(bm) + 0xB0); it.oz = RD(A(bm) + 0xB8); g_fkLo = 300.0f; g_fkHi = 400.0f;
        const bool a = DrawnAt(0x1234, it, 0, 0), b = (RF(A(bm) + 0x7C) = 5.0f, DrawnAt(0x1234, it, 0, 0)), c = DrawnAt(0x1234, it, 80.0f, 0);
        Chk(!a && b && !c, "no stale model at draw: EA's bound sphere +0x70 is tested at the place (in view there, out once moved past the view)");
        _aligned_free(bm);
      }
      g_viewCatch = true; g_passCatch = true; g_drawP = dp; g_passP = pp; g_drawF = df; _aligned_free(fakeR);
      // the view functions' bytes differ (no frustum ever): the rest is written in the first chunk, nothing drawn stale
      const int vok = g_viewOk; DWORD (*vf1)() = g_viewF; g_viewOk = 0; g_viewF = []() -> DWORD { return 0; }; g_noBlack = 0;
      plan(1); g_sc = SplitCost(); g_rRetried = 0; g_rPre = false; free(g_items[3]); g_items[3] = (Item*)calloc(1, sizeof(Item)); g_r.items[PS_V] = g_items[3];
      g_commitR = 2; SplitCommitFrame(); g_commitR = 0;
      InterlockedExchange(&g_rq, 1); int ticks = 0; while (g_rq && ticks < 2000) { SplitTick(); ticks++; }
      bool same = true; for (int i = 0; i < NM; i++) same &= movedAt(i);
      Chk(!g_rq && same && ticks == 1 && g_sc.rChunks == 1 && g_sc.viewAhead > 0, "no stale model at draw: no view functions = the rest written in the first chunk");
      g_viewOk = vok; g_viewF = vf1; free(g_items[3]); g_items[3] = NULL; ResetRun(); reset();
    }
    // I-022-145 (case 3): late start (NoBlackLayer=0): the S job's end takes the gate list; a model and a fog record made
    // after it (script tail, at their new-frame place) are never shifted; gate models and the gate fog record move once.
    // Contrast: without the gate list (the old late start) both move a second time.
    for (int pass = 0; pass < 2; pass++) {
      g_noBlack = 0; g_viewF = FakeViewF; g_inView = FakeInView; g_viewCatch = true;
      BYTE* fog = Z(0x80); BYTE* fog2 = Z(0x80); BYTE* bm = Z(0x220); DWORD fogBk = A(fog); UhFree(); g_uhScene = 1;
      RD(A(som) + 0x1188 + 4) = A(&fogBk); RD(A(som) + 0x1188 + 8) = 1; RD(A(fog)) = 0x51; RF(A(fog) + 0x10) = 100.0f; RF(A(fog) + 0x18) = 200.0f;
      plan(1); g_sc = SplitCost(); g_rRetried = 0; g_rPre = false; free(g_items[3]); g_items[3] = (Item*)calloc(1, sizeof(Item)); g_r.items[PS_V] = g_items[3];
      const LONG dm0 = g_rDamaged;
      g_commitR = pass == 0 ? 2 : 0; SplitCommitFrame(); g_commitR = 0;
      { *(DWORD*)(bm + 0x10) = 9100; float* mat = (float*)(bm + 0x80); mat[0] = mat[5] = mat[10] = mat[15] = 1.0f; mat[12] = 150.0f; mat[14] = 300.0f; }
      g_fsSom = A(som); g_fsModel = bm; FakeStripTick();   // script tail: a model at its new-frame place
      RD(A(fog2)) = 0x52; RF(A(fog2) + 0x10) = 260.0f; RF(A(fog2) + 0x18) = 300.0f; RD(A(fog) + 0x40) = A(fog2);   // and a fog record
      InterlockedExchange(&g_rq, 1); int ticks = 0; while (g_rq && ticks < 2000) { SplitTick(); ticks++; }
      bool once = true; for (int i = 0; i < NM; i++) once &= movedAt(i);
      const float* bmat = (const float*)(bm + 0x80);
      const bool bornStill = bmat[12] == 150.0f && bmat[14] == 300.0f, fogBornStill = RF(A(fog2) + 0x10) == 260.0f && RF(A(fog2) + 0x18) == 300.0f;
      const bool gateFog = RF(A(fog) + 0x10) == 164.0f && RF(A(fog) + 0x18) == 168.0f;
      if (pass == 0)
        Chk(!g_rq && g_rDamaged == dm0 && once && bornStill && fogBornStill && gateFog && g_sc.born == 1 && g_sc.bornFog == 1 && g_sc.gateList == 1,
            "late path: models and fog records made after the S commit never shifted, gate ones once (gate list at the S job's end)");
      else
        Chk(!g_rq && once && gateFog && !bornStill && !fogBornStill && g_sc.gateList == 0,
            "late path without the gate list: the born model and fog record move a second time (contrast)");
      { const DWORD b = 9100u % 0x409; RD(A(som) + 4 + 4 * b) = RD(A(bm) + 8); }   // unlink (pushed at the head)
      RD(A(som) + 0x1188 + 4) = 0; RD(A(som) + 0x1188 + 8) = 0; UhFree(); UhGateFree();
      _aligned_free(fog); _aligned_free(fog2); _aligned_free(bm); free(g_items[3]); g_items[3] = NULL; ResetRun(); reset();
    }
    g_viewF = vf; g_inView = iv; g_noBlack = nb; g_holdMain = hm; g_uhScene = uhs; g_split = spl; g_rPre = false; g_rPreLive = false; g_viewCatch = true; g_sc = SplitCost();
  }
  g_now = nw; g_modelWrite = mw; g_isMain = im; g_frame = fr; g_rSomPP = sp; g_rCamPP = cp; g_splitBudgetMs = bud; g_drawP = dp0;
  g_rFromSim = rfs; g_rFromSim0 = rfs0;
  free(gate); free(ser); _aligned_free(som); _aligned_free(models); ResetRun();
}

// split, R-set first chunk (main thread), direction d: UH-6 effects and UH-5 fog (pass V's work without SplitRender)
static int SplitUhR(RunState& r, int d) {
  const float dx = r.d[d][0], dz = r.d[d][1];
  if (UhFxApply(r.win[d], dx, dz, d, r.oneWay) < 0) { r.abortWhy = "uh6-effects-shape"; Log("ERROR split R dir %d: effect lists of unexpected shape", d); return -1; }
  if (g_uhScene) {
    const int f = UhFogShift(RD(g_rSomPP), dx, dz);
    if (f < 0) { r.abortWhy = f == -2 ? "uh5-fog-binade" : "uh5-fog-shape"; Log("ERROR split R dir %d: fog map %s", d, r.abortWhy); return -1; }
    g_uhFog += f; if (d == 0) Log("UH-5 dir %d: fog records shifted %d (R-set)", d, f);
  }
  return 0;
}
// The frame-begin hook: MainLoop 0xECA960's first call of every loop iteration, 0xECA9B4 `E8 77 C2 FF FF` (call
// LoadState_Update 0xEC6C30; the back-edge lands on 0xECA9B1), main thread, no EA lock held there [verified: capstone,
// Steam 1.67, docs/022 §8.8.26; the lock claim is inferred]. Not a ts3native or S3SS site (they own 0xECA9E2 / 0xECAA65
// and 0xEC9FBA). The stub keeps every register and flag: pushfd; pushad; call SplitTick; popad; popfd; call 0xEC6C30;
// jmp 0xECA9B9. Installed only with SplitRender=1 and the exact call (E8 to 0xEC6C30).
static const DWORD kFrameSite = 0x00ECA9B4, kFrameCallee = 0x00EC6C30;
static void HookRel(BYTE* p, DWORD to) { *(LONG*)(p + 1) = (LONG)(to - ((DWORD)(DWORD_PTR)p + 5)); }
// is `site` an `E8 rel32` call of `callee`?
static bool CallAt(DWORD site, DWORD callee) {
  const BYTE* at = (const BYTE*)(DWORD_PTR)site;
  return Readable(site, 5) && at[0] == 0xE8 && site + 5 + *(const LONG*)(at + 1) == callee;
}
// the call at `site` goes to `stub` (a jmp: the stub calls the callee itself and returns to site + 5)
static int HookPut(DWORD site, BYTE* stub, size_t n) {
  FlushInstructionCache(GetCurrentProcess(), stub, n);
  BYTE put[5]; put[0] = 0xE9; *(LONG*)(put + 1) = (LONG)((DWORD)(DWORD_PTR)stub - (site + 5));
  BYTE* at = (BYTE*)(DWORD_PTR)site; DWORD old;
  if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
  memcpy(at, put, 5); VirtualProtect(at, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), at, 5);
  return 1;
}
// pushfd; pushad; call fn; popad; popfd; call callee; jmp site + 5 (every register and flag kept)
static int HookBefore(DWORD site, DWORD callee, void (*fn)()) {
  if (!CallAt(site, callee)) return 0;
  BYTE* stub = (BYTE*)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!stub) return 0;
  BYTE* p = stub;
  *p++ = 0x9C; *p++ = 0x60;
  *p = 0xE8; HookRel(p, (DWORD)(DWORD_PTR)fn); p += 5;
  *p++ = 0x61; *p++ = 0x9D;
  *p = 0xE8; HookRel(p, callee); p += 5;
  *p = 0xE9; HookRel(p, site + 5); p += 5;
  return HookPut(site, stub, 32);
}
static int SplitHookInstall() { return HookBefore(kFrameSite, kFrameCallee, SplitTick); }
// §8.8.29 case 2 pre-draw sites: every call of Renderer_BeginFrame 0x6EBB70 (MainLoop 0xECAAE9, Frame_RenderCallback
// 0xECA047 (video capture), the window-message frame 0xECA2D4, the scene window 0x7EBBBD; all main thread [verified
// callers: capstone call scan, Steam 1.67; threads per docs/041]). The cull sites (kPassSite: the main cull 0x6F1B1B in
// Renderer_CullMainView 0x6F1B00 and the four pass culls above) are each `call 0x68D9E0` (ecx = the cull's frustum, one
// arg, ret 4). HookPut enters a stub by jmp, so [esp] is that arg: push ecx; push [esp+4]; call 0x68D9E0; pop ecx;
// add esp, 4 (the arg the site's call pops); pushfd; pushad; push kind; push ecx; call SplitCullSeen; add esp, 8; popad;
// popfd; jmp site + 5. (The PR #52 stub was written for a call entry: push [esp+8] and ret 4 under a jmp entry passed the
// wrong camera and returned into the arg; the stub self-check below runs the stubs on fake code.)
static const DWORD kBeginFrame = 0x006EBB70, kDrawSites[4] = { 0x00ECAAE9, 0x00ECA047, 0x00ECA2D4, 0x007EBBBD };
static BYTE* StubAlloc() { return (BYTE*)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); }
static int HookCullSite(DWORD site, DWORD frFn, int kind) {
  if (!CallAt(site, frFn)) return 0;
  BYTE* stub = StubAlloc(); if (!stub) return 0;
  BYTE* p = stub;
  *p++ = 0x51; *p++ = 0xFF; *p++ = 0x74; *p++ = 0x24; *p++ = 0x04;
  *p = 0xE8; HookRel(p, frFn); p += 5;
  *p++ = 0x59; *p++ = 0x83; *p++ = 0xC4; *p++ = 0x04; *p++ = 0x9C; *p++ = 0x60; *p++ = 0x6A; *p++ = (BYTE)kind; *p++ = 0x51;
  *p = 0xE8; HookRel(p, (DWORD)(DWORD_PTR)&SplitCullSeen); p += 5;
  *p++ = 0x83; *p++ = 0xC4; *p++ = 0x08; *p++ = 0x61; *p++ = 0x9D;
  *p = 0xE9; HookRel(p, site + 5); p += 5;
  return HookPut(site, stub, 64);
}
// the job choice site: call 0x6EBA90 (ecx = esi = Renderer); pushfd; pushad; push esi; call SplitJobsTick; add esp, 4;
// popad; popfd; jmp site + 5
static int HookJobChoice(DWORD site, DWORD fn) {
  if (!CallAt(site, fn)) return 0;
  BYTE* stub = StubAlloc(); if (!stub) return 0;
  BYTE* p = stub;
  *p = 0xE8; HookRel(p, fn); p += 5;
  *p++ = 0x9C; *p++ = 0x60; *p++ = 0x56;
  *p = 0xE8; HookRel(p, (DWORD)(DWORD_PTR)&SplitJobsTick); p += 5;
  *p++ = 0x83; *p++ = 0xC4; *p++ = 0x04; *p++ = 0x61; *p++ = 0x9D;
  *p = 0xE9; HookRel(p, site + 5); p += 5;
  return HookPut(site, stub, 64);
}
// returns the pre-draw sites hooked; *cull = main cull detector, *passes = pass cull sites hooked (of 4), *choice = job choice
static int SplitDrawHookInstall(int* cull, int* passes, int* choice) {
  int n = 0;
  const bool fr = Readable(kCullFrFn, 12) && !memcmp((const void*)(DWORD_PTR)kCullFrFn, kCullFrBytes, 12)
                && Readable(kViewSphereFn, 9) && !memcmp((const void*)(DWORD_PTR)kViewSphereFn, kViewSphereBytes, 9);
  for (int i = 0; i < 4; i++) n += HookBefore(kDrawSites[i], kBeginFrame, SplitDrawTick);
  *cull = HookCullSite(kPassSite[PK_MAIN], kCullFrFn, PK_MAIN);
  *passes = 0; for (int k = PK_RTT; k < PK_N; k++) *passes += HookCullSite(kPassSite[k], kCullFrFn, k);
  *choice = HookJobChoice(kChooseSite, kChooseFn);
  g_drawP = n == 4 && fr;
  g_passP = g_drawP && *passes == PK_N - 1 && *choice;
  return n;
}
