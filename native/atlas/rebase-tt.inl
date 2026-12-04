// Live rebase R-8, the terrain tables (docs/022 §8.8.14), included by rebase.cpp after rebase-p3.inl. [Rebase]
// TerrainSlide=0 (default off; needs Enable=1, CellKeys=1 and GridKeys=1). Active only for a step of whole terrain
// cells (256 m on both axes); any other step runs as R-7 (cell x / z only) and a one-way slide stays refused.
//
// Holders [verified, capstone on the Steam 1.67 copy, 2026-11-27, unless marked]; WM = [0x11ECBC4], owner = WM+0x58
// (vtable 0x107A664, the R-7 cell owner), TD = owner+0x64 = WM+0x54, rn = WM+0x5C (road network):
//   cells      +0xC / +0x10 centre, +0x40..+0x4C rect (ints, pass T slots beside R-7's +4 / +8)
//   cell +0x6C Terrain/SceneModel (vtable 0xFF97F8, slot +0x20 = 0x6F51C0, the writer pass V uses): translation
//              (cx, 0, cz) +0xB0 / +0xB8 rewritten through that writer; not in the scene object manager's list
//   cell +0x70 physics shape clone, added by PhysicsWorld_AddShape 0x686ED0 -> 0x6823E0 (realm vector): pass P moves it
//   owner +0xB0 slot grid of cell pointers, cols +0xC0, rows +0xC4, cell 0x100 (+0xC8), no origin: rotated by whole cells
//   owner +0x148..+0x154 pending dirty rect (ints): shifted when not empty
//   TD +0xAC  0x70-byte cell descriptors, paired with the slot grid by index (0xC80300) and pointed at by the TD+0xBC
//              grid (cols +0xCC, rows +0xD0, 1:1 in EA worlds): contents rotated in place (slot i stays desc + 0x70 i,
//              so the grid needs nothing), then +0 / +4 x, z (ints), +0x10 / +0x14 centre (floats), +0x20 / +0x28 the
//              frame the kd-trees +0x30 / +0x34 are local to (0xC6CA0C subtracts it), and the +0x38 shape's copy +0x10
//              / +0x18 (that shape is not in the physics world, 0xC2A840)
//   TD +0x08   height map: must be absent (load mode TD+0x1C = 1); EA's live-play leak is unloaded first (G-693,
//              TtHeightsBeforeSlide); a map still live past that (edit modes, keep-loaded) refuses (logged ceiling)
//   TD +0x64   type map (when TD+0xA8): dword per 4 m block at +0x94, uniform byte per block at +0x74, stride +0x6C;
//              the 16-byte pool needs nothing
//   TD +0x0C   blend map (vtable 0x1076334): dword per 16 m tile (tw +0x10, th +0x14) in every layer of the three
//              vectors +0x1C, +0x2C, +0x3C (paint, world builder, brush); refused while the paint pager holds the map
//   rn +0x1C   16-byte terrain road records per descriptor index (0xB775F0); EA rebuilds them (pass T marks them dirty)
//   rn +0xC0   u64 keys whose low half is a descriptor index (0xB7D7B0 -> 0xC29EB0(lo)) [inferred]: remapped only with
//              InferredSlots=1, else a one-way slide counts them unmapped
//   G = routing world + 0x8C (pass Rt, under the routing lock): u16 cells +0x1C (W +0x04 with the padding column, H
//              +0x08), the layer grids G+0x7A0 (+0x10 / +0x20: vectors of byte grids W x H), shorelineMap values
//              node +0x18 / +0x1C (cell index or -1), the reverse map G+0x48 (+0x14 chunk key, +0x18 / +0x1C cells),
//              the lot shorelines G+0x64 (vector of cells at node +0x18), the body seeds G+0x39C + 8 id, the footprint
//              polygons G+0x7D0 (16-byte points at node +0x20, x +0, z +8 [inferred]: only with InferredSlots=1)
//   site H     0xC82E6B in 0xC825F0: the 0xB2D882 key from the stack copies of the centre; with the centre moved the
//              stub subtracts the terrain shift (R-7 site table entry 7, installed with the others when TerrainSlide=1)
//
// Exactness: every move is a rotation by whole elements or an integer / exact float add, undone by its inverse, so a
// round trip is the identity (hashed, `terrain bytes:` line). A one-way slide moves the kept part exactly as a world
// built at the shifted origin; the cells that leave the window wrap into the entered strip with the meshes, kd-trees and
// resource keys of the place they left. EA has no empty cell and no strip loader, so the entered strip has no source:
// HARD STOP, one-way slides stay refused while TerrainSlide is the only mapping (`terrain entered strip` in the
// unmapped list). Household Sims: terrain is world data; nothing near a household Sim differs after a round trip.

static int g_terrainSlide;     // [Rebase] TerrainSlide


struct TtState {
  DWORD owner, td, rn, G, blend; int cols, rows;
  DWORD vec, desc, recs; int nRecs; DWORD keys; int nKeys;
  DWORD tIdx, tUni; int tStride, tRows;            // type map (0 = none)
  DWORD lay[64]; int nLay, tw, th;                 // blend layer tables
  DWORD model[1024]; DWORD mox[1024], moz[1024]; int nModel; WORD mcell[1024];   // mcell: the cell slot of each model at the gate (MW-2)
  int gw, gh; DWORD gLay[32]; int nGLay;           // G
  int tabDone[2], gridDone[2], s0[2];   // s0: g_ttShift at the gate
  DWORD hash0;
};
static TtState g_tt;
static LONG g_ttRuns, g_ttRefused, g_ttApplied, g_ttUndone, g_ttDiffer;

static void* TtBuf(size_t n) { static BYTE* b; static size_t cap; if (n > cap) { free(b); b = (BYTE*)malloc(n); cap = b ? n : 0; } return b; }
// rotate a w x h grid of esz-byte elements by (sx, sz) elements; 0 = no memory
static int TtRot(DWORD base, int esz, int w, int h, int sx, int sz) {
  if (!base || w <= 0 || h <= 0 || (!sx && !sz)) return 1;
  const size_t n = (size_t)w * h * esz; BYTE* tmp = (BYTE*)TtBuf(n); if (!tmp) return 0;
  BYTE* t = (BYTE*)(DWORD_PTR)base; memcpy(tmp, t, n);
  const int ax = ((sx % w) + w) % w, az = ((sz % h) + h) % h;
  for (int z = 0; z < h; z++) for (int x = 0; x < w; x++)
    memcpy(t + ((size_t)((z + az) % h) * w + (x + ax) % w) * esz, tmp + ((size_t)z * w + x) * esz, esz);
  return 1;
}
static DWORD TtFnv(DWORD h, DWORD p, size_t n) { const BYTE* b = (const BYTE*)(DWORD_PTR)p; for (size_t i = 0; b && i < n; i++) h = (h ^ b[i]) * 16777619u; return h; }
static int TtVecN(DWORD at, int esz) { DWORD b = RD(at), e = RD(at + 4); return b && e >= b && !((e - b) % esz) ? (int)((e - b) / esz) : (b || e ? -1 : 0); }

// in-order walk of an EASTL rbtree (root = anchor + 8, right +0, left +4); fn(node) per node. -1 shape
template <class F> static int TtWalk(DWORD anchor, F fn) {
  DWORD stack[128]; int sp = 0, n = 0; DWORD q = RD(anchor + 8);
  while (q || sp) {
    while (q) { if (sp >= 128) return -1; stack[sp++] = q; q = RD(q + 4); }
    q = stack[--sp]; fn(q);
    if (++n > 10000000) return -1;
    q = RD(q);
  }
  return n;
}
static void TtAddIdx(DWORD a, int d) { if (RD(a) != 0xFFFFFFFF) RD(a) += (DWORD)d; }

// ---- G (pass Rt, routing lock held) ----
// MW-2: a rotation that stays inside the armed rectangle (the rectangle in the table's own elements, MkTab); without a
// mask, or with the whole grid armed, it is TtRot. 0 = no memory, or a table that does not fit the armed grid.
static int TtRotIn(DWORD base, int esz, int w, int h, int sx, int sz) {
  mwm::Rect e;
  if (!base || w <= 0 || h <= 0 || (!sx && !sz)) return 1;
  if (!MkTab(w, h, &e)) return TtRot(base, esz, w, h, sx, sz);
  if (e.i1 <= e.i0 || e.j1 <= e.j0) return 0;
  void* tmp = TtBuf((size_t)(e.i1 - e.i0) * (e.j1 - e.j0) * esz); if (!tmp) return 0;
  mwm::RotSub((void*)(DWORD_PTR)base, tmp, esz, w, e, sx, sz);
  return 1;
}
// MW-2: is a point in metres the slot's? e4: the slot in cells of 4 m from the grid's origin, which is 0 for every
// slide of a slot alone (Session's gate, mwm::SlotWin); the run's window is the slot's own, not the grid's. As MkKeyIn:
// undoing a step, the point counts where the step puts it.
static bool MkPtIn(const mwm::Rect& e4, float px, float pz, float dx, float dz) {
  if (g_mkForce) return true;
  if (g_mkBack) { px += dx; pz += dz; }
  const float x = px / 4.0f, z = pz / 4.0f;
  return x >= (float)e4.i0 && x < (float)e4.i1 && z >= (float)e4.j0 && z < (float)e4.j1;
}
static int TtGrid(DWORD G, int rw, float dx, float dz) {
  if (!g_tt.owner) return 0;   // empty state: no gate passed, so no G layers were listed
  const int W = g_tt.gw, H = g_tt.gh, cx = (int)dx / 4, cz = (int)dz / 4, dC = cz * W + cx;
  const int dChunk = ((int)dz / 32) * rw + (int)dx / 32;
  const DWORD addKey = (DWORD)dChunk << 16;
  // MW-2: with a mask only the slot's entries move: e in cells of 4 m, ec in routing chunks (8 cells a side)
  mwm::Rect e, ec; const bool mk = MkTab(W, H, &e); if (mk) MkTab(rw, H / 8, &ec);
  auto add = [&](DWORD a) { if (!mk || (RD(a) != 0xFFFFFFFF && MkKeyIn(e, (int)RD(a), W, dC))) TtAddIdx(a, dC); };
  if (!TtRotIn(RD(G + 0x1C), 2, W, H, cx, cz)) return 0;
  for (int i = 0; i < g_tt.nGLay; i++) if (!TtRotIn(g_tt.gLay[i], 1, W, H, cx, cz)) return 0;
  if (TtWalk(G + 0x30, [&](DWORD q) { add(q + 0x18); add(q + 0x1C); }) < 0) return 0;
  if (TtWalk(G + 0x4C, [&](DWORD q) { if (!mk || MkKeyIn(ec, (int)(RD(q + 0x14) >> 16), rw, dChunk)) RD(q + 0x14) += addKey; add(q + 0x18); add(q + 0x1C); }) < 0) return 0;
  if (TtWalk(G + 0x68, [&](DWORD q) { for (DWORD p = RD(q + 0x18), z = RD(q + 0x1C); p && p < z; p += 4) add(p); }) < 0) return 0;
  for (int i = 0; i < 128; i++) if (RD(G + 0x39C + 8 * i + 4)) add(G + 0x39C + 8 * i);
  if (g_inferred && TtWalk(G + 0x7D4, [&](DWORD q) { for (DWORD p = RD(q + 0x20), z = RD(q + 0x24); p && p < z; p += 16)
        if (!mk || MkPtIn(e, RF(p), RF(p + 8), dx, dz)) { RF(p) = Sh(RF(p), dx); RF(p + 8) = Sh(RF(p + 8), dz); } }) < 0) return 0;
  return 1;
}
static DWORD TtGridHash(DWORD G) {
  DWORD h = 2166136261u; const int W = g_tt.gw, H = g_tt.gh;
  h = TtFnv(h, RD(G + 0x1C), (size_t)W * H * 2);
  for (int i = 0; i < g_tt.nGLay; i++) h = TtFnv(h, g_tt.gLay[i], (size_t)W * H);
  TtWalk(G + 0x30, [&](DWORD q) { h = TtFnv(h, q + 0x10, 16); });
  TtWalk(G + 0x4C, [&](DWORD q) { h = TtFnv(h, q + 0x10, 16); });
  TtWalk(G + 0x68, [&](DWORD q) { DWORD b = RD(q + 0x18), e = RD(q + 0x1C); if (b && e > b) h = TtFnv(h, b, e - b); });
  h = TtFnv(h, G + 0x39C, 128 * 8);
  if (g_inferred) TtWalk(G + 0x7D4, [&](DWORD q) { DWORD b = RD(q + 0x20), e = RD(q + 0x24); if (b && e > b) h = TtFnv(h, b, e - b); });
  return h;
}

// ---- the tables (end of pass T, one slice) ----
// The shift TtModels holds the cell models at, relative to the gate: the whole grid's terrain shift since then, or with
// a mask for part of the grid the armed slot's extra since then (MW-2). R9ModelSwap takes it off a rebuilt cell's model.
static float TtModelShift(int axis) {
  if (!MkPart()) return (float)(g_ttShift[axis] - g_tt.s0[axis]);
  int ex = 0, ez = 0; mwm::ShiftOf(g_mkH, g_mk.cols, g_mk.r, &ex, &ez);
  return (float)((axis ? ez : ex) - MkGateExtra(axis));
}
// rc (MW-2): only the models of the cells that stood in this rectangle at the gate
static void TtModels(float sx, float sz, const mwm::Rect* rc = NULL) {   // sx, sz: the shift the models must stand at (relative to the gate)
  for (int i = 0; i < g_tt.nModel; i++) {
    if (rc && !mwm::Has(*rc, g_tt.mcell[i] % g_tt.cols, g_tt.mcell[i] / g_tt.cols)) continue;
    DWORD m = g_tt.model[i];
    __declspec(align(16)) float mm[16]; memcpy(mm, (const void*)(DWORD_PTR)(m + 0x80), 64);
    mm[12] = Sh(Flt(g_tt.mox[i]), sx); mm[14] = Sh(Flt(g_tt.moz[i]), sz);
    if (g_modelWrite) g_modelWrite(m, mm);
  }
}
static int TtTables(float dx, float dz) {
  // empty state (no gate passed, e.g. a refused gate): nothing to move; the owner read below would be a null read (TtTables+0xC6)
  if (!g_tt.owner) return 0;
  const int sx = (int)dx / 256, sz = (int)dz / 256, n = g_tt.cols * g_tt.rows;
  // MW-2: with a mask, the cells of the slot's rectangle rc only; part = the slot is not the whole grid
  mwm::Rect rc; const bool mk = MkTab(g_tt.cols, g_tt.rows, &rc), part = mk && !mwm::IsFull(rc, g_tt.cols, g_tt.rows);
  if (!TtRotIn(g_tt.vec, 4, g_tt.cols, g_tt.rows, sx, sz) || !TtRotIn(g_tt.desc, 0x70, g_tt.cols, g_tt.rows, sx, sz)) return 0;
  for (int i = 0; i < n; i++) {
    if (mk && !mwm::Has(rc, i % g_tt.cols, i / g_tt.cols)) continue;
    DWORD d = g_tt.desc + 0x70 * i;
    RD(d) += (DWORD)(int)dx; RD(d + 4) += (DWORD)(int)dz;
    RF(d + 0x10) = Sh(RF(d + 0x10), dx); RF(d + 0x14) = Sh(RF(d + 0x14), dz);
    RF(d + 0x20) = Sh(RF(d + 0x20), dx); RF(d + 0x28) = Sh(RF(d + 0x28), dz);
    DWORD s = RD(d + 0x38); if (s) { RF(s + 0x10) = Sh(RF(s + 0x10), dx); RF(s + 0x18) = Sh(RF(s + 0x18), dz); }
  }
  if (g_tt.nRecs && !TtRotIn(g_tt.recs, 16, g_tt.cols, g_tt.rows, sx, sz)) return 0;
  if (g_inferred) for (int i = 0; i < g_tt.nKeys; i++) {
    DWORD k = g_tt.keys + 8 * i, lo = RD(k);
    if (lo >= (DWORD)n) continue;
    const int x = (int)(lo % g_tt.cols), z = (int)(lo / g_tt.cols);
    if (!mk) RD(k) = (DWORD)(((z + sz) % g_tt.rows + g_tt.rows) % g_tt.rows * g_tt.cols + ((x + sx) % g_tt.cols + g_tt.cols) % g_tt.cols);
    else if (mwm::Has(rc, x, z)) RD(k) = (DWORD)((rc.j0 + mwm::Mod(z - rc.j0 + sz, rc.j1 - rc.j0)) * g_tt.cols + rc.i0 + mwm::Mod(x - rc.i0 + sx, rc.i1 - rc.i0));   // around the slot, as its descriptors went
  }
  if (g_tt.tIdx && (!TtRotIn(g_tt.tIdx, 4, g_tt.tStride, g_tt.tRows, (int)dx / 4, (int)dz / 4) || !TtRotIn(g_tt.tUni, 1, g_tt.tStride, g_tt.tRows, (int)dx / 4, (int)dz / 4))) return 0;
  for (int i = 0; i < g_tt.nLay; i++) if (!TtRotIn(g_tt.lay[i], 4, g_tt.tw, g_tt.th, (int)dx / 16, (int)dz / 16)) return 0;
  if (part) {
    // one slot moved: the grid's own rectangle (owner +0x148) and the whole grid's shift stand; the slot's cells get
    // the step as their extra (site H subtracts it), and only their models are written
    MkGateExtra(0);   // the gate value is read before the table steps
    if (!MkShiftStep(g_tt.cols, g_tt.rows, rc, (int)dx, (int)dz)) return 0;
    TtModels(TtModelShift(0), TtModelShift(1), &rc);
    return 1;
  }
  DWORD r = g_tt.owner + 0x148;
  if (RD(r + 8) != RD(r) && RD(r + 0xC) != RD(r + 4)) { RD(r) += (DWORD)(int)dx; RD(r + 4) += (DWORD)(int)dz; RD(r + 8) += (DWORD)(int)dx; RD(r + 0xC) += (DWORD)(int)dz; }
  g_ttShift[0] += (int)dx; g_ttShift[1] += (int)dz;
  TtModels((float)(g_ttShift[0] - g_tt.s0[0]), (float)(g_ttShift[1] - g_tt.s0[1]));
  return 1;
}
static DWORD TtHash() {
  const int n = g_tt.cols * g_tt.rows; DWORD h = 2166136261u;
  h = TtFnv(h, g_tt.vec, (size_t)n * 4); h = TtFnv(h, g_tt.desc, (size_t)n * 0x70);
  for (int i = 0; i < n; i++) { DWORD s = RD(g_tt.desc + 0x70 * i + 0x38); if (s) h = TtFnv(h, s + 0x10, 12); }
  h = TtFnv(h, g_tt.recs, (size_t)g_tt.nRecs * 16); h = TtFnv(h, g_tt.keys, (size_t)g_tt.nKeys * 8);
  if (g_tt.tIdx) { h = TtFnv(h, g_tt.tIdx, (size_t)g_tt.tStride * g_tt.tRows * 4); h = TtFnv(h, g_tt.tUni, (size_t)g_tt.tStride * g_tt.tRows); }
  for (int i = 0; i < g_tt.nLay; i++) h = TtFnv(h, g_tt.lay[i], (size_t)g_tt.tw * g_tt.th * 4);
  h = TtFnv(h, g_tt.owner + 0x148, 16);
  for (int i = 0; i < g_tt.nModel; i++) h = TtFnv(h, g_tt.model[i] + 0x80, 64);
  if (g_tt.G) h ^= TtGridHash(g_tt.G) * 31u;
  return h;
}

// ---- G-693 (docs/022 §8.8.51): EA's height map left loaded in live play, unloaded the way EA's Buy exit does ----
// EA's bulldoze 0xB04AF0 loads the map (0xC63840, keep 0) and marks the terrain dirty (0xC645F0: WM+0x46 = 1); nothing
// unloads it until the next Buy / blueprint exit [verified, capstone, Steam 1.67]. Before a whole-cell step, on the sim
// thread and before the main-thread hold, the slide runs what managed code runs there: World.BuildRoutingData
// (0x78AE40 -> 0xC6BCC0: returns at once unless WM+0x46, else EA's save-time terrain commit) and then
// World.UnloadHeightMapRelatedData(false) (0x787060 -> 0xC638E0: a no-op while keep-loaded WM+0x152; else the job
// 0xC62BF0 posted with mask 1 and waited for, 0x59A350 / 0x59A500, which frees the optimizer copy and the map, TD+0x1C = 1).
// Height-field shapes (vtable 0x107690C) keep a raw pointer into the samples (docs/044 §9.6; at EA's own Buy exit that is
// a use-after-free). When any is in the cells or descriptors and HeightShapeGuard is not parking, the map's vtable is
// swapped for one whose destructor parks it here; the parked map is freed by EA's destructor 0xAA87E0 once no cell or
// descriptor holds a height-field shape. Edit modes / keep-loaded are left to the gate (logged ceiling).
static const DWORD kHfShapeVt = 0x0107690C, kMapVt = 0x01064068, kMapDtor = 0x00AA87E0;
static bool (*g_eaUnload)(DWORD wm);          // NULL = entry bytes differ (the gate's ceiling then stands)
static void (*g_eaRouteData)();
static bool (*g_hsGuardOn)();                 // heightpager.cpp: HeightShapeGuard parks maps itself
static void (*g_mapDtor)(DWORD m);
static bool EaUnload(DWORD wm) { return ((bool(__fastcall*)(P, P, DWORD))(DWORD_PTR)0x00C638E0)((P)(DWORD_PTR)wm, 0, 0); }
static void EaRouteData() { ((void(__cdecl*)())(DWORD_PTR)0x0078AE40)(); }
static void EaMapDtor(DWORD m) { ((void(__fastcall*)(P, P, DWORD))(DWORD_PTR)kMapDtor)((P)(DWORD_PTR)m, 0, 1); }
static const int kHmParkMax = 8;
static DWORD g_hmPark[kHmParkMax], g_hmParkVt[kHmParkMax]; static int g_nHmPark;
static DWORD g_hmArmed, g_hmArmedVt;          // the map whose vtable is swapped (one at a time)
static DWORD g_hmWm;                        // the world of the last pre-step (the quit sweep's)
static LONG g_hmUnloads, g_hmCommits, g_hmParked, g_hmFreed, g_hmCeil;
static void* __fastcall HmParkDtor(DWORD m, DWORD, DWORD) {   // runs in EA's unload job (main thread; the sim thread waits)
  RD(m) = g_hmArmedVt; g_hmArmed = 0;
  if (g_nHmPark < kHmParkMax) { g_hmPark[g_nHmPark] = m; g_hmParkVt[g_nHmPark++] = g_hmArmedVt; g_hmParked++; return (void*)(DWORD_PTR)m; }
  g_mapDtor(m); return (void*)(DWORD_PTR)m;   // list full: EA's own delete (vanilla behaviour)
}
static DWORD g_hmParkVtbl[1] = { (DWORD)(DWORD_PTR)HmParkDtor };
static int TtHfShapes(DWORD wm) {             // height-field shapes in the cells (+0x70) and descriptors (+0x38)
  const DWORD owner = RD(wm + 0x58), td = RD(wm + 0x54); int k = 0;
  if (owner && Readable(owner, 0xC8)) { const int nc = TtVecN(owner + 0xB0, 4);
    for (int i = 0; i < nc; i++) { DWORD c = RD(RD(owner + 0xB0) + 4 * i), s = c && Readable(c, 0x74) ? RD(c + 0x70) : 0; if (s && Readable(s, 4) && RD(s) == kHfShapeVt) k++; } }
  if (td && Readable(td, 0xD4)) { const int nd = TtVecN(td + 0xAC, 0x70);
    for (int i = 0; i < nd; i++) { DWORD s = RD(RD(td + 0xAC) + 0x70 * i + 0x38); if (s && Readable(s, 4) && RD(s) == kHfShapeVt) k++; } }
  return k;
}
// parked maps go once no height-field shape is left in this world (a parked map of a quit world: its cells are gone)
static void TtParkSweep(DWORD wm, const char* why) {
  if (!g_nHmPark || !wm || TtHfShapes(wm)) return;
  for (int i = 0; i < g_nHmPark; i++) { g_mapDtor(g_hmPark[i]); g_hmFreed++; }
  Log("R-8 heights: %d parked height map(s) freed at %s (no height-field shape left)", g_nHmPark, why); g_nHmPark = 0;
}
// 0 = no map live, or unloaded; 1 = still live (the gate's ceiling refuses, logged here)
static int TtHeightsBeforeSlide(DWORD wm, int dx, int dz) {
  if (!g_terrainSlide || !wm || (!dx && !dz) || dx % 256 || dz % 256) return 0;
  g_hmWm = wm; TtParkSweep(wm, "slide");
  const DWORD td = RD(wm + 0x54);
  if (!td || !Readable(td, 0x24) || (!RD(td + 8) && *(volatile BYTE*)(DWORD_PTR)(td + 0x1C) == 1)) return 0;
  const BYTE keep = *(volatile BYTE*)(DWORD_PTR)(wm + 0x152), edit = *(volatile BYTE*)(DWORD_PTR)(wm + 0x1B4);
  if (keep || edit || !g_eaUnload) {
    g_hmCeil++; Log("R-8 heights: height map live and not unloaded (%s); the gate refuses r8-heights-live", !g_eaUnload ? "unload entry bytes differ" : keep ? "keep-loaded WM+0x152 (Edit Town)" : "edit mode WM+0x1B4");
    return 1;
  }
  const double t0 = g_now ? g_now() : 0;
  const BYTE dirty = *(volatile BYTE*)(DWORD_PTR)(wm + 0x46);
  if (dirty && g_eaRouteData) { g_eaRouteData(); g_hmCommits++; }
  const DWORD m = RD(td + 8); const int hf = TtHfShapes(wm);
  const bool park = m && hf && !(g_hsGuardOn && g_hsGuardOn());
  if (park) { g_hmArmedVt = RD(m); g_hmArmed = m; RD(m) = (DWORD)(DWORD_PTR)g_hmParkVtbl; }
  const bool ok = g_eaUnload(wm);
  if (g_hmArmed) { RD(g_hmArmed) = g_hmArmedVt; g_hmArmed = 0; }   // the job did not drop it: EA's vtable back
  const bool live = RD(td + 8) || *(volatile BYTE*)(DWORD_PTR)(td + 0x1C) != 1;
  if (!live) g_hmUnloads++;
  Log("R-8 heights: EA's unload before the slide (%s): terrain dirty %d%s, height-field shapes %d (%s), %.0f ms, map %s", ok ? "ok" : "job failed",
      dirty, dirty ? (g_eaRouteData ? " committed by EA's BuildRoutingData" : " (no commit: entry bytes differ)") : "", hf,
      !hf ? "none" : park ? "map parked until they go" : "HeightShapeGuard parks it", (g_now ? g_now() : 0) - t0, live ? "still live: the gate refuses" : "unloaded");
  return live ? 1 : 0;
}

// ---- the gate: shapes checked before anything is written; 0 = go (active or not), < 0 = refused ----
static int TtCmp(const void* a, const void* b) { DWORD x = *(const DWORD*)a, y = *(const DWORD*)b; return x < y ? -1 : x > y; }
static bool TtIn(const DWORD* s, int n, DWORD p) { return n > 0 && bsearch(&p, s, n, 4, TtCmp) != NULL; }
static const char* g_ttWhy;
#define TT_NO(w) do { g_ttWhy = (w); return -1; } while (0)
static int TtShape(DWORD owner, DWORD wm, DWORD G, const Win& win, const Item* P, int nP, const Item* V, int nV) {
  TtState& t = g_tt;
  if (!owner || !Readable(owner, 0x1B0) || RD(owner) != kCellOwnerVt || RD(owner + 0xC8) != 0x100) TT_NO("r8-owner-shape");
  t.owner = owner; t.cols = (int)RD(owner + 0xC0); t.rows = (int)RD(owner + 0xC4);
  const int n = t.cols * t.rows;
  if (t.cols <= 0 || t.rows <= 0 || t.cols > 64 || t.rows > 64 || TtVecN(owner + 0xB0, 4) != n) TT_NO("r8-slot-grid");
  t.vec = RD(owner + 0xB0);
  t.td = RD(owner + 0x64);
  if (!t.td || t.td != RD(wm + 0x54) || !Readable(t.td, 0xD4) || RD(t.td) != 0x01076B0C) TT_NO("r8-terraindata-shape");
  if (RD(t.td + 0x08) || *(volatile BYTE*)(DWORD_PTR)(t.td + 0x1C) != 1) TT_NO("r8-heights-live");
  if ((int)RD(t.td + 0xCC) != t.cols || (int)RD(t.td + 0xD0) != t.rows || TtVecN(t.td + 0xAC, 0x70) != n || TtVecN(t.td + 0xBC, 4) != n) TT_NO("r8-descriptor-count");
  t.desc = RD(t.td + 0xAC);
  if (!Readable(t.desc, (SIZE_T)n * 0x70)) TT_NO("r8-descriptor-count");
  for (int i = 0; i < n; i++) if (RD(RD(t.td + 0xBC) + 4 * i) != t.desc + 0x70 * i) TT_NO("r8-grid-not-one-to-one");
  // cells: in the window, size 256, their scene model ours to write (not in V's list), their shape in P's list
  DWORD* sP = (DWORD*)TtBuf((size_t)(nP + nV + 2) * 4); if (!sP) TT_NO("r8-memory");
  DWORD* sV = sP + nP + 1;
  for (int i = 0; i < nP; i++) sP[i] = P[i].p;
  for (int i = 0; i < nV; i++) sV[i] = V[i].p;
  qsort(sP, nP, 4, TtCmp); qsort(sV, nV, 4, TtCmp);
  t.nModel = 0;
  for (int i = 0; i < n; i++) {
    DWORD c = RD(t.vec + 4 * i), d = t.desc + 0x70 * i;
    if (!c || !Readable(c, 0x140)) TT_NO("r8-cell-unreadable");
    if (!In(win, (float)(int)RD(c + 4), (float)(int)RD(c + 8)) || RD(c + 0x14) != 0x100 || RD(c + 0x18) != 0x100) TT_NO("r8-cell-outside-window");
    if (RD(c + 4) != RD(d) || RD(c + 8) != RD(d + 4)) TT_NO("r8-cell-not-paired");
    DWORD m = RD(c + 0x6C), s = RD(c + 0x70);
    if (m) {
      if (!Readable(m, 0x2D0) || RD(m) != 0x00FF97F8 || RD(m + 0x100) || TtIn(sV, nV, m) || t.nModel >= 1024) TT_NO("r8-cell-model-shape");
      t.model[t.nModel] = m; t.mcell[t.nModel] = (WORD)i; t.mox[t.nModel] = RD(m + 0xB0); t.moz[t.nModel] = RD(m + 0xB8); t.nModel++;
    }
    if (s && !TtIn(sP, nP, s)) TT_NO("r8-cell-shape-not-in-physics");
    DWORD ds = RD(d + 0x38); if (ds && !Readable(ds, 0x20)) TT_NO("r8-descriptor-shape");
  }
  t.rn = RD(wm + 0x5C);
  if (t.rn) {
    if (!Readable(t.rn, 0xD0)) TT_NO("r8-road-shape");
    t.nRecs = TtVecN(t.rn + 0x1C, 16); t.nKeys = TtVecN(t.rn + 0xC0, 8);
    if ((t.nRecs && t.nRecs != n) || t.nRecs < 0 || t.nKeys < 0) TT_NO("r8-road-records");
    t.recs = RD(t.rn + 0x1C); t.keys = RD(t.rn + 0xC0);
  }
  if (*(volatile BYTE*)(DWORD_PTR)(t.td + 0xA8)) {
    t.tStride = (int)RD(t.td + 0x6C); const int nI = TtVecN(t.td + 0x94, 4), nU = TtVecN(t.td + 0x74, 1);
    if (t.tStride <= 0 || nI <= 0 || nI != nU || nI % t.tStride) TT_NO("r8-type-map-shape");
    t.tIdx = RD(t.td + 0x94); t.tUni = RD(t.td + 0x74); t.tRows = nI / t.tStride;
  }
  t.blend = RD(t.td + 0x0C); t.nLay = 0;
  if (t.blend) {
    if (!Readable(t.blend, 0x4C) || RD(t.blend) != 0x01076334) TT_NO("r8-blend-shape");
    if (AtlasPaintPagerHolds((const void*)(DWORD_PTR)t.blend)) TT_NO("r8-paint-paged");
    t.tw = (int)RD(t.blend + 0x10); t.th = (int)RD(t.blend + 0x14);
    for (int v = 0; v < 3; v++) {
      const int k = TtVecN(t.blend + 0x1C + 0x10 * v, 4); if (k < 0) TT_NO("r8-blend-shape");
      for (int j = 0; j < k; j++) {
        DWORD L = RD(RD(t.blend + 0x1C + 0x10 * v) + 4 * j); if (!L) continue;
        if (!RD(L) && !RD(L + 4)) continue;
        if ((int)RD(L + 4) != t.tw * t.th || t.nLay >= 64) TT_NO("r8-blend-layer-size");
        t.lay[t.nLay++] = RD(L);
      }
    }
  }
  if (!G && g_wrLoading) return 0;   // window restore at load: G is built after the load from the moved inputs (0xC6D33A)
  if (!G) TT_NO("r8-needs-gridkeys");
  t.G = G; t.gw = (int)RD(G + 4); t.gh = (int)RD(G + 8);
  if (t.gw <= 0 || t.gh <= 0 || (int)RD(G + 0xC) != t.gw * t.gh || TtVecN(G + 0x1C, 2) != t.gw * t.gh) TT_NO("r8-g-shape");
  t.nGLay = 0;
  for (int v = 0; v < 2; v++) {
    const int k = TtVecN(G + 0x7A0 + 0x10 + 0x10 * v, 16); if (k < 0) TT_NO("r8-g-layer-shape");
    for (int j = 0; j < k; j++) {
      DWORD e = RD(G + 0x7B0 + 0x10 * v) + 16 * j; const int m = TtVecN(e, 1);
      if (!m) continue;
      if (m != t.gw * t.gh || t.nGLay >= 32) TT_NO("r8-g-layer-shape");
      t.gLay[t.nGLay++] = RD(e);
    }
  }
  return 0;
}
#undef TT_NO
// Session hook after the lists: sets g_ttActive. owner = R-7's cell owner (0 = R-7 off this run)
static int TtGate(DWORD owner, DWORD wm, DWORD G, int dx, int dz, const Win& win, const Item* P, int nP, const Item* V, int nV) {
  g_ttActive = 0; memset(&g_tt, 0, sizeof g_tt);
  if (!g_terrainSlide || !owner) return 0;
  if (dx % 256 || dz % 256) { Log("R-8: step (%d, %d) is not whole terrain cells (256 m): terrain tables not moved this run (R-7 only)", dx, dz); return 0; }
  g_ttWhy = NULL;
  if (TtShape(owner, wm, G, win, P, nP, V, nV) < 0) { g_ttRefused++; Log("RESULT REFUSED %s (R-8 terrain tables); nothing written", g_ttWhy); return -1; }
  g_tt.s0[0] = g_ttShift[0]; g_tt.s0[1] = g_ttShift[1];
  g_tt.hash0 = TtHash(); g_ttActive = 1; g_ttRuns++;
  Log("lists R-8: terrain %d x %d cells, models %d, road records %d, road keys %d, type map %d x %d blocks, blend layers %d (%d x %d tiles), G %d x %d (layer grids %d), shift (%d, %d)",
      g_tt.cols, g_tt.rows, g_tt.nModel, g_tt.nRecs, g_tt.nKeys, g_tt.tStride, g_tt.tRows, g_tt.nLay, g_tt.tw, g_tt.th, g_tt.gw, g_tt.gh, g_tt.nGLay, g_ttShift[0], g_ttShift[1]);
  return 0;
}
// rollback: every direction done is undone in reverse (the inverse rotations and adds). Tables here; G in TtGridUndo.
static void TtUndo(float d[2][2]) {
  for (int k = 1; k >= 0; k--) if (g_tt.tabDone[k]) { if (TtTables(-d[k][0], -d[k][1])) { g_tt.tabDone[k] = 0; g_ttUndone++; } }
}
static int TtGridUndo(int rw, float d[2][2]) {
  int ok = 1;
  for (int k = 1; k >= 0; k--) if (g_tt.gridDone[k]) { if (TtGrid(g_tt.G, rw, -d[k][0], -d[k][1])) g_tt.gridDone[k] = 0; else ok = 0; }
  return ok;
}
static void TtCounters(const char* when) {
  if (g_r7Sites > kR7N) Log("R-8 counters at %s: site H key builds %ld, terrain shift (%d, %d), runs %ld, refused %ld, applied %ld, undone %ld, differ %ld",
                            when, g_r7Calls[7], g_ttShift[0], g_ttShift[1], g_ttRuns, g_ttRefused, g_ttApplied, g_ttUndone, g_ttDiffer);
}
static void TtReset(const char* why) {
  if (g_ttShift[0] || g_ttShift[1]) Log("R-8: terrain shift (%d, %d) reset at %s", g_ttShift[0], g_ttShift[1], why);
  g_ttShift[0] = g_ttShift[1] = 0; g_ttActive = 0;
  MkHReset();   // MW-2: the slots' extras go with the shift they add to
  if (g_hmUnloads || g_hmCeil) Log("R-8 heights counters at %s: unloads %ld, commits %ld, parked %ld, freed %ld, ceiling %ld, still parked %d", why, g_hmUnloads, g_hmCommits, g_hmParked, g_hmFreed, g_hmCeil, g_nHmPark);
  TtParkSweep(g_hmWm, why); g_hmWm = 0;   // the script's world quit runs before EA's teardown: shapes still there keep it parked
}
