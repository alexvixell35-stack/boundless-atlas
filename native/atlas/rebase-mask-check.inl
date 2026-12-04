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
    SeamUndoRun(A3(R)); g_shift[0] = 0; MkHReset(); g_mk.slot = 1; g_r.mkSet = 0;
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
    free(g_mkHBuf); g_mkH = h0; g_mkHBuf = b0; g_mkHCols = c0; g_mkHRows = r0; g_ttShift[0] = s0; g_ttShift[1] = s1; g_r7Src = src0; g_r7Calls[7] = calls0; }
  SelfCheckMaskRt();
}
