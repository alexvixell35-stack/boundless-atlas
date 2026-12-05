// Multi-window MW-2 (docs/049 §6.1), self-check of the masked slide's core (mwmaskcore.h) against the whole-world slide's
// own functions: on the whole grid the core must give what the slide gives today, and on a slot's rectangle what the
// slide gives on that rectangle taken out as a world of its own. Included by rebase.cpp after rebase-gaps-check.inl.
static int MkFkGrid(int* c, int* r) { *c = 4; *r = 4; return 1; }
// ---- the masked passes in a world of two slots: 2 x 1 terrain cells, slot 1 = the west cell slides alone ----
// Each pass must leave the east slot's tables as they were and give the west slot what the pass gives it as a world of
// its own. (That a pass on the whole grid equals the release pass is run 5 of the export: the whole self-check again
// with every pass on its rectangle path.)
static void SelfCheckMaskRt() {
  const MkState m0 = g_mk; const int f0 = g_mkForce, b0 = g_mkBack, set0 = g_r.mkSet, ex0 = g_r.mkEx[0], ex1 = g_r.mkEx[1], sh0 = g_shift[0], sh1 = g_shift[1], seam0 = g_nSeam;
  int* const h0 = g_mkH; int* const hb0 = g_mkHBuf; const int hc0 = g_mkHCols, hr0 = g_mkHRows;
  const mwm::Rect west = { 0, 0, 1, 1 };
  g_mkForce = 0; g_mkBack = 0; g_mk.slot = 1; g_mk.r = west; g_mk.cols = 2; g_mk.rows = 1; g_shift[0] = g_shift[1] = 0; g_mkH = NULL; g_mkHBuf = NULL; g_r.mkSet = 0;
  { // chunk table, column clear, seam: 16 x 8 chunks, the west slot steps 2 chunks east
    BYTE* area; DWORD* t; BYTE* R = FakeR(16, 8, &area, &t);
    BYTE* a1; DWORD* t1; BYTE* R1 = FakeR(8, 8, &a1, &t1);   // the west slot as a world of its own
    static DWORD t0[128], tmp[128]; memcpy(t0, t, sizeof t0);
    BYTE* area0 = (BYTE*)malloc(128 * 40); memcpy(area0, area, 128 * 40);
    const DWORD ah0 = AreaHash(A3(R));
    int nrec = 0, nref = 0, n1 = 0, r1 = 0;
    g_mk.slot = 0; SeamCompact(A3(R1), 8, 8, 2, 0, &n1, &r1); SeamUndoRun(A3(R1)); g_mk.slot = 1;
    Chk(SeamCompact(A3(R), 16, 8, 2, 0, &nrec, &nref) == 0 && n1 == 16 && nrec == n1 && nref == r1, "mask Rt: the seam compacts in the slot what the slot compacts as a world of its own (16 records)");
    RotateTab(t, tmp, 16, 8, 2, 0);
    Route rt; memset(&rt, 0, sizeof rt); rt.R = A3(R); rt.w = 16; rt.h = 8; WORD cnt[32]; rt.cnt = cnt; rt.nCnt = 32;
    const int cleared = ColumnClear(rt, 2, 0);
    bool in = true, out = true, zero = true;
    for (int z = 0; z < 8; z++) for (int x = 0; x < 16; x++) {
      if (x < 8) { in &= t[z * 16 + (x + 2) % 8] == t0[z * 16 + x]; if (x < 2) zero &= *(const WORD*)(area + t[z * 16 + x]) == 0; }
      else out &= t[z * 16 + x] == t0[z * 16 + x] && !memcmp(area + t0[z * 16 + x], area0 + t0[z * 16 + x], 40);
    }
    int bad = 0, al = 0; SeamScan(A3(R), 16, 8, &bad, &al);
    Chk(in && cleared == 16 && zero, "mask Rt: the slot's chunks rotate inside the slot and its two wrapped columns are cleared");
    Chk(out, "mask Rt: the other slot's chunk table and records are untouched");
    Chk(bad == 0, "mask Rt: no bad reference after the masked compaction, rotation and clear (scan of the whole graph)");
    ColumnRestore(rt, 2, 0); RotateTab(t, tmp, 16, 8, -2, 0); SeamUndoRun(A3(R));
    Chk(!memcmp(t, t0, sizeof t0) && AreaHash(A3(R)) == ah0 && g_nSeam == seam0, "mask Rt: the rollback restores the table and every record");
    // the stash keeps a record by the slot's own frame: the whole window's shift plus the slot's extra as at the gate
    g_shift[0] = 64; g_r.mkSet = 0; const bool s1 = MkShiftStep(2, 1, west, 512, 0) == 1 && MkSlotShift(0) == 64 + 512 && MkSlotShift(1) == 0;
    MkShiftStep(2, 1, west, 256, 0);   // pass T steps the table during the run: the gate value stands
    SeamCompact(A3(R), 16, 8, 2, 0, &nrec, &nref);
    Chk(s1 && MkSlotShift(0) == 64 + 512 && g_nSeam == seam0 + 16 && g_seam[seam0].ax == 4 - (64 + 512) / 32, "mask Rt: a stashed record is filed in the slot's frame (window shift + the slot's extra at the gate)");
    g_mk.slot = 0; const bool plain = MkSlotShift(0) == 64; g_mk.slot = 1;
    Chk(plain, "mask Rt: without a mask the frame is the window shift alone");
    // MW-7: the west cell (chunks 0-7) has moved alone, the east one (8-15) has not: a link goes back inside one cell's
    // frame only
    Chk(SeamSameFrame(6, 0, 7, 0) && SeamSameFrame(8, 3, 15, 7) && !SeamSameFrame(7, 0, 8, 0) && !SeamSameFrame(8, 2, 7, 2),
        "mask Rt: a stashed seam link is restored only between cells of one frame");
    SeamUndoRun(A3(R)); g_shift[0] = 0; MkHReset(); g_mk.slot = 1; g_r.mkSet = 0;
    Chk(SeamSameFrame(7, 0, 8, 0), "mask Rt: without an extras table every seam link may go back");
    { // a chunk table that does not fit the armed grid (15 chunks over 2 cells) fails the pass and is not half moved
      BYTE* a2; DWORD* t2; BYTE* R2 = FakeR(15, 8, &a2, &t2); static DWORD tmp2[120], c2[120]; memcpy(c2, t2, sizeof c2);
      static RunState rs; memset(&rs, 0, sizeof rs); rs.nDirs = 2; rs.rt.R = A3(R2); rs.rt.w = 15; rs.rt.h = 8; rs.rt.tmp = tmp2;
      const LONG odd0 = g_mkOdd; const int tt0 = g_ttActive; g_ttActive = 0;
      Chk(RouteApply(rs, 64.0f, 0.0f) == 3 && g_mkOdd > odd0 && !memcmp(t2, c2, sizeof c2) && g_mkBack == 0, "mask Rt: a routing table that does not fit the armed grid fails the pass, nothing rotated");
      g_mkOdd = odd0; g_ttActive = tt0; _aligned_free(R2); _aligned_free(a2); _aligned_free(t2); }
    _aligned_free(R); _aligned_free(area); _aligned_free(t); _aligned_free(R1); _aligned_free(a1); _aligned_free(t1); free(area0); }
  { // G keys: the shoreline tree (the step changes the order), the reverse map, the blocked buckets, the one-way erase
    auto e0 = g_gkRbErase; auto i0 = g_gkRbInsert; auto a0 = g_gkAlloc; auto fr0 = g_gkFree; auto be0 = g_gkBlkErase; auto bi0 = g_gkBlkInsert; const int tt0 = g_ttActive;
    const LONG er0 = g_gkErased, bk0 = g_gkBack, fe0 = g_fkErase, ff0 = g_fkFree;
    g_gkRbErase = FkRbErase; g_gkRbInsert = FkRbInsert; g_gkAlloc = FkAlloc; g_gkFree = FkFree; g_gkBlkErase = FkBlkErase; g_gkBlkInsert = FkBlkInsert; g_ttActive = 0;
    BYTE* G = Z3(0x800); BYTE* bk = Z3(8 * 4); const DWORD g = A3(G);
    *(DWORD*)(G + 4) = 129; *(DWORD*)(G + 8) = 64; *(DWORD*)(G + 0x360) = A3(bk); *(DWORD*)(G + 0x364) = 7;
    RD(g + 0x30) = RD(g + 0x34) = g + 0x30; RD(g + 0x4C) = RD(g + 0x50) = g + 0x4C;
    // chunk = z * 16 + x. West: (2, 1) = 0x12, (5, 3) = 0x35, (3, 7) = 0x73. East: (9, 1) = 0x19, (12, 3) = 0x3C, (11, 7) = 0x7B.
    // Cells of 4 m, 129 a row: west (10, 20), east (100, 20).
    static const GkDrop kIn[] = {
      { 0, { 0x00120000, 1, 2, 3 } }, { 0, { 0x00190000, 4, 5, 6 } }, { 0, { 0x00350001, 7, 8, 9 } }, { 0, { 0x003C0002, 10, 11, 12 } },
      { 0, { 0x00730000, 13, 14, 15 } }, { 0, { 0x007B0000, 16, 17, 18 } },
      { 1, { 1, 0x00120000, 0, 0 } }, { 1, { 2, 0x00190000, 0, 0 } },
      { 2, { 20 * 129 + 10, 1 } }, { 2, { 20 * 129 + 100, 2 } } };
    const int nIn = (int)(sizeof kIn / sizeof kIn[0]);
    GkFree(); g_gk = (GkDrop*)malloc(sizeof kIn); memcpy(g_gk, kIn, sizeof kIn); g_nGk = nIn;
    int ns = 0, nb = 0, nr = 0;
    const bool built = GkReinsert(g) == nIn; const DWORD gh0 = GridHash(g, &ns, &nb);
    auto has = [&](DWORD anchor, DWORD off, DWORD key) { bool f = false; RbWalk(anchor, [&](DWORD q) { f |= RD(q + off) == key; }); return f; };
    auto blocked = [&](DWORD key) { bool f = false; for (DWORD q = RD(A3(bk) + 4 * (key % 7)); q; q = RD(q + 8)) f |= RD(q) == key; return f; };
    auto sorted = [&]() { DWORD prev = 0; bool ok = true; RbWalk(g + 0x30, [&](DWORD q) { ok &= RD(q + 0x10) >= prev; prev = RD(q + 0x10); }); return ok; };
    // one chunk row south (32 m): the west keys jump over the east keys of their old row
    const bool ran = GridApply(g, 16, 8, 0.0f, 32.0f, &ns, &nb) == 1;
    Chk(built && ran && has(g + 0x30, 0x10, 0x00220000) && has(g + 0x30, 0x10, 0x00450001) && has(g + 0x30, 0x10, 0x00830000) && !has(g + 0x30, 0x10, 0x00120000),
        "mask Rt: the slot's shoreline keys take the step (one that leaves the rectangle too, on a round trip)");
    Chk(has(g + 0x30, 0x10, 0x00190000) && has(g + 0x30, 0x10, 0x003C0002) && has(g + 0x30, 0x10, 0x007B0000) && ns == 6, "mask Rt: the other slot's shoreline keys stand");
    Chk(sorted(), "mask Rt: the shoreline tree is in order again (the slot's nodes left it and entered at their new keys)");
    Chk(has(g + 0x4C, 0x14, 0x00220000) && has(g + 0x4C, 0x14, 0x00190000), "mask Rt: the reverse map's key copy moves for the slot only");
    Chk(blocked(20 * 129 + 10 + 8 * 129) && !blocked(20 * 129 + 10) && blocked(20 * 129 + 100), "mask Rt: the slot's blocked cell moves to its new bucket, the other slot's stays");
    g_mkBack = 1; GridApply(g, 16, 8, 0.0f, -32.0f, &ns, &nb); g_mkBack = 0;
    Chk(GridHash(g, &ns, &nb) == gh0 && sorted(), "mask Rt: the way back restores every key, also the one that had left the rectangle (hash as before)");
    // one-way: only the slot's leaving row is dropped
    const bool c1 = GkCount(g, 16, 8, 0, 1, 0, 8, &ns, &nr, &nb) == 0 && ns == 1 && nr == 0 && nb == 0;
    g_mk.slot = 0; const bool c0 = GkCount(g, 16, 8, 0, 1, 0, 8, &ns, &nr, &nb) == 0 && ns == 2; g_mk.slot = 1;
    Chk(c1 && c0, "mask Rt: the one-way erase counts the slot's leaving row only (1 key; the whole window would drop 2)");
    Chk(GkErase(g, 16, 8, 0, 1, 0, 8) == 1 && !has(g + 0x30, 0x10, 0x00730000) && has(g + 0x30, 0x10, 0x007B0000), "mask Rt: the erase takes the slot's key and leaves the other slot's");
    Chk(GkReinsert(g) == 1 && GridHash(g, &ns, &nb) == gh0, "mask Rt: the rollback inserts it again (hash as before)");
    GkFree();
    g_gkRbErase = e0; g_gkRbInsert = i0; g_gkAlloc = a0; g_gkFree = fr0; g_gkBlkErase = be0; g_gkBlkInsert = bi0; g_ttActive = tt0;
    g_gkErased = er0; g_gkBack = bk0; g_fkErase = fe0; g_fkFree = ff0;
    _aligned_free(G); _aligned_free(bk); }   // shortcut: the fake nodes are not freed (self-check only, as SelfCheckP3)
  free(g_mkHBuf); g_mkH = h0; g_mkHBuf = hb0; g_mkHCols = hc0; g_mkHRows = hr0;
  g_mk = m0; g_mkForce = f0; g_mkBack = b0; g_r.mkSet = set0; g_r.mkEx[0] = ex0; g_r.mkEx[1] = ex1; g_shift[0] = sh0; g_shift[1] = sh1;
}
// R-8's tables and its part of pass Rt on a rectangle: the 4 x 4 cell fake of SelfCheckTt as two slots of 2 x 4 cells,
// the west one steps a cell east alone.
static void SelfCheckMaskTt() {
  static TtState tt0; tt0 = g_tt;
  const MkState m0 = g_mk; const int f0 = g_mkForce, b0 = g_mkBack, set0 = g_r.mkSet, ex0 = g_r.mkEx[0], ex1 = g_r.mkEx[1], inf0 = g_inferred, ts0 = g_terrainSlide, act0 = g_ttActive, sh0 = g_ttShift[0], sh1 = g_ttShift[1];
  const Win w0 = g_r.win[0]; void (*mw0)(DWORD, const float*) = g_modelWrite; const LONG runs0 = g_ttRuns;
  int* const h0 = g_mkH; int* const hb0 = g_mkHBuf; const int hc0 = g_mkHCols, hr0 = g_mkHRows;
  g_inferred = 1; g_terrainSlide = 1; g_modelWrite = TtFakeModelWrite; g_ttShift[0] = g_ttShift[1] = 0; g_mkForce = 0; g_mkBack = 0; g_mk.slot = 0; g_mkH = NULL; g_mkHBuf = NULL; g_r.mkSet = 0;
  const Win w = { 0.0f, 1024.0f, 0.0f, 1024.0f }; g_r.win[0] = w;
  TtFake f; memset(&f, 0, sizeof f); TtFakeBuild(f, 0);
  // the east half gets content of its own, so a write there shows
  auto fill = [](BYTE* base, int esz, int tw, int th, int x0) { for (int z = 0; z < th; z++) for (int x = x0; x < 2 * x0; x++) for (int b = 0; b < esz; b++) base[((size_t)z * tw + x) * esz + b] = (BYTE)(x * 7 + z * 13 + b + 1); };
  fill(f.tIdx, 4, 256, 256, 128); fill(f.tUni, 1, 256, 256, 128); fill(f.lay0, 4, 64, 64, 32); fill(f.lay1, 4, 64, 64, 32); fill(f.gd, 2, kFgw, kFgh, 128); fill(f.gl0, 1, kFgw, kFgh, 128); fill(f.gl1, 1, kFgw, kFgh, 128);
  const bool gate = TtGateW(f, 256, 0, w) == 0 && g_ttActive == 1;
  const DWORD G = A32(f.G);
  struct Tab { BYTE* live; int esz, tw, th, k; BYTE* snap; };
  Tab tabs[] = { { f.vec, 4, 4, 4, 1 }, { f.recs, 16, 4, 4, 1 }, { f.tIdx, 4, 256, 256, 64 }, { f.tUni, 1, 256, 256, 64 }, { f.lay0, 4, 64, 64, 16 }, { f.lay1, 4, 64, 64, 16 },
                 { f.gd, 2, kFgw, kFgh, 64 }, { f.gl0, 1, kFgw, kFgh, 64 }, { f.gl1, 1, kFgw, kFgh, 64 } };
  const int nTabs = (int)(sizeof tabs / sizeof tabs[0]);
  for (int i = 0; i < nTabs; i++) { const size_t nb = (size_t)tabs[i].tw * tabs[i].th * tabs[i].esz; tabs[i].snap = (BYTE*)malloc(nb); memcpy(tabs[i].snap, tabs[i].live, nb); }
  BYTE* desc0 = (BYTE*)malloc(0x70 * 16); memcpy(desc0, f.desc, 0x70 * 16);
  DWORD own0[4]; memcpy(own0, f.owner + 0x148, 16);
  const mwm::Rect west = { 0, 0, 2, 4 }, east = { 2, 0, 4, 4 };
  // is the live table the snapshot rotated inside the slot (and nothing else)?
  auto rotated = [&](int from, int to, const mwm::Rect& rc, int cells) { bool ok = true;
    for (int i = from; i < to; i++) { const Tab& t = tabs[i]; const size_t nb = (size_t)t.tw * t.th * t.esz; BYTE* x = (BYTE*)malloc(nb); BYTE* tmp = (BYTE*)malloc(nb);
      memcpy(x, t.snap, nb); mwm::RotSub(x, tmp, t.esz, t.tw, mwm::Scale(rc, t.k), cells * t.k, 0); ok &= !memcmp(x, t.live, nb); free(x); free(tmp); }
    return ok; };
  g_mk.slot = 1; g_mk.r = west; g_mk.cols = 4; g_mk.rows = 4;
  const bool ran = TtTables(256.0f, 0.0f) == 1;
  Chk(gate && ran && rotated(0, 6, west, 1), "mask R-8: cell slots, road records, type map and blend layers rotate inside the slot; nothing outside it changes");
  bool dIn = true, dOut = true, mIn = true, mOut = true;
  for (int i = 0; i < 16; i++) { const int x = i % 4, src = (i / 4) * 4 + (x + 1) % 2; const DWORD d = A32(f.desc) + 0x70 * i, m = A32(f.models) + 0x2D0 * i;
    if (x < 2) { const BYTE* s = desc0 + 0x70 * src;
      dIn &= RD(d) == *(const DWORD*)s + 256 && RD(d + 4) == *(const DWORD*)(s + 4) && RF(d + 0x10) == *(const float*)(s + 0x10) + 256.0f && RF(d + 0x20) == *(const float*)(s + 0x20) + 256.0f && RF(d + 0x28) == *(const float*)(s + 0x28);
      mIn &= RF(m + 0xB0) == (float)(256 * x + 128 + 256) && RF(m + 0xB8) == (float)(256 * (i / 4) + 128); }
    else { dOut &= !memcmp((const void*)(DWORD_PTR)d, desc0 + 0x70 * i, 0x70); mOut &= RF(m + 0xB0) == (float)(256 * x + 128); } }
  Chk(dIn && dOut, "mask R-8: the slot's descriptors move with their cells and take the step; the other slot's are byte for byte as before");
  Chk(mIn && mOut, "mask R-8: only the slot's cell models are written");
  Chk(g_ttShift[0] == 0 && g_ttShift[1] == 0 && !memcmp(own0, f.owner + 0x148, 16), "mask R-8: the whole grid's terrain shift and the grid's own rectangle stand");
  Chk(g_mkH && mwm::ShiftAt(g_mkH, 4, 4, 300, 700, 0) == 256 && mwm::ShiftAt(g_mkH, 4, 4, 100, 100, 0) == 256 && mwm::ShiftAt(g_mkH, 4, 4, 600, 100, 0) == 0 && mwm::ShiftAt(g_mkH, 4, 4, 300, 700, 1) == 0,
      "mask R-8: the step is the slot's extra in the site H table, for its cells only");
  Chk(RD(A32(f.keys)) == 1 && RD(A32(f.keys) + 8) == 4, "mask R-8: a road key's descriptor index goes round the slot (0 -> 1, 5 -> 4), not round the grid");
  // G under the routing lock: grids, tree cells, the reverse map's key copy, the lot shoreline, the body seed, a polygon
  const int cellAt = 10 * kFgw + 100 / 4;
  const bool g1 = TtGrid(G, 32, 256.0f, 0.0f) == 1;
  Chk(g1 && rotated(6, 9, west, 1), "mask R-8: G's cells and layer grids rotate inside the slot (the padding column and the other slot stand)");
  Chk(RD(A32(f.nA) + 0x18) == (DWORD)(cellAt + 64) && RD(A32(f.nA) + 0x1C) == 0xFFFFFFFF && RD(A32(f.nB) + 0x14) == ((DWORD)(35 + 8) << 16 | 5) && RD(A32(f.nB) + 0x18) == (DWORD)(cellAt + 64)
      && RD(A32(f.cv)) == (DWORD)(cellAt + 64) && RD(A32(f.cv) + 4) == (DWORD)(cellAt + kFgw + 64) && RD(G + 0x39C + 8 * 3) == (DWORD)(cellAt + 64) && RF(A32(f.dv)) == 356.0f && RF(A32(f.dv) + 8) == 40.0f,
      "mask R-8: the slot's tree cells, key copy, lot shoreline, body seed and polygon point take the step; an unset cell (-1) stays");
  // the same entries seen from the other slot: its own step must not move them
  g_mk.r = east;
  const bool g2 = TtGrid(G, 32, 256.0f, 0.0f) == 1 && RD(A32(f.nA) + 0x18) == (DWORD)(cellAt + 64) && RD(A32(f.nB) + 0x14) == ((DWORD)(35 + 8) << 16 | 5) && RD(A32(f.cv) + 4) == (DWORD)(cellAt + kFgw + 64) && RF(A32(f.dv)) == 356.0f;
  g_mkBack = 1; const bool g3 = TtGrid(G, 32, -256.0f, 0.0f) == 1; g_mkBack = 0;
  Chk(g2 && g3 && rotated(6, 9, west, 1), "mask R-8: a step of the other slot leaves this slot's entries and grids alone, and comes back");
  // the rollback of the west slot's step: tables, extra, models and G as at the gate
  g_mk.r = west;
  g_mkBack = 1; const bool u1 = TtGrid(G, 32, -256.0f, 0.0f) == 1; g_mkBack = 0;
  const bool u2 = TtTables(-256.0f, 0.0f) == 1;
  Chk(u1 && u2 && TtHash() == g_tt.hash0 && mwm::ShiftAt(g_mkH, 4, 4, 300, 700, 0) == 0 && rotated(0, 9, west, 0), "mask R-8: the inverse step restores every table (terrain hash as at the gate) and takes the extra back");
  for (int i = 0; i < nTabs; i++) free(tabs[i].snap);
  free(desc0); TtFakeFree(f);
  free(g_mkHBuf); g_mkH = h0; g_mkHBuf = hb0; g_mkHCols = hc0; g_mkHRows = hr0;
  g_tt = tt0; g_mk = m0; g_mkForce = f0; g_mkBack = b0; g_r.mkSet = set0; g_r.mkEx[0] = ex0; g_r.mkEx[1] = ex1; g_inferred = inf0; g_terrainSlide = ts0; g_ttActive = act0; g_ttShift[0] = sh0; g_ttShift[1] = sh1;
  g_r.win[0] = w0; g_modelWrite = mw0; g_ttRuns = runs0;
}
static int R9SplitShapes(RunState& r, const Win& win, float dx, float dz);   // rebase.cpp, below
// R-9 on a rectangle: the 4 x 4 cell fake as two slots of 2 x 4 cells; the west one slides a cell west alone, one way.
// Its strip is planned, built and rolled back inside the slot, with EA's builders faked as in SelfCheckR9.
static void SelfCheckMaskR9() {
  static TtState tt0; tt0 = g_tt;
  const MkState m0 = g_mk; const int f0 = g_mkForce, b0 = g_mkBack, set0 = g_r.mkSet, ex0 = g_r.mkEx[0], ex1 = g_r.mkEx[1], sb0 = g_stripBuild, ts0 = g_terrainSlide, ok0 = g_r9ShapeOk, inf0 = g_inferred,
            gt0 = g_r9GridTest, act0 = g_ttActive, sh0 = g_ttShift[0], sh1 = g_ttShift[1], nw0 = g_r9NoWorld, pn0 = g_r9PoolN;
  const Win w0 = g_r.win[0]; void (*mw0)(DWORD, const float*) = g_modelWrite; BYTE* const pool0 = g_r9Pool;
  int* const h0 = g_mkH; int* const hb0 = g_mkHBuf; const int hc0 = g_mkHCols, hr0 = g_mkHRows;
  const LONG c0[6] = { g_r9Gates, g_r9Ready, g_r9Refused, g_r9Built, g_r9Undone, g_ttRuns };
  auto dt0 = g_r9Dtor; auto ct0 = g_r9Ctor; auto st0 = g_r9Stream; auto cl0 = g_r9Clone; auto sa0 = g_r9ShapeAdd; auto sr0 = g_r9ShapeRemove; auto mr0 = g_r9ModelRemove;
  auto db0 = g_r9DescBuild; auto ha0 = g_r9Has; auto gr0 = g_r9GetRes; auto rl0 = g_r9Release; auto shl0 = g_r9Shell;
  Snap* const snap0 = g_snap; const int nSnap0 = g_nSnap; Item* const p0 = g_r.items[PS_P]; const int np0 = g_r.n[PS_P];
  g_stripBuild = 1; g_terrainSlide = 1; g_r9ShapeOk = 1; g_inferred = 1; g_modelWrite = TtFakeModelWrite; g_r9GridTest = 1; g_ttShift[0] = g_ttShift[1] = 0;
  g_r9Dtor = FkDtor; g_r9Ctor = FkCtor; g_r9Stream = FkStream; g_r9Clone = FkClone; g_r9ShapeAdd = FkShapeAdd; g_r9ShapeRemove = FkShapeRemove;
  g_r9ModelRemove = FkModelRemove; g_r9DescBuild = FkDescBuild; g_r9Has = FkHas; g_r9GetRes = FkGetRes; g_r9Release = FkRelease; g_r9Shell = FkShell; g_r9ShellLot = 0;
  g_mkForce = 0; g_mkBack = 0; g_mkH = NULL; g_mkHBuf = NULL; g_r.mkSet = 0;
  g_r9Pool = (BYTE*)TtZ(0x300 * 256); g_r9PoolN = 0;
  BYTE* flags = (BYTE*)TtZ(0x1C0); RD(A32(flags) + 0x1B4) = 1;
  TtFake a; memset(&a, 0, sizeof a); TtFakeBuild(a, 0);
  RD(A32(a.owner) + 0x14) = A32(flags); RD(A32(a.td) + 0x34) = 10;
  const Win w = { 0.0f, 1024.0f, 0.0f, 1024.0f }, ws = { 0.0f, 512.0f, 0.0f, 1024.0f }; g_r.win[0] = w;   // ws: the slot's own window (the item passes test it)
  const int n = kFc * kFr; Item ci[kFc * kFr], sh[kFc * kFr];
  for (int i = 0; i < n; i++) {
    ci[i].p = RD(A32(a.vec) + 4 * i); ci[i].a = 0; ci[i].id = i; ci[i].holder = H_CELL;
    sh[i].p = R9Alloc(0x20); sh[i].a = 0; sh[i].id = 100 + i; sh[i].holder = H_SHAPE; RD(ci[i].p + 0x70) = sh[i].p; }
  static BYTE pos0[kFc * kFr][0x50], dpos0[kFc * kFr][0x30];
  for (int i = 0; i < n; i++) { memcpy(pos0[i], (void*)(DWORD_PTR)ci[i].p, 0x50); memcpy(dpos0[i], a.desc + 0x70 * i, 0x30); }
  const mwm::Rect west = { 0, 0, 2, 4 };
  g_mk.slot = 1; g_mk.r = west; g_mk.cols = 4; g_mk.rows = 4;
  const bool gate = TtGateW(a, -256, 0, w, sh, n) == 0 && g_ttActive == 1;
  const int ready = R9Gate(NULL, 0, -256, 0, 1);
  Chk(gate && ready == 1 && g_r9.n == 4 && g_r9.c[0].slot == 1 && g_r9.c[3].slot == 13 && g_r9.c[0].x == 256 && g_r9.c[0].sx == 512 && g_r9.c[0].ox == -256 && g_r9.c[0].osx == 0,
      "mask R-9: the gate plans the slot's own entered column (cell column 1, source x 512; the whole window would enter column 3)");
  Chk(R9InLeaving(4, 4, -256, 0, 100, 300) && !R9InLeaving(4, 4, -256, 0, 300, 300) && !R9InLeaving(4, 4, -256, 0, 600, 300), "mask R-9: the leaving strip is the slot's west column; nothing of the other slot leaves");
  { // G-621 with the slot's window: the east slot's cells stand outside it and are not leaving cells
    Item* const t0 = g_r.items[PS_T]; const int nt0 = g_r.n[PS_T], pf0 = g_r.nPFull; Item sh2[kFc * kFr]; memcpy(sh2, sh, sizeof sh2);
    g_r.items[PS_P] = sh2; g_r.n[PS_P] = n; g_r.items[PS_T] = ci; g_r.n[PS_T] = n;
    bool own = R9SplitShapes(g_r, ws, -256.0f, 0.0f) == 4 && g_r.n[PS_P] == n - 4 && g_r.nPFull == n;
    for (int i = n - 4; i < n; i++) own &= (sh2[i].id - 100) % 4 == 0;
    Chk(own, "mask R-9: the strip step owns the shapes of the slot's leaving column only; the other slot's cells give none");
    g_r.items[PS_P] = p0; g_r.n[PS_P] = np0; g_r.items[PS_T] = t0; g_r.n[PS_T] = nt0; g_r.nPFull = pf0; }
  for (int i = 0; i < n; i++) R7Add(ci[i].p, (int)RD(ci[i].p + 4), (int)RD(ci[i].p + 8));
  int movedCells = 0; for (int i = 0; i < n; i++) movedCells += Apply(ci[i], ws, -256.0f, 0.0f);
  const bool r8 = TtTables(-256.0f, 0.0f) && TtGrid(A32(a.G), 32, -256.0f, 0.0f);
  static Snap snaps[2 * kFc * kFr]; memset(snaps, 0, sizeof snaps);
  for (int i = 0; i < n; i++) for (int k = 0; k < 2; k++) { Snap& x = snaps[2 * i + k]; x.off = (WORD)(k ? 0x18 : 0x10); x.addr = sh[i].p + x.off; x.old = RD(x.addr); x.holder = H_SHAPE; x.id = sh[i].id; }
  g_snap = snaps; g_nSnap = 2 * n; g_r.items[PS_P] = sh; g_r.n[PS_P] = n;
  Chk(movedCells == 8 && r8 && R9Build() == 1 && g_r9.built == 4 && R9Check() == 0, "mask R-9: the slot's strip is built: every entered cell at its slot, its shape listed, its source as planned");
  bool east = true, kept = true;
  for (int i = 0; i < n; i++) { int sx = 0, sz = 0; R7Src(ci[i].p, &sx, &sz);
    if (i % 4 >= 2) east &= !memcmp(pos0[i], (void*)(DWORD_PTR)ci[i].p, 0x50) && !memcmp(dpos0[i], a.desc + 0x70 * i, 0x30) && RD(A32(a.vec) + 4 * i) == ci[i].p && sx == 256 * (i % 4) && sz == 256 * (i / 4);
    else if (i % 4 == 1) kept &= RD(A32(a.vec) + 4 * (i - 1)) == ci[i].p && (int)RD(ci[i].p + 4) == 0 && sx == 256 && sz == 256 * (i / 4); }
  Chk(east, "mask R-9: the other slot's cells, descriptors and source keys are as before");
  Chk(kept && mwm::ShiftAt(g_mkH, 4, 4, 100, 100, 0) == -256 && mwm::ShiftAt(g_mkH, 4, 4, 600, 100, 0) == 0 && g_ttShift[0] == 0,
      "mask R-9: the slot's kept cell stands one cell west and keeps its source; the step is the slot's extra (place - extra = source)");
  // rollback: the strip undone, the cells and R-8 back
  const bool undo = R9Undo() == 1;
  g_snap = snap0; g_nSnap = nSnap0; g_r.items[PS_P] = p0; g_r.n[PS_P] = np0;
  for (int i = 0; i < n; i++) Apply(ci[i], Moved(ws, -256.0f, 0.0f), 256.0f, 0.0f);
  g_mkBack = 1; const bool r8b = TtTables(256.0f, 0.0f) && TtGrid(A32(a.G), 32, 256.0f, 0.0f); g_mkBack = 0;
  bool back = true, dback = true, srcOk = true;
  for (int i = 0; i < n; i++) { int sx = 0, sz = 0;
    back &= !memcmp(pos0[i] + 4, (void*)(DWORD_PTR)(ci[i].p + 4), 0x18) && !memcmp(pos0[i] + 0x40, (void*)(DWORD_PTR)(ci[i].p + 0x40), 0x10);
    static const int kD[] = { 0, 4, 8, 0xC, 0x10, 0x14, 0x20, 0x28 };
    for (int k = 0; k < 8; k++) dback &= !memcmp(dpos0[i] + kD[k], a.desc + 0x70 * i + kD[k], 4);
    R7Src(ci[i].p, &sx, &sz); srcOk &= sx == (int)RD(ci[i].p + 4) && sz == (int)RD(ci[i].p + 8); }
  Chk(undo && r8b && back && dback && srcOk && mwm::ShiftAt(g_mkH, 4, 4, 100, 100, 0) == 0, "mask R-9: the rollback puts every cell and descriptor back, source keys = own keys, the slot's extra 0");
  R9Free(); R7Reset("self-check");
  TtFakeFree(a); _aligned_free(flags); _aligned_free(g_r9Pool); g_r9Pool = pool0; g_r9PoolN = pn0;
  free(g_mkHBuf); g_mkH = h0; g_mkHBuf = hb0; g_mkHCols = hc0; g_mkHRows = hr0;
  g_tt = tt0; g_mk = m0; g_mkForce = f0; g_mkBack = b0; g_r.mkSet = set0; g_r.mkEx[0] = ex0; g_r.mkEx[1] = ex1; g_stripBuild = sb0; g_terrainSlide = ts0; g_r9ShapeOk = ok0; g_inferred = inf0;
  g_r9GridTest = gt0; g_ttActive = act0; g_ttShift[0] = sh0; g_ttShift[1] = sh1; g_r9NoWorld = nw0; g_r.win[0] = w0; g_modelWrite = mw0;
  g_r9Gates = c0[0]; g_r9Ready = c0[1]; g_r9Refused = c0[2]; g_r9Built = c0[3]; g_r9Undone = c0[4]; g_ttRuns = c0[5];
  g_r9Dtor = dt0; g_r9Ctor = ct0; g_r9Stream = st0; g_r9Clone = cl0; g_r9ShapeAdd = sa0; g_r9ShapeRemove = sr0; g_r9ModelRemove = mr0;
  g_r9DescBuild = db0; g_r9Has = ha0; g_r9GetRes = gr0; g_r9Release = rl0; g_r9Shell = shl0;
}
static void SelfCheckMask() {
  unsigned seed = 4242; auto rnd = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return (int)((seed >> 8) % (unsigned)n); };
  // ---- blocker 3: the sub-grid rotation against Rotate (pass Rt: chunk table, colour index) and TtRot (R-8 tables, G) ----
  { bool full = true, tt = true, sub = true, wr = true;
    static DWORD a[576], b[576], c[576], tmp[576], s[576];
    static BYTE d1[64 * 0x70], d2[64 * 0x70], d3[64 * 0x70];
    for (int run = 0; run < 200; run++) {
      const int w = 4 + rnd(21), h = 4 + rnd(21), sx = rnd(19) - 9, sz = rnd(19) - 9;
      for (int i = 0; i < w * h; i++) a[i] = (DWORD)rnd(1 << 30);
      memcpy(b, a, sizeof a); memcpy(c, a, sizeof a);
      Rotate(b, tmp, w, h, sx, sz); mwm::RotSub(c, tmp, 4, w, mwm::Full(w, h), sx, sz);
      full &= !memcmp(b, c, (size_t)w * h * 4);
      for (int z = 0; z < h; z++) for (int x = 0; x < w; x++) wr &= Wrapped(x, z, w, h, sx, sz) == mwm::Wrapped(mwm::Full(w, h), x, z, sx, sz);
      mwm::Rect e; e.i0 = rnd(w - 1); e.i1 = e.i0 + 1 + rnd(w - e.i0); e.j0 = rnd(h - 1); e.j1 = e.j0 + 1 + rnd(h - e.j0);
      const int W = e.i1 - e.i0, H = e.j1 - e.j0;
      for (int z = 0; z < H; z++) memcpy(s + z * W, a + (e.j0 + z) * w + e.i0, (size_t)W * 4);
      Rotate(s, tmp, W, H, sx, sz);
      memcpy(c, a, sizeof a); mwm::RotSub(c, tmp, 4, w, e, sx, sz);
      for (int z = 0; z < h; z++) for (int x = 0; x < w; x++) sub &= c[z * w + x] == (mwm::Has(e, x, z) ? s[(z - e.j0) * W + x - e.i0] : a[z * w + x]);
      const int tw = 2 + rnd(7), th = 2 + rnd(7); const size_t tn = (size_t)tw * th * 0x70;
      for (size_t i = 0; i < tn; i++) d1[i] = (BYTE)rnd(256);
      memcpy(d2, d1, tn); memcpy(d3, d1, tn);
      tt &= TtRot((DWORD)(DWORD_PTR)d2, 0x70, tw, th, sx, sz) == 1;
      mwm::RotSub(d3, TtBuf(tn), 0x70, tw, mwm::Full(tw, th), sx, sz);
      tt &= !memcmp(d2, d3, tn);
    }
    Chk(full, "mask: the sub-grid rotation on the whole table = Rotate (pass Rt)");
    Chk(tt, "mask: the sub-grid rotation on the whole table = TtRot (R-8 tables, descriptor size)");
    Chk(sub, "mask: a slot's rectangle rotates as Rotate does on that rectangle alone; nothing outside it changes");
    Chk(wr, "mask: wrapped on the whole table = Wrapped (the column clear of a one-way slide)"); }
  // ---- blocker 1: the R-9 strip plan of a rectangle against R9Plan and R9InLeaving ----
  { bool full = true, sub = true, bound = true, lv = true;
    R9State* st = (R9State*)malloc(sizeof(R9State)); mwm::Cell* c = (mwm::Cell*)malloc(sizeof(mwm::Cell) * kR9Cap);
    for (int run = 0; st && c && run < 200; run++) {
      const int cols = 2 + rnd(15), rows = 2 + rnd(15), dx = 256 * (rnd(7) - 3), dz = 256 * (rnd(7) - 3);
      const int shift[2] = { 256 * (rnd(9) - 4), 32 * (rnd(65) - 32) };
      auto same = [&](int n, int x0, int z0, int i0, int j0, int w, int gridCols) {
        bool ok = true;
        for (int k = 0; k < n; k++) { const R9Cell& a = st->c[k]; const mwm::Cell& b = c[k];
          ok &= b.slot == (j0 + a.slot / w) * gridCols + i0 + a.slot % w && b.x == a.x + x0 && b.z == a.z + z0 && b.sx == a.sx + x0 && b.sz == a.sz + z0
             && b.ox == a.ox + x0 && b.oz == a.oz + z0 && b.osx == a.osx + x0 && b.osz == a.osz + z0; }
        return ok; };
      int n = R9Plan(cols, rows, dx, dz, shift, *st);
      full &= mwm::StripPlan(cols, rows, mwm::Full(cols, rows), dx, dz, shift, c, kR9Cap) == n && same(n, 0, 0, 0, 0, cols, cols);
      for (int z = -128; z < 256 * rows + 256; z += 128) for (int x = -128; x < 256 * cols + 256; x += 128)
        lv &= R9InLeaving(cols, rows, dx, dz, x, z) == mwm::InLeaving(mwm::Full(cols, rows), dx, dz, x, z);
      mwm::Rect r; r.i0 = rnd(cols - 1); r.i1 = r.i0 + 1 + rnd(cols - r.i0); r.j0 = rnd(rows - 1); r.j1 = r.j0 + 1 + rnd(rows - r.j0);
      n = R9Plan(r.i1 - r.i0, r.j1 - r.j0, dx, dz, shift, *st);
      sub &= mwm::StripPlan(cols, rows, r, dx, dz, shift, c, kR9Cap) == n && same(n, 256 * r.i0, 256 * r.j0, r.i0, r.j0, r.i1 - r.i0, cols);
      for (int k = 0; k < n; k++) bound &= c[k].x >= 256 * r.i0 && c[k].x < 256 * r.i1 && c[k].z >= 256 * r.j0 && c[k].z < 256 * r.j1;
    }
    Chk(st && c && full, "mask: the strip plan of the whole grid = R9Plan, cell by cell");
    Chk(sub, "mask: a slot's strip plan = R9Plan on that rectangle as a grid of its own, at the slot's place");
    Chk(bound, "mask: every entered place lies inside the slot's rectangle (EA's builders are asked by the slot's place only)");
    Chk(lv, "mask: the leaving strip of the whole grid = R9InLeaving");
    free(st); free(c); }
  // ---- blocker 4: site H per cell, through the site's own body (R7Site, entry 7) ----
  { int* const h0 = g_mkH; int* const b0 = g_mkHBuf; const int c0 = g_mkHCols, r0 = g_mkHRows, s0 = g_ttShift[0], s1 = g_ttShift[1];
    const LONG src0 = g_r7Src, calls0 = g_r7Calls[7];
    g_mkH = NULL; g_mkHBuf = NULL; g_ttShift[0] = 512; g_ttShift[1] = -256;
    DWORD stack[16] = { 0 }, img[8] = { 0 };
    auto H = [&](int cx, int cz, int* x, int* z) {   // the stack copies of the centre, as the site finds them
      stack[0x24 / 4] = (DWORD)cz; stack[0x2C / 4] = (DWORD)cx; img[RI_ESP] = (DWORD)(DWORD_PTR)stack - 4;
      R7Site(img, 7); *x = (int)img[RI_EDX]; *z = (int)img[RI_ECX]; };
    int x, z; bool plain = true, in = true, out = true;
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { H(256 * i + 128, 256 * j + 128, &x, &z); plain &= x == 256 * i + 128 - 512 && z == 256 * j + 128 + 256; }
    Chk(plain && !g_mkH, "mask: site H without a slot table subtracts the one terrain shift, as before");
    const mwm::Rect r = { 1, 1, 3, 3 }, big = { 0, 0, 5, 4 };
    Chk(!MkShiftStep(4, 4, big, 256, 0) && !g_mkH, "mask: a rectangle outside the grid makes no table");
    Chk(MkShiftStep(4, 4, r, 256, -512) == 1 && g_mkH && MkShiftStep(4, 4, r, 256, 0) == 1, "mask: a slot's steps make the table and add up");
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) {
      H(256 * i + 128, 256 * j + 128, &x, &z);
      if (mwm::Has(r, i, j)) in &= x == 256 * i + 128 - 512 - 512 && z == 256 * j + 128 + 256 + 512; else out &= x == 256 * i + 128 - 512 && z == 256 * j + 128 + 256;
    }
    Chk(in, "mask: site H in a slot that slid alone subtracts the terrain shift and the slot's extra");
    Chk(out, "mask: site H outside that slot is unchanged");
    H(-128, 300, &x, &z); const bool neg = x == -128 - 512 && z == 300 + 256;
    H(300, 256 * 4 + 128, &x, &z);
    Chk(neg && x == 300 - 512 && z == 256 * 4 + 128 + 256, "mask: a centre outside the grid gets no extra");
    int ex = 0, ez = 0; const mwm::Rect two = { 0, 1, 2, 2 };
    Chk(mwm::ShiftOf(g_mkH, 4, r, &ex, &ez) && ex == 512 && ez == -512 && !mwm::ShiftOf(g_mkH, 4, two, &ex, &ez), "mask: one extra per slot; a rectangle over two slots is not one slot");
    Chk(!MkShiftStep(8, 8, r, 256, 0), "mask: a live table of another grid is not replaced (reset first)");
    MkHReset(); H(256 + 128, 256 + 128, &x, &z);
    Chk(!g_mkH && x == 256 + 128 - 512 && z == 256 + 128 + 256, "mask: the reset (with the terrain shift) hides the table");
    Chk(MkShiftStep(8, 8, r, 0, 256) == 1 && g_mkHCols == 8 && mwm::ShiftAt(g_mkH, 8, 8, 300, 300, 1) == 256 && mwm::ShiftAt(g_mkH, 8, 8, 300, 300, 0) == 0, "mask: after a reset the next grid gets a new, empty table");
    // ---- blocker 2: the armed mask (AtlasRebaseMask) ----
    { const MkState m0 = g_mk; int (* const gr0)(int*, int*) = g_spGrid; const int q0 = g_quiet;
      MkHReset(); g_spGrid = MkFkGrid; g_quiet = 1;
      Chk(AtlasRebaseMask(-1, 0, 0, 0, 0) == 0 && AtlasRebaseMask(-2, 0, 0, 0, 0) == 0, "mask: nothing armed: the slide is the whole window's");
      Chk(AtlasRebaseMask(3, 0, 0, 4, 4) == mwm::kArmed && AtlasRebaseMask(-2, 0, 0, 0, 0) == 3 && AtlasRebaseMask(-1, 0, 0, 0, 0) == 0, "mask: the whole grid arms under a slot id and limits the slide to no single slot");
      Chk(AtlasRebaseMask(3, 1, 1, 3, 3) == mwm::kPartial && AtlasRebaseMask(-2, 0, 0, 0, 0) == 0, "mask: part of the grid is refused (table passes not masked) and the refusal leaves nothing armed");
      Chk(AtlasRebaseMask(3, 0, 0, 5, 4) == mwm::kBadRect && AtlasRebaseMask(-7, 0, 0, 4, 4) == mwm::kBadSlot, "mask: a rectangle outside the grid, a bad slot id");
      const int clean = AtlasRebaseMask(-3, 0, 0, 0, 0);
      Chk(MkShiftStep(4, 4, r, 256, 0) == 1 && AtlasRebaseMask(3, 0, 0, 4, 4) == mwm::kMixed, "mask: the whole grid over a slot that slid alone is two slots");
      const int moved = AtlasRebaseMask(-3, 0, 0, 0, 0);
      MkHReset();
      Chk(clean == 0 && moved == 1 && AtlasRebaseMask(-3, 0, 0, 0, 0) == 0, "mask: moved reads 1 only while a slot stands shifted alone");
      Chk(AtlasRebaseMask(4, 0, 0, 4, 4) == mwm::kArmed && AtlasRebaseMask(0, 0, 0, 0, 0) == 0 && AtlasRebaseMask(-2, 0, 0, 0, 0) == 0, "mask: disarm");
      AtlasRebaseMask(4, 0, 0, 4, 4); MkHReset();
      Chk(AtlasRebaseMask(-2, 0, 0, 0, 0) == 0, "mask: the world-quit reset disarms");
      g_spGrid = NULL;
      Chk(AtlasRebaseMask(4, 0, 0, 4, 4) == mwm::kNoGrid, "mask: no terrain grid, nothing armed");
      g_spGrid = gr0; g_quiet = q0; g_mk = m0; }
    // ---- Session's window (MkWin): what the slide moves, and what RebaseNative.Window answers ----
    { const MkState m0 = g_mk; const Win w0 = g_r.win[0]; const int f0 = g_mkForce, bk0 = g_mkBack; Win v; bool same = true;
      g_mkForce = 0; g_mkBack = 0; g_mk.r = mwm::Full(4, 4); g_mk.cols = 4; g_mk.rows = 4;
      for (int run = 0; run < 200; run++) {
        const int w = 1 + rnd(1024), h = 1 + rnd(1024); const float ox = 32.0f * (rnd(65) - 32), oz = 0.25f * (rnd(4096) - 2048);
        const Win a = { ox, ox + 32.0f * w, oz, oz + 32.0f * h };
        g_mk.slot = run & 1;   // nothing armed, then the whole grid armed
        same &= MkWin(ox, oz, w, h, &v) && !memcmp(&v, &a, sizeof a);
      }
      Chk(same, "mask window: nothing armed, or the whole grid: the routing window bit for bit as before, whatever the graph's origin and shape");
      const mwm::Rect east = { 2, 0, 4, 4 }; g_mk.slot = 2; g_mk.r = east;
      Chk(MkWin(0.0f, 0.0f, 32, 32, &v) && v.x0 == 512.0f && v.x1 == 1024.0f && v.z0 == 0.0f && v.z1 == 1024.0f, "mask window: a slot armed: its cells in metres");
      { const Win al = MkAll(0.0f, 0.0f, 32, 32), ao = MkAll(-64.0f, 32.0f, 8, 4);
        Chk(al.x0 == 0.0f && al.x1 == 1024.0f && al.z0 == 0.0f && al.z1 == 1024.0f && ao.x0 == -64.0f && ao.x1 == 192.0f && ao.z0 == 32.0f && ao.z1 == 160.0f,
            "mask window: the whole window stays the whole routing window with a slot armed (what is live round the slot)"); }
      g_r.win[0] = v; mwm::Rect e4;
      Chk(MkTab(256, 256, &e4) && e4.i0 == 128 && MkPtIn(e4, 600.0f, 100.0f, 0.0f, 0.0f) && !MkPtIn(e4, 100.0f, 100.0f, 0.0f, 0.0f) && !MkPtIn(e4, 1100.0f, 100.0f, 0.0f, 0.0f),
          "mask window: with the slot's own window as the run's, a G polygon point is the slot's by its place in the grid");
      Chk(!MkWin(32.0f, 0.0f, 32, 32, &v) && v.x0 == 32.0f && v.x1 == 1056.0f && !MkWin(0.0f, 0.0f, 16, 16, &v) && v.x1 == 512.0f,
          "mask window: a routing graph that is not the cell grid gives no slot window (Session refuses); the whole window is answered");
      g_mk = m0; g_r.win[0] = w0; g_mkForce = f0; g_mkBack = bk0; }
    // ---- Session's two refusals and its commit (MkWholeGate, MkPartGate, MkShiftCommit) ----
    { const MkState m0 = g_mk; const int act0 = g_ttActive, s0x = g_shift[0], s0z = g_shift[1];
      const mwm::Rect west = { 0, 0, 2, 4 };
      MkHReset(); g_ttActive = 0; g_shift[0] = 512; g_shift[1] = -64;
      const bool free0 = MkWholeGate() == mwm::kGo && MkPartGate() == mwm::kGo; MkShiftCommit(256, -32);
      Chk(free0 && g_shift[0] == 768 && g_shift[1] == -96, "mask slide: nothing armed, no slot moved: no refusal with R-8 off, and the commit steps the window shift (the single window's slide)");
      g_mk.slot = 5; g_mk.r = mwm::Full(4, 4); g_mk.cols = 4; g_mk.rows = 4;
      const bool free1 = MkWholeGate() == mwm::kGo && MkPartGate() == mwm::kGo; MkShiftCommit(-256, 32);
      Chk(free1 && g_shift[0] == 512 && g_shift[1] == -64, "mask slide: the whole grid armed: no refusal with R-8 off, and the commit steps the window shift");
      g_mk.r = west;
      Chk(MkPartGate() == mwm::kNoTerrain && MkWholeGate() == mwm::kGo, "mask slide: a slot alone is refused while R-8 is not active (nothing would keep its step)");
      g_ttActive = 1;
      const bool go = MkPartGate() == mwm::kGo, step = MkShiftStep(4, 4, west, -256, 0) == 1; MkShiftCommit(-256, 0);
      Chk(go && step && g_shift[0] == 512 && g_shift[1] == -64 && mwm::ShiftAt(g_mkH, 4, 4, 100, 100, 0) == -256 && mwm::ShiftAt(g_mkH, 4, 4, 600, 100, 0) == 0,
          "mask commit: a slot that slid alone leaves the window shift; its step stands in the slot's extra, the other slot has none");
      Chk(MkWholeGate() == mwm::kGo, "mask slide: the moved slot's own next slide is not refused");
      g_mk.slot = 0; const int none = MkWholeGate();
      g_mk.slot = 5; g_mk.r = mwm::Full(4, 4);
      Chk(none == mwm::kSlotMoved && MkWholeGate() == mwm::kSlotMoved, "mask slide: a whole-window slide is refused while a slot stands moved (nothing armed, or the whole grid)");
      g_mk.slot = 0;
      Chk(MkShiftStep(4, 4, west, 256, 0) == 1 && g_mkH && MkWholeGate() == mwm::kGo, "mask slide: with the slot back home (extra 0, the table still live) the whole window slides again");
      // the guard (MkStepGate): one slot steps no further than the guard is wide; the whole window as far as asked
      const bool far0 = MkStepGate(4096, -2048) == mwm::kGo && MkStepGate(-512, 0) == mwm::kGo;
      g_mk.slot = 5; g_mk.r = mwm::Full(4, 4);
      Chk(far0 && MkStepGate(4096, -2048) == mwm::kGo && MkStepGate(0, 512) == mwm::kGo, "mask step: nothing armed, or the whole grid: any step, as before (the single window's slide)");
      g_mk.r = west;
      Chk(MkStepGate(256, 0) == mwm::kGo && MkStepGate(0, -256) == mwm::kGo && MkStepGate(512, 0) == mwm::kStepOverGuard && MkStepGate(0, -512) == mwm::kStepOverGuard && MkStepGate(-256, 512) == mwm::kStepOverGuard,
          "mask step: a slot alone steps one guard's width; a larger step on either axis is refused");
      MkHReset(); g_mk = m0; g_ttActive = act0; g_shift[0] = s0x; g_shift[1] = s0z; }
    // ---- the script half's reads (AtlasRebaseMask -4, -5): the extra shift of a slot's cells ----
    { const MkState m0 = g_mk; int (* const gr0)(int*, int*) = g_spGrid; const int q0 = g_quiet;
      const mwm::Rect west = { 0, 0, 2, 4 };
      MkHReset(); g_spGrid = MkFkGrid; g_quiet = 1;
      Chk(AtlasRebaseMask(-4, 0, 0, 0, 0) == 0 && AtlasRebaseMask(-5, 0, 0, 0, 0) == 0 && AtlasRebaseMask(-4, 0, 0, 2, 4) == 0 && AtlasRebaseMask(-5, 2, 0, 4, 4) == 0 && AtlasRebaseMask(-4, 0, 0, 5, 4) == mwm::kNoExtra,
          "mask extra: no slot has moved: nothing armed answers 0, every slot is at home, cells outside the grid are no slot");
      Chk(MkShiftStep(4, 4, west, -256, 512) == 1 && AtlasRebaseMask(-4, 0, 0, 2, 4) == -256 && AtlasRebaseMask(-5, 0, 0, 2, 4) == 512 && AtlasRebaseMask(-4, 2, 0, 4, 4) == 0 && AtlasRebaseMask(-5, 2, 0, 4, 4) == 0,
          "mask extra: the slot that slid alone has its step on x and on z, the other slot none");
      Chk(AtlasRebaseMask(-4, 1, 0, 3, 4) == mwm::kNoExtra && AtlasRebaseMask(-5, 0, 0, 4, 4) == mwm::kNoExtra && AtlasRebaseMask(-4, 0, 0, 0, 0) == 0, "mask extra: cells of two slots have no one extra; nothing armed still answers 0");
      { void AtlasRebaseShiftAt(float x, float z, int out[2]);   // rebase-pageshift.inl: the frame a lot's page is written in
        const int gs0 = g_shift[0], gs1 = g_shift[1]; int fa[2], fb[2], fc[2], fd[2]; g_shift[0] = 1024; g_shift[1] = -64;
        AtlasRebaseShiftAt(100.5f, 900.0f, fa); AtlasRebaseShiftAt(600.0f, 100.0f, fb); AtlasRebaseShiftAt(5000.0f, 100.0f, fc); AtlasRebaseShiftAt(-3.0f, 100.0f, fd);
        Chk(fa[0] == 768 && fa[1] == 448 && fb[0] == 1024 && fb[1] == -64 && fc[0] == 1024 && fc[1] == -64 && fd[0] == 1024 && fd[1] == -64,
            "mask frame: a place in the slot that slid alone stands at the window shift plus that slot's extra; any other place at the window shift");
        int* const h1 = g_mkH; g_mkH = NULL; AtlasRebaseShiftAt(100.5f, 900.0f, fa); g_mkH = h1;
        Chk(fa[0] == 1024 && fa[1] == -64, "mask frame: no slot has slid alone: every place stands at the window shift (the lot pager's frame of before)");
        g_shift[0] = gs0; g_shift[1] = gs1; }
      g_mk.slot = 6; g_mk.r = west; g_mk.cols = 4; g_mk.rows = 4;
      const int ax = AtlasRebaseMask(-4, 0, 0, 0, 0), az = AtlasRebaseMask(-5, 3, 3, 3, 3);
      g_mk.r.i0 = 2; g_mk.r.i1 = 4;
      Chk(ax == -256 && az == 512 && AtlasRebaseMask(-4, 0, 0, 0, 0) == 0 && AtlasRebaseMask(-4, 0, 0, 2, 4) == -256, "mask extra: without a rectangle the armed slot's own; a rectangle given is read whatever is armed");
      g_spGrid = NULL;
      const int kept = AtlasRebaseMask(-5, 0, 0, 2, 4);
      MkHReset();
      Chk(kept == 512 && AtlasRebaseMask(-4, 0, 0, 2, 4) == mwm::kNoExtra, "mask extra: the table carries its own grid; with no table and no terrain grid there is no slot");
      g_spGrid = gr0; g_quiet = q0; g_mk = m0; }
    free(g_mkHBuf); g_mkH = h0; g_mkHBuf = b0; g_mkHCols = c0; g_mkHRows = r0; g_ttShift[0] = s0; g_ttShift[1] = s1; g_r7Src = src0; g_r7Calls[7] = calls0; }
  SelfCheckMaskRt();
  SelfCheckMaskTt();
  SelfCheckMaskR9();
}
