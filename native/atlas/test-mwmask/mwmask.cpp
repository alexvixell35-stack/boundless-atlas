// Offline self-check of native/atlas/mwmaskcore.h (docs/049 MW-2, the masked slide's pure core): the sub-grid rotation
// against a whole-table reference, on the whole table and on a rectangle taken out as a table of its own; the wrapped
// test; the R-9 strip plan of a rectangle; the per-cell site H table; the arm gate; the slot's window; the slide's two refusals; the world-lot tree step.
//   native\atlas\test-mwmask\build.cmd          (mutants: node tools/selftest/mwmask/run.ts)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mwmaskcore.h"

static int g_checks, g_fails;
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }
static unsigned g_seed = 12345;
static int Rnd(int n) { g_seed = g_seed * 1664525u + 1013904223u; return (int)((g_seed >> 8) % (unsigned)n); }

// the whole-table rotation of the slide (rebase.cpp Rotate, rebase-tt.inl TtRot), written out again as the reference
static void RefRot(unsigned char* t, int esz, int w, int h, int sx, int sz) {
  const size_t n = (size_t)w * h * esz; unsigned char* tmp = (unsigned char*)malloc(n); memcpy(tmp, t, n);
  const int ax = ((sx % w) + w) % w, az = ((sz % h) + h) % h;
  for (int z = 0; z < h; z++) for (int x = 0; x < w; x++)
    memcpy(t + ((size_t)((z + az) % h) * w + (x + ax) % w) * esz, tmp + ((size_t)z * w + x) * esz, esz);
  free(tmp);
}
static bool RefWrapped(int x, int z, int w, int h, int dcx, int dcz) {   // rebase.cpp Wrapped
  return (dcx > 0 && x < dcx) || (dcx < 0 && x >= w + dcx) || (dcz > 0 && z < dcz) || (dcz < 0 && z >= h + dcz);
}

static void RotTests() {
  static const int kEsz[] = { 1, 2, 4, 16, 0x70 };
  bool full = true, sub = true, outside = true, back = true, still = true, wr = true, wrFull = true, wrCount = true;
  for (int run = 0; run < 400; run++) {
    const int esz = kEsz[Rnd(5)], w = 2 + Rnd(20), h = 2 + Rnd(20), sx = Rnd(49) - 24, sz = Rnd(49) - 24;
    const size_t n = (size_t)w * h * esz;
    unsigned char* a = (unsigned char*)malloc(n); unsigned char* b = (unsigned char*)malloc(n); unsigned char* c = (unsigned char*)malloc(n); unsigned char* tmp = (unsigned char*)malloc(n);
    for (size_t i = 0; i < n; i++) a[i] = (unsigned char)Rnd(256);
    // whole table = the reference
    memcpy(b, a, n); memcpy(c, a, n);
    mwm::RotSub(b, tmp, esz, w, mwm::Full(w, h), sx, sz); RefRot(c, esz, w, h, sx, sz);
    full &= !memcmp(b, c, n);
    // a rectangle = the reference run on that rectangle as a table of its own; nothing outside it changes
    mwm::Rect e; e.i0 = Rnd(w - 1); e.i1 = e.i0 + 1 + Rnd(w - e.i0); e.j0 = Rnd(h - 1); e.j1 = e.j0 + 1 + Rnd(h - e.j0);
    const int W = e.i1 - e.i0, H = e.j1 - e.j0;
    unsigned char* s = (unsigned char*)malloc((size_t)W * H * esz);
    for (int z = 0; z < H; z++) memcpy(s + (size_t)z * W * esz, a + ((size_t)(e.j0 + z) * w + e.i0) * esz, (size_t)W * esz);
    RefRot(s, esz, W, H, sx, sz);
    memcpy(b, a, n); mwm::RotSub(b, tmp, esz, w, e, sx, sz);
    for (int z = 0; z < h; z++) for (int x = 0; x < w; x++) {
      const unsigned char* got = b + ((size_t)z * w + x) * esz;
      if (mwm::Has(e, x, z)) sub &= !memcmp(got, s + ((size_t)(z - e.j0) * W + x - e.i0) * esz, esz);
      else outside &= !memcmp(got, a + ((size_t)z * w + x) * esz, esz);
    }
    // wrapped: exactly the elements whose content did not come from (x - sx, z - sz) inside the rectangle
    if (abs(sx) < W && abs(sz) < H) {
      int cnt = 0;
      for (int z = 0; z < h; z++) for (int x = 0; x < w; x++) {
        const bool wd = mwm::Wrapped(e, x, z, sx, sz); cnt += wd;
        if (!mwm::Has(e, x, z)) { wr &= !wd; continue; }
        const bool straight = mwm::Has(e, x - sx, z - sz);
        wr &= wd == !straight;
        if (straight) wr &= !memcmp(b + ((size_t)z * w + x) * esz, a + ((size_t)(z - sz) * w + x - sx) * esz, esz);   // kept content moved by the step itself
      }
      wrCount &= cnt == W * H - (W - abs(sx)) * (H - abs(sz));
    }
    for (int z = 0; z < h; z++) for (int x = 0; x < w; x++) wrFull &= mwm::Wrapped(mwm::Full(w, h), x, z, sx, sz) == RefWrapped(x, z, w, h, sx, sz);
    // the inverse step puts every byte back; a step of nothing or of whole widths changes nothing
    mwm::RotSub(b, tmp, esz, w, e, -sx, -sz); back &= !memcmp(b, a, n);
    mwm::RotSub(b, tmp, esz, w, e, 0, 0); mwm::RotSub(b, tmp, esz, w, e, 3 * W, -2 * H); still &= !memcmp(b, a, n);
    free(a); free(b); free(c); free(tmp); free(s);
  }
  Chk(full, "rotation: the whole table equals the slide's whole-world rotation (400 random tables, 5 element sizes)");
  Chk(sub, "rotation: a rectangle equals the whole-world rotation of that rectangle taken out as its own table");
  Chk(outside, "rotation: no byte outside the rectangle changes");
  Chk(back, "rotation: the inverse step restores every byte");
  Chk(still, "rotation: a step of 0 or of whole widths is the identity");
  Chk(wr, "wrapped: exactly the elements whose source lies across the rectangle's edge; kept content moved by the step");
  Chk(wrCount, "wrapped: W*H - (W-|sx|)*(H-|sz|) elements");
  Chk(wrFull, "wrapped: the whole table equals the slide's Wrapped");
  unsigned char one[4] = { 1, 2, 3, 4 }, t4[4];
  mwm::RotSub(NULL, t4, 1, 2, mwm::Full(2, 2), 1, 0); mwm::RotSub(one, NULL, 1, 2, mwm::Full(2, 2), 1, 0);
  mwm::Rect empty = { 1, 1, 1, 2 }; mwm::RotSub(one, t4, 1, 2, empty, 1, 1);
  Chk(one[0] == 1 && one[1] == 2 && one[2] == 3 && one[3] == 4, "rotation: no table, no scratch or an empty rectangle writes nothing");
  mwm::Rect r = { 2, 3, 5, 7 }, k8 = mwm::Scale(r, 8);
  Chk(k8.i0 == 16 && k8.j0 == 24 && k8.i1 == 40 && k8.j1 == 56, "scale: 8 routing chunks per cell side");
  Chk(mwm::Valid(r, 5, 7) && !mwm::Valid(r, 4, 7) && !mwm::Valid(r, 5, 6) && !mwm::Valid(empty, 9, 9) && !mwm::Valid(mwm::Full(0, 4), 0, 4), "rect: inside the grid and not empty");
  mwm::Rect neg = { -1, 0, 2, 2 };
  Chk(!mwm::Valid(neg, 4, 4) && mwm::IsFull(mwm::Full(16, 16), 16, 16) && !mwm::IsFull(r, 16, 16) && !mwm::IsFull(mwm::Full(16, 15), 16, 16), "rect: negative refused; full only as the whole grid");
}

// rebase-strip.inl R9Plan and R9InLeaving, written out again as the reference of the whole grid
static int RefPlan(int cols, int rows, int dx, int dz, const int shift[2], mwm::Cell* c) {
  const int sx = dx / 256, sz = dz / 256; int n = 0;
  for (int j = 0; j < rows; j++) for (int i = 0; i < cols; i++) {
    const int fi = i - sx, fj = j - sz;
    if (fi >= 0 && fi < cols && fj >= 0 && fj < rows) continue;
    mwm::Cell& e = c[n++];
    e.slot = j * cols + i; e.x = 256 * i; e.z = 256 * j;
    e.sx = e.x - (shift[0] + dx); e.sz = e.z - (shift[1] + dz);
    const int wi = ((fi % cols) + cols) % cols, wj = ((fj % rows) + rows) % rows;
    e.ox = 256 * wi + dx; e.oz = 256 * wj + dz;
    e.osx = 256 * wi - shift[0]; e.osz = 256 * wj - shift[1];
  }
  return n;
}
static bool RefLeaving(int cols, int rows, int dx, int dz, int x, int z) {
  if (x < 0 || z < 0) return false;
  const int i = x / 256, j = z / 256;
  if (i < 0 || i >= cols || j < 0 || j >= rows) return false;
  const int ti = i + dx / 256, tj = j + dz / 256;
  return ti < 0 || ti >= cols || tj < 0 || tj >= rows;
}

static void StripTests() {
  static mwm::Cell a[1024], b[1024];
  bool full = true, sub = true, bound = true, pair = true, src = true, leave = true, leaveFull = true;
  for (int run = 0; run < 400; run++) {
    const int cols = 2 + Rnd(15), rows = 2 + Rnd(15), dx = 256 * (Rnd(7) - 3), dz = 256 * (Rnd(7) - 3);
    const int shift[2] = { 256 * (Rnd(9) - 4), 32 * (Rnd(65) - 32) };
    // the whole grid = R9Plan
    const int nf = mwm::StripPlan(cols, rows, mwm::Full(cols, rows), dx, dz, shift, a, 1024), nr = RefPlan(cols, rows, dx, dz, shift, b);
    full &= nf == nr && !memcmp(a, b, sizeof(mwm::Cell) * (size_t)nr);
    for (int z = -256; z < 256 * rows + 256; z += 128) for (int x = -256; x < 256 * cols + 256; x += 128)
      leaveFull &= mwm::InLeaving(mwm::Full(cols, rows), dx, dz, x, z) == RefLeaving(cols, rows, dx, dz, x, z);
    // a rectangle = R9Plan on the rectangle as a grid of its own, moved to the rectangle's place
    mwm::Rect r; r.i0 = Rnd(cols - 1); r.i1 = r.i0 + 1 + Rnd(cols - r.i0); r.j0 = Rnd(rows - 1); r.j1 = r.j0 + 1 + Rnd(rows - r.j0);
    const int W = r.i1 - r.i0, H = r.j1 - r.j0, X0 = 256 * r.i0, Z0 = 256 * r.j0;
    const int n = mwm::StripPlan(cols, rows, r, dx, dz, shift, a, 1024), ns = RefPlan(W, H, dx, dz, shift, b);
    sub &= n == ns;
    int leaving = 0;
    for (int j = r.j0; j < r.j1; j++) for (int i = r.i0; i < r.i1; i++) leaving += mwm::InLeaving(r, dx, dz, 256 * i + 100, 256 * j + 7);
    leave &= leaving == n;
    for (int z = -256; z < 256 * rows + 256; z += 128) for (int x = -256; x < 256 * cols + 256; x += 128)
      if (x < X0 || x >= 256 * r.i1 || z < Z0 || z >= 256 * r.j1) leave &= !mwm::InLeaving(r, dx, dz, x, z);
    for (int k = 0; k < n && k < ns; k++) {
      const mwm::Cell& e = a[k]; const mwm::Cell& s = b[k];
      const int si = s.slot % W, sj = s.slot / W;
      sub &= e.slot == (r.j0 + sj) * cols + r.i0 + si && e.x == s.x + X0 && e.z == s.z + Z0 && e.sx == s.sx + X0 && e.sz == s.sz + Z0
          && e.ox == s.ox + X0 && e.oz == s.oz + Z0 && e.osx == s.osx + X0 && e.osz == s.osz + Z0;
      // the builders' place: inside the rectangle, so inside the grid, whatever the step
      bound &= e.x >= X0 && e.x < 256 * r.i1 && e.z >= Z0 && e.z < 256 * r.j1 && e.slot >= 0 && e.slot < cols * rows && e.slot == (e.z / 256) * cols + e.x / 256;
      // the source of the place after the step, and the wrapped cell: a leaving cell of the rectangle, its own source
      src &= e.sx == e.x - shift[0] - dx && e.sz == e.z - shift[1] - dz && e.osx == e.ox - dx - shift[0] && e.osz == e.oz - dz - shift[1];
      pair &= mwm::InLeaving(r, dx, dz, e.ox - dx, e.oz - dz);
      for (int m = 0; m < k; m++) pair &= a[m].slot != e.slot && (a[m].ox != e.ox || a[m].oz != e.oz);
    }
  }
  Chk(full, "strip plan: the whole grid equals R9Plan, cell by cell (400 random grids, steps and shifts)");
  Chk(sub, "strip plan: a rectangle equals R9Plan on that rectangle as its own grid, moved to its place");
  Chk(bound, "strip plan: every entered place lies in the rectangle and the grid (the builders are never asked outside)");
  Chk(src, "strip plan: source = place - shift - step; the wrapped cell's source = its old place - shift");
  Chk(pair, "strip plan: each entered cell pairs with one leaving cell of the rectangle, none twice");
  Chk(leave, "leaving strip: as many leaving cells as entered ones; nothing outside the rectangle leaves");
  Chk(leaveFull, "leaving strip: the whole grid equals R9InLeaving");
  const int s0[2] = { 0, 0 }; mwm::Rect r = { 1, 1, 4, 4 }, out = { 1, 1, 4, 9 };
  for (int i = 0; i < 16; i++) a[i].slot = -7;
  Chk(mwm::StripPlan(8, 8, r, 256, 0, s0, a, 2) == -1 && a[2].slot == -7 && mwm::StripPlan(8, 8, r, 256, 0, s0, a, 3) == 3, "strip plan: more cells than the cap is refused, nothing written past it");
  Chk(mwm::StripPlan(8, 8, out, 256, 0, s0, a, 64) == -2 && mwm::StripPlan(8, 8, r, 250, 0, s0, a, 64) == -2 && mwm::StripPlan(8, 8, r, 0, -32, s0, a, 64) == -2,
      "strip plan: a rectangle outside the grid or a step that is not whole cells is refused");
  Chk(mwm::StripPlan(8, 8, r, 0, 0, s0, a, 64) == 0 && mwm::StripPlan(8, 8, r, 2048, 0, s0, a, 64) == 9 && !mwm::InLeaving(r, 256, 0, -1, 300) && !mwm::InLeaving(r, 0, 256, 300, -1),
      "strip plan: no step enters nothing, a step past the width enters every cell; a negative point never leaves");
}

static void ShiftTests() {
  const int cols = 6, rows = 5;
  int tab[2 * 6 * 7];   // two rows past the grid, filled with a marker a read past the grid would return
  for (int i = 0; i < 2 * 6 * 7; i++) tab[i] = i < 2 * cols * rows ? 0 : 777;
  Chk(mwm::ShiftAt(NULL, cols, rows, 300, 300, 0) == 0 && mwm::ShiftAt(NULL, cols, rows, 300, 300, 1) == 0, "site H: no table (a single window) = no extra");
  mwm::Rect r = { 1, 2, 4, 4 }, other = { 4, 0, 6, 2 };
  mwm::ShiftAdd(tab, cols, r, 256, -512);
  bool in = true, out = true;
  for (int j = 0; j < rows; j++) for (int i = 0; i < cols; i++) {
    const int x = 256 * i + 128, z = 256 * j + 128, ex = mwm::ShiftAt(tab, cols, rows, x, z, 0), ez = mwm::ShiftAt(tab, cols, rows, x, z, 1);
    if (mwm::Has(r, i, j)) in &= ex == 256 && ez == -512 && mwm::ShiftAt(tab, cols, rows, 256 * i, 256 * j + 255, 0) == 256; else out &= ex == 0 && ez == 0;
  }
  Chk(in, "site H: every cell of the slot's rectangle gives the slot's extra, x and z apart, at any point of the cell");
  Chk(out, "site H: no cell outside the rectangle gets an extra");
  Chk(mwm::ShiftAt(tab, cols, rows, -1, 600, 0) == 0 && mwm::ShiftAt(tab, cols, rows, 600, -1, 1) == 0 && mwm::ShiftAt(tab, cols, rows, 256 * cols, 600, 0) == 0
      && mwm::ShiftAt(tab, cols, rows, 300, 256 * rows + 10, 0) == 0 && mwm::ShiftAt(tab, cols, rows, 300, 256 * rows + 10, 1) == 0, "site H: a centre outside the grid (negative or past it) gets no extra");
  // the key site: centre - whole-grid shift - the cell's extra
  const int shift[2] = { 512, 0 }, cx = 256 * 2 + 128, cz = 256 * 3 + 128;
  Chk(cx - shift[0] - mwm::ShiftAt(tab, cols, rows, cx, cz, 0) == 256 * 2 + 128 - 768 && cz - shift[1] - mwm::ShiftAt(tab, cols, rows, cx, cz, 1) == 256 * 3 + 128 + 512, "site H: centre - grid shift - the cell's extra");
  int ex = 9, ez = 9;
  Chk(mwm::ShiftOf(tab, cols, r, &ex, &ez) && ex == 256 && ez == -512 && mwm::ShiftOf(tab, cols, other, &ex, &ez) && ex == 0 && ez == 0, "slot extra: one value over the slot's rectangle");
  mwm::Rect mixed = { 0, 2, 2, 3 }, mixedZ = { 1, 1, 2, 3 };
  Chk(!mwm::ShiftOf(tab, cols, mixed, &ex, &ez) && !mwm::ShiftOf(tab, cols, mixedZ, &ex, &ez), "slot extra: a rectangle over two slots is refused");
  ex = ez = 9;
  Chk(mwm::ShiftOf(NULL, cols, mixed, &ex, &ez) && ex == 0 && ez == 0, "slot extra: no table = 0");
  mwm::ShiftAdd(tab, cols, r, 256, 256); mwm::ShiftAdd(tab, cols, other, -256, 0);
  Chk(mwm::ShiftOf(tab, cols, r, &ex, &ez) && ex == 512 && ez == -256 && mwm::ShiftOf(tab, cols, other, &ex, &ez) && ex == -256 && ez == 0, "slot extra: steps add up, each slot its own");
  mwm::ShiftAdd(tab, cols, r, -512, 256); mwm::ShiftAdd(tab, cols, other, 256, 0);
  bool zero = true; for (int i = 0; i < 2 * cols * rows; i++) zero &= tab[i] == 0;
  Chk(zero, "slot extra: the steps back leave an empty table");
  mwm::Rect left = { 0, 1, 2, 3 }; mwm::ShiftAdd(tab, cols, left, 256, 256);
  Chk(mwm::ShiftAt(tab, cols, rows, 256 * cols + 5, 10, 0) == 0 && mwm::ShiftAt(tab, cols, rows, 256 * cols + 5, 10, 1) == 0 && mwm::ShiftAt(tab, cols, rows, 5, 256 + 10, 0) == 256,
      "site H: a centre one column past the grid does not read the next row's first cell");
  mwm::Rect one = { 0, 1, 1, 2 }, pair = { 0, 1, 2, 2 }; mwm::ShiftAdd(tab, cols, one, 0, 256);
  Chk(!mwm::ShiftOf(tab, cols, pair, &ex, &ez) && mwm::ShiftOf(tab, cols, one, &ex, &ez) && ex == 256 && ez == 512, "slot extra: two cells that differ on z only are not one slot");
}

static void ArmTests() {
  const mwm::Rect full = mwm::Full(16, 16), part = { 2, 2, 11, 11 }, past = { 8, 8, 17, 16 };
  Chk(mwm::ArmVerdict(1, full, 16, 16, NULL) == mwm::kArmed && mwm::ArmVerdict(108, full, 16, 16, NULL) == mwm::kArmed, "arm: the whole grid under any slot id is the single window's slide");
  Chk(mwm::ArmVerdict(1, part, 16, 16, NULL) == mwm::kPartial, "arm: part of the grid is refused until the table passes take the rectangle");
  Chk(mwm::ArmVerdict(0, full, 16, 16, NULL) == mwm::kBadSlot && mwm::ArmVerdict(-3, full, 16, 16, NULL) == mwm::kBadSlot, "arm: slot ids start at 1");
  Chk(mwm::ArmVerdict(1, full, 0, 0, NULL) == mwm::kNoGrid && mwm::ArmVerdict(1, full, 16, 0, NULL) == mwm::kNoGrid, "arm: no terrain grid, nothing armed");
  Chk(mwm::ArmVerdict(1, past, 16, 16, NULL) == mwm::kBadRect && mwm::ArmVerdict(1, full, 8, 8, NULL) == mwm::kBadRect, "arm: a rectangle outside the grid is refused");
  int tab[2 * 16 * 16]; memset(tab, 0, sizeof tab);
  const mwm::Rect half = { 0, 0, 8, 16 };
  mwm::ShiftAdd(tab, 16, half, 256, 0);
  Chk(mwm::ArmVerdict(1, full, 16, 16, tab) == mwm::kMixed && mwm::ArmVerdict(1, half, 16, 16, tab) == mwm::kPartial, "arm: a rectangle over two extras is two slots (told before the partial refusal)");
  mwm::ShiftAdd(tab, 16, half, -256, 0);
  Chk(mwm::ArmVerdict(1, full, 16, 16, tab) == mwm::kArmed, "arm: an empty table arms the whole grid");
}

static void WinTests() {
  const mwm::Rect east = { 8, 2, 16, 12 }, past = { 8, 0, 17, 16 }, low = { 2, 1, 4, 3 }; float v[4] = { -1.0f, -1.0f, -1.0f, -1.0f };
  Chk(mwm::SlotWin(east, 16, 16, 0.0f, 0.0f, 128, 128, v) && v[0] == 2048.0f && v[1] == 4096.0f && v[2] == 512.0f && v[3] == 3072.0f, "slot window: 256 m a cell from the grid's origin, x and z apart");
  Chk(mwm::SlotWin(mwm::Full(16, 16), 16, 16, 0.0f, 0.0f, 128, 128, v) && v[0] == 0.0f && v[1] == 4096.0f && v[2] == 0.0f && v[3] == 4096.0f, "slot window: the whole grid is the routing window (128 chunks of 32 m)");
  Chk(mwm::SlotWin(low, 16, 8, 0.0f, 0.0f, 128, 64, v) && v[0] == 512.0f && v[1] == 1024.0f && v[2] == 256.0f && v[3] == 768.0f && !mwm::SlotWin(low, 16, 8, 0.0f, 0.0f, 128, 128, v),
      "slot window: a grid that is not square is measured by its own rows");
  Chk(!mwm::SlotWin(east, 16, 16, 32.0f, 0.0f, 128, 128, v) && !mwm::SlotWin(east, 16, 16, 0.0f, -256.0f, 128, 128, v), "slot window: a routing origin that is not the cell grid's is refused (x, z)");
  Chk(!mwm::SlotWin(east, 16, 16, 0.0f, 0.0f, 64, 128, v) && !mwm::SlotWin(east, 16, 16, 0.0f, 0.0f, 128, 120, v) && !mwm::SlotWin(east, 16, 16, 0.0f, 0.0f, 256, 128, v),
      "slot window: a graph that is not 8 chunks a cell side is refused (too few on x, on z; 16 a side on x)");
  Chk(!mwm::SlotWin(past, 16, 16, 0.0f, 0.0f, 128, 128, v), "slot window: a rectangle outside the grid has no window");
}

static void SlideTests() {
  int zero[2 * 4 * 4], tab[2 * 4 * 4]; memset(zero, 0, sizeof zero); memset(tab, 0, sizeof tab);
  tab[2 * 15 + 1] = -256;
  Chk(!mwm::AnyExtra(NULL, 4, 4) && !mwm::AnyExtra(zero, 4, 4), "slide: no table, or every slot back home: no slot stands moved");
  Chk(mwm::AnyExtra(tab, 4, 4), "slide: the grid's last cell, moved on z only and to the north, is a moved slot");
  tab[2 * 15 + 1] = 0; tab[2 * 9] = 256;
  Chk(mwm::AnyExtra(tab, 4, 4) && !mwm::AnyExtra(tab, 4, 2), "slide: a cell moved on x only is a moved slot; a cell past the grid's rows is not read");
  Chk(mwm::WholeVerdict(false, NULL, 4, 4) == mwm::kGo && mwm::WholeVerdict(false, zero, 4, 4) == mwm::kGo, "slide: the whole window slides when no slot stands moved (no table, or a table of zeros)");
  Chk(mwm::WholeVerdict(false, tab, 4, 4) == mwm::kSlotMoved, "slide: the whole window is refused while a slot stands moved");
  Chk(mwm::WholeVerdict(true, tab, 4, 4) == mwm::kGo && mwm::WholeVerdict(true, NULL, 4, 4) == mwm::kGo, "slide: a slot's own slide is not refused by a moved slot");
  Chk(mwm::PartVerdict(true, false) == mwm::kNoTerrain && mwm::PartVerdict(true, true) == mwm::kGo, "slide: a slot slides alone only with R-8 active");
  Chk(mwm::PartVerdict(false, false) == mwm::kGo && mwm::PartVerdict(false, true) == mwm::kGo, "slide: the whole window slides with or without R-8, as before");
  // the guard: one slot steps at most the guard's width; the whole window any step
  Chk(mwm::StepVerdict(true, 256, 0) == mwm::kGo && mwm::StepVerdict(true, -256, 0) == mwm::kGo && mwm::StepVerdict(true, 0, 256) == mwm::kGo && mwm::StepVerdict(true, 0, -256) == mwm::kGo && mwm::StepVerdict(true, 0, 0) == mwm::kGo,
      "guard step: a slot steps one guard's width on either axis, either way");
  Chk(mwm::StepVerdict(true, 512, 0) == mwm::kStepOverGuard && mwm::StepVerdict(true, -512, 0) == mwm::kStepOverGuard, "guard step: two cells on x, either way, is further than the guard");
  Chk(mwm::StepVerdict(true, 0, 512) == mwm::kStepOverGuard && mwm::StepVerdict(true, 0, -512) == mwm::kStepOverGuard && mwm::StepVerdict(true, 256, -257) == mwm::kStepOverGuard, "guard step: the same on z, and one metre over");
  Chk(mwm::StepVerdict(false, 2048, -4096) == mwm::kGo && mwm::StepVerdict(false, -768, 512) == mwm::kGo, "guard step: the whole window steps as far as it is asked, as before");
  // a rectangle's extra, for the script half
  const mwm::Rect one = { 1, 2, 2, 3 }, mix = { 0, 2, 2, 3 }, past = { 3, 3, 5, 4 }, home = { 2, 0, 4, 2 };
  tab[2 * 9 + 1] = -512;
  Chk(mwm::ExtraOf(tab, 4, 4, one, 0) == 256 && mwm::ExtraOf(tab, 4, 4, one, 1) == -512 && mwm::ExtraOf(tab, 4, 4, home, 0) == 0 && mwm::ExtraOf(tab, 4, 4, home, 1) == 0, "extra: a slot's extra on x and on z; a slot at home has none");
  Chk(mwm::ExtraOf(tab, 4, 4, mix, 0) == mwm::kNoExtra && mwm::ExtraOf(tab, 4, 4, mix, 1) == mwm::kNoExtra && mwm::ExtraOf(tab, 4, 4, past, 0) == mwm::kNoExtra, "extra: a rectangle over two extras, or outside the grid, has none to tell");
  Chk(mwm::ExtraOf(NULL, 4, 4, one, 0) == 0 && mwm::ExtraOf(NULL, 4, 4, past, 1) == mwm::kNoExtra && mwm::kNoExtra != 0 && mwm::kNoExtra % 256 != 0, "extra: without a table every slot is at home; the refusal is no whole-cell number");
}

// ---- the world-lot tree step, on a fake tree in real memory (an x86 build: an address is 32 bits) ----
struct TN { unsigned vt, kind, parent, ch[4]; };   // an internal node as EA lays it out; a leaf keeps its entry list where the parent link is
static const unsigned kTnVt = 0x00C0FFEE, kTnList = 0xAAAA0001;
static TN g_tn[2048], g_tnCopy[2048]; static int g_tnN;
static unsigned TA(const void* p) { return (unsigned)(size_t)p; }
static TN* TP(unsigned a) { return (TN*)(size_t)a; }
static unsigned TRd(unsigned a) { return *(const unsigned*)(size_t)a; }
static TN* TNew(unsigned kind) {   // the other bits of the kind word are set: the plan must mask them
  TN* x = &g_tn[g_tnN++]; memset(x, 0, sizeof *x); x->vt = kind == 1 ? kTnVt : 0x1EAF; x->kind = kind | 0x4100; if (kind != 1) x->parent = kTnList; return x;
}
static int TK(int ti, int tj, int bit) { return (((tj >> bit) & 1) << 1) | ((ti >> bit) & 1); }
// puts x at depth-d cell (ti, tj) and makes the internal nodes above it
static void TPut(TN* root, int d, int ti, int tj, TN* x) {
  TN* p = root;
  for (int bit = d - 1; bit > 0; bit--) {
    const int k = TK(ti, tj, bit);
    if (!p->ch[k]) { TN* q = TNew(1); q->parent = TA(p); p->ch[k] = TA(q); }
    p = TP(p->ch[k]);
  }
  p->ch[TK(ti, tj, 0)] = TA(x);
  if ((x->kind & 3) == 1) x->parent = TA(p);
}
// the reference readers, written out again: the node above a depth-d cell, and the cell's subtree
static TN* TAbove(TN* root, int d, int ti, int tj) { TN* p = root; for (int bit = d - 1; p && bit > 0; bit--) p = (p->kind & 3) == 1 ? TP(p->ch[TK(ti, tj, bit)]) : NULL; return p; }
static unsigned TAt(TN* root, int d, int ti, int tj) { const TN* p = TAbove(root, d, ti, tj); return p && (p->kind & 3) == 1 ? p->ch[TK(ti, tj, 0)] : 0; }
static void TMap(TN* root, const mwm::TreeGeo& g, unsigned* m) { for (int tj = 0; tj < g.n; tj++) for (int ti = 0; ti < g.n; ti++) m[tj * g.n + ti] = TAt(root, g.d, ti, tj); }
// all values are compared before one is written, as UhApply does
static bool TWrite(const mwm::TreeWrite* w, int n, bool back) {
  for (int i = 0; i < n; i++) if (TRd(w[i].addr) != (back ? w[i].v1 : w[i].v0)) return false;
  for (int i = 0; i < n; i++) *(unsigned*)(size_t)w[i].addr = back ? w[i].v0 : w[i].v1;
  return true;
}
// After a step: each cell of `in` holds what stood (sx, sz) cells before it inside `in`, or nothing; every other cell
// is as before; an internal subtree root points at the node above it; no leaf's list was written.
static bool TMoved(TN* root, const mwm::TreeGeo& g, const unsigned* before) {
  bool ok = true;
  for (int tj = 0; tj < g.n; tj++) for (int ti = 0; ti < g.n; ti++) {
    const unsigned now = TAt(root, g.d, ti, tj); unsigned want = before[tj * g.n + ti];
    if (mwm::Has(g.in, ti, tj)) want = mwm::Has(g.in, ti - g.sx, tj - g.sz) ? before[(tj - g.sz) * g.n + ti - g.sx] : 0;
    ok &= now == want;
    if (now) ok &= (TP(now)->kind & 3) == 1 ? TP(now)->parent == TA(TAbove(root, g.d, ti, tj)) : TP(now)->parent == kTnList;
  }
  return ok;
}
// The apply half's maker: EA's fresh internal node, from the same array (so a made node lies after every node of the
// scene). g_tmkLeft: how many it still gives; g_tmkOdd: the next one already holds a child (1) or a parent link (2).
static int g_tmkLeft = 1 << 30, g_tmkOdd;
static unsigned TMk() { if (g_tmkLeft-- <= 0) return 0; TN* x = TNew(1); if (g_tmkOdd == 1) x->ch[2] = kTnList; if (g_tmkOdd == 2) x->parent = kTnList; return TA(x); }
static unsigned TNoMk() { return 0; }
static bool TFresh(const mwm::TreeLink& x) { const TN* q = TP(x.node); return q->vt == kTnVt && (q->kind & 3) == 1 && !q->parent && !q->ch[0] && !q->ch[1] && !q->ch[2] && !q->ch[3]; }
// every internal node above the 256 m level points at the node above it and has a child (an empty root is a tree of nothing)
static bool TSound(const TN* x, const TN* up, int depth, int d) {
  if (depth >= d || (x->kind & 3) != 1) return true;
  bool ok = x->parent == TA(up), any = false;
  for (int k = 0; k < 4; k++) if (x->ch[k]) { any = true; ok &= TSound(TP(x->ch[k]), x, depth + 1, d); }
  return ok && (any || !depth);
}
// 8 x 8 cells of 256 m, two slots of 4 x 8. West: leaf K (0, 0), internal B (1, 0) with a leaf of its own, leaf L
// (1, 1), leaf M (2, 1). East: internal E (4, 0), leaf F (6, 7).
static TN* TScene(TN** K, TN** B, TN** L, TN** M, TN** E, TN** F) {
  g_tnN = 0; TN* root = TNew(1);
  *K = TNew(0); *B = TNew(1); *L = TNew(0); *M = TNew(0); *E = TNew(1); *F = TNew(0);
  TPut(root, 3, 0, 0, *K); TPut(root, 3, 1, 0, *B); TPut(root, 3, 1, 1, *L); TPut(root, 3, 2, 1, *M); TPut(root, 3, 4, 0, *E); TPut(root, 3, 6, 7, *F);
  (*B)->ch[2] = TA(TNew(0)); (*E)->ch[1] = TA(TNew(0));
  return root;
}
// the test probe's census (TreeCount) and EA's fresh node (TreeFresh)
static void ProbeTests() {
  TN *K, *B, *L, *M, *E, *F; TN* root = TScene(&K, &B, &L, &M, &E, &F);
  auto one = [](TN* x) { x->kind = (x->kind & 0x00FFFFFF) | 0x01000000; };
  for (int i = 0; i < g_tnN; i++) one(&g_tn[i]);
  mwm::TreeCensus s; memset(&s, 0, sizeof s);
  mwm::TreeCount(TRd, TA(root), 0, kTnVt, 1000, 0, &s);
  // root; 3 nodes of 1024 m; 4 of 512 m (K, B and L share one); B and E; 4 leaves and the two under B and E
  Chk(s.inner == 10 && s.leaves == 6 && !s.count && !s.link && !s.bare && !s.odd && !s.cut, "census: a sound tree: every internal node counted once, count 1, linked to the node above, with a child");
  B->kind += 0x01000000; memset(&s, 0, sizeof s); mwm::TreeCount(TRd, TA(root), 0, kTnVt, 1000, 0, &s);
  Chk(s.count == 1 && s.inner == 10 && !s.link && !s.bare, "census: a node held twice is counted (its count byte, not the kind bits)");
  one(B); const unsigned up = B->parent; B->parent = TA(root); memset(&s, 0, sizeof s); mwm::TreeCount(TRd, TA(root), 0, kTnVt, 1000, 0, &s);
  Chk(s.link == 1 && !s.count && !s.bare, "census: a parent link that is not the node above");
  B->parent = up; const unsigned kid = E->ch[1]; E->ch[1] = 0; memset(&s, 0, sizeof s); mwm::TreeCount(TRd, TA(root), 0, kTnVt, 1000, 0, &s);
  Chk(s.bare == 1 && s.leaves == 5 && !s.link, "census: an internal node without a child");
  E->ch[1] = kid; E->vt = 0x0BAD; memset(&s, 0, sizeof s); mwm::TreeCount(TRd, TA(root), 0, kTnVt, 1000, 0, &s);
  Chk(s.odd == 1 && s.leaves == 5 && s.inner == 10 && !s.bare, "census: another vtable is counted and not walked");
  E->vt = kTnVt; memset(&s, 0, sizeof s); mwm::TreeCount(TRd, TA(root), 0, kTnVt, 5, 0, &s);
  Chk(s.cut == 1 && s.inner + s.leaves == 5, "census: the walk stops at its cap and says so");
  memset(&s, 0, sizeof s); mwm::TreeCount(TRd, 0, 0, kTnVt, 1000, 0, &s);
  Chk(!s.inner && !s.leaves && !s.cut, "census: a tree without a root");
  TN* n = TNew(1); n->kind = 0x01000001;
  Chk(mwm::TreeFresh(TRd, TA(n), kTnVt) && !mwm::TreeFresh(TRd, 0, kTnVt) && !mwm::TreeFresh(TRd, TA(n), 0x0BAD), "fresh: EA's node as its maker leaves it; no node; another vtable");
  n->kind = 0x02000001; const bool twice = mwm::TreeFresh(TRd, TA(n), kTnVt); n->kind = 0x01000101; const bool bits = mwm::TreeFresh(TRd, TA(n), kTnVt); n->kind = 0x01000001;
  n->parent = TA(root); const bool linked = mwm::TreeFresh(TRd, TA(n), kTnVt); n->parent = 0; n->ch[3] = TA(K); const bool child = mwm::TreeFresh(TRd, TA(n), kTnVt); n->ch[3] = 0;
  Chk(!twice && !bits && !linked && !child && mwm::TreeFresh(TRd, TA(n), kTnVt), "fresh: a count of 2, another bit below the count, a parent link or a child is not fresh");
}
static void TreeTests() {
  const mwm::Rect west = { 0, 0, 4, 8 }, east = { 4, 0, 8, 8 }, none = { 4, 0, 4, 8 }, neg = { -1, 0, 4, 8 };
  mwm::TreeGeo g, g2; static mwm::TreeWrite w[1200]; mwm::TreeStat s; int n = 0; static unsigned before[256];
  TN *K, *B, *L, *M, *E, *F, *root;
  static mwm::TreeLink made[128], dead[128]; mwm::TreeNodes nd = { made, dead, 128, 0, 0 };
  auto plan = [&](TN* r, const mwm::TreeGeo& geo, unsigned vt, int cap) { return mwm::TreePlan(TRd, TNoMk, TA(r), geo, vt, w, cap, &n, &s, NULL); };   // the dry plan
  auto full = [&](TN* r, const mwm::TreeGeo& geo) { return mwm::TreePlan(TRd, TMk, TA(r), geo, kTnVt, w, 1200, &n, &s, &nd); };   // with EA's maker
  // the scene's nodes are as before the step, and every made node is fresh again
  auto back = [&](int n0) { bool ok = !memcmp(g_tnCopy, g_tn, (size_t)n0 * sizeof(TN)); for (int i = 0; i < nd.nMade; i++) ok &= TFresh(made[i]); return ok; };
  // geometry
  Chk(mwm::TreeGeoOf(2048, 0, 0, west, 256, 0, &g) && g.d == 3 && g.n == 8 && g.sx == 1 && g.sz == 0 && g.in.i0 == 0 && g.in.j0 == 0 && g.in.i1 == 4 && g.in.j1 == 8
      && g.touch.i0 == 0 && g.touch.j0 == 0 && g.touch.i1 == 4 && g.touch.j1 == 8, "tree geo: a tree on the cell grid: the slot's cells are the tree's, none crosses the edge");
  Chk(mwm::TreeGeoOf(2048, -128, 64, east, 0, -512, &g2) && g2.sx == 0 && g2.sz == -2 && g2.in.i0 == 5 && g2.in.i1 == 8 && g2.in.j0 == 0 && g2.in.j1 == 7
      && g2.touch.i0 == 4 && g2.touch.i1 == 8 && g2.touch.j0 == 0 && g2.touch.j1 == 8, "tree geo: an offset lattice: whole cells inside, the crossing cells around them, clipped to the root");
  Chk(mwm::TreeGeoOf(4096, 0, 0, west, 0, 0, &g2) && g2.d == 4 && g2.n == 16 && mwm::TreeGeoOf(512, 0, 0, west, 0, 0, &g2) && g2.d == 1 && g2.in.i1 == 2 && g2.in.j1 == 2, "tree geo: the depth of the 256 m cells follows the root's side");
  Chk(mwm::TreeGeoOf(2048, 4096, 0, west, 256, 0, &g2) && g2.in.i0 == g2.in.i1 && g2.touch.i0 == g2.touch.i1, "tree geo: a slot beside the tree has no cell in it");
  Chk(!mwm::TreeGeoOf(256, 0, 0, west, 256, 0, &g2) && !mwm::TreeGeoOf(3000, 0, 0, west, 256, 0, &g2) && !mwm::TreeGeoOf(0, 0, 0, west, 256, 0, &g2), "tree geo: no level of 256 m cells with a parent above it");
  Chk(!mwm::TreeGeoOf(2048, 0, 0, west, 100, 0, &g2) && !mwm::TreeGeoOf(2048, 0, 0, west, 0, 384, &g2) && !mwm::TreeGeoOf(2048, 0, 0, none, 256, 0, &g2) && !mwm::TreeGeoOf(2048, 0, 0, neg, 256, 0, &g2),
      "tree geo: a step of part of a cell, an empty or negative rectangle");
  // the west slot one cell east: across two parents, the east slot untouched, and back
  root = TScene(&K, &B, &L, &M, &E, &F); TMap(root, g, before); memcpy(g_tnCopy, g_tn, sizeof g_tn);
  const TN* p00 = TAbove(root, 3, 0, 0); const TN* p10 = TAbove(root, 3, 2, 0);
  Chk(plan(root, g, kTnVt, 1200) == mwm::kTreeGo && n == 7 && s.moved == 4 && !s.high && !s.edge && !s.leaving && !s.make && !s.emptied, "tree plan: four subtrees move, six child slots and one parent link");
  Chk(!memcmp(g_tnCopy, g_tn, sizeof g_tn), "tree plan: planning writes nothing");
  Chk(TWrite(w, n, false) && TMoved(root, g, before) && TAt(root, 3, 2, 0) == TA(B) && B->parent == TA(p10) && p10 != p00 && TAt(root, 3, 4, 0) == TA(E) && TAt(root, 3, 6, 7) == TA(F) && TAt(root, 3, 0, 0) == 0,
      "tree step: each subtree of the slot stands one cell east, the internal one under its new parent; the other slot's subtrees stand");
  Chk(K->parent == kTnList && L->parent == kTnList && M->parent == kTnList && TP(B->ch[2])->parent == kTnList, "tree step: a leaf has no parent link: its entry list is not written");
  Chk(TWrite(w, n, true) && !memcmp(g_tnCopy, g_tn, sizeof g_tn), "tree step: the planned values written back restore every node");
  Chk(plan(root, g, kTnVt, 3) == mwm::kTreeFull && plan(root, g, 0, 1200) == mwm::kTreeGo && n == 7, "tree plan: a list too short is told; without a vtable to test the plan is the same");
  // the east slot alone
  Chk(mwm::TreeGeoOf(2048, 0, 0, east, 256, 0, &g2) && plan(root, g2, kTnVt, 1200) == mwm::kTreeGo && n == 4 && s.moved == 2 && TWrite(w, n, false) && TMoved(root, g2, before) && TAt(root, 3, 1, 0) == TA(B),
      "tree step: the east slot alone: its two subtrees move inside their parents, the west slot stands");
  // z, and a step of no cell
  root = TScene(&K, &B, &L, &M, &E, &F); TP(TA(TAbove(root, 3, 0, 0)))->ch[3] = 0;   // without L
  Chk(mwm::TreeGeoOf(2048, 0, 0, west, 0, 256, &g2) && plan(root, g2, kTnVt, 1200) == mwm::kTreeMake && s.make == 1, "tree plan: a step south puts M under a parent that does not exist");
  TP(TA(TAbove(root, 3, 2, 0)))->ch[2] = 0; TMap(root, g2, before);   // without M: K and B stay under their parent
  Chk(plan(root, g2, kTnVt, 1200) == mwm::kTreeGo && n == 4 && TWrite(w, n, false) && TMoved(root, g2, before) && TAt(root, 3, 1, 1) == TA(B), "tree step: one cell south inside one parent");
  root = TScene(&K, &B, &L, &M, &E, &F);
  Chk(mwm::TreeGeoOf(2048, 0, 0, west, 0, 0, &g2) && plan(root, g2, kTnVt, 1200) == mwm::kTreeGo && n == 0 && s.moved == 0, "tree plan: a step of no cell plans nothing");
  // refusals
  Chk(mwm::TreeGeoOf(2048, 0, 0, west, 512, 0, &g2) && plan(root, g2, kTnVt, 1200) == mwm::kTreeLeaving && s.leaving == 1, "tree plan: a subtree that would leave the slot is refused (M, two cells east)");
  Chk(mwm::TreeGeoOf(2048, 0, 0, west, -256, 0, &g2) && plan(root, g2, kTnVt, 1200) == mwm::kTreeLeaving && s.leaving == 1, "tree plan: the same to the west (K)");
  Chk(mwm::TreeGeoOf(2048, -128, 0, west, 256, 0, &g2) && plan(root, g2, kTnVt, 1200) == mwm::kTreeEdge && s.edge == 2, "tree plan: an offset lattice: subtrees in the cells across the slot's edges are refused (K west, E east)");
  TP(TA(TAbove(root, 3, 0, 0)))->ch[0] = 0;   // without K
  Chk(plan(root, g, kTnVt, 1200) == mwm::kTreeEmptied && s.emptied == 1 && !s.make, "tree plan: a parent left with four empty children is refused");
  root = TScene(&K, &B, &L, &M, &E, &F); TAbove(root, 2, 1, 0)->ch[1] = 0;   // the parent of cells 2..3 x 0..1 is gone (with M)
  Chk(plan(root, g, kTnVt, 1200) == mwm::kTreeMake && s.make == 1 && !s.emptied, "tree plan: a subtree under a parent that does not exist is refused");
  root = TScene(&K, &B, &L, &M, &E, &F); root->ch[0] = TA(TNew(0));
  Chk(plan(root, g, kTnVt, 1200) == mwm::kTreeHigh && s.high == 16 && plan(root, g2, kTnVt, 1200) == mwm::kTreeHigh, "tree plan: a leaf above the 256 m level (16 cells of the slot under it) is refused, before an occupied edge");
  root = TScene(&K, &B, &L, &M, &E, &F); B->parent = TA(root);
  Chk(plan(root, g, kTnVt, 1200) == mwm::kTreeShape, "tree plan: a subtree root whose parent link is not the node above it: another layout, refused");
  root = TScene(&K, &B, &L, &M, &E, &F); TAbove(root, 3, 2, 0)->kind = 2;
  const int kind2 = plan(root, g, kTnVt, 1200);
  root = TScene(&K, &B, &L, &M, &E, &F); TAbove(root, 3, 2, 0)->vt = 0x1234;
  Chk(kind2 == mwm::kTreeShape && plan(root, g, kTnVt, 1200) == mwm::kTreeShape && plan(root, g, 0, 1200) == mwm::kTreeGo, "tree plan: a node of an unknown kind, an internal node of another vtable");
  // ---- the apply half: parents made, parents taken out ----
  // one cell south, without L: M goes under a parent that is made; the parent it leaves is taken out
  root = TScene(&K, &B, &L, &M, &E, &F); TP(TA(TAbove(root, 3, 0, 0)))->ch[3] = 0;
  Chk(mwm::TreeGeoOf(2048, 0, 0, west, 0, 256, &g2) && plan(root, g2, kTnVt, 1200) == mwm::kTreeMake && s.make == 1 && s.emptied == 1, "tree dry plan: one parent to make and one left empty are counted, the first refuses");
  { TMap(root, g2, before); memcpy(g_tnCopy, g_tn, sizeof g_tn); const int n0 = g_tnN; TN* const q0 = TAbove(root, 2, 0, 0); TN* const pm = TAbove(root, 3, 2, 1);
    const int v = full(root, g2);
    Chk(v == mwm::kTreeGo && nd.nMade == 1 && nd.nDead == 1 && !s.make && !s.emptied && n == 10 && !memcmp(g_tnCopy, g_tn, (size_t)n0 * sizeof(TN)) && TFresh(made[0]), "tree plan with EA's maker: one node made, one taken out, ten values; nothing written, the made node not yet linked");
    Chk(made[0].slot == TA(&q0->ch[3]) && dead[0].node == TA(pm) && dead[0].slot == TA(&q0->ch[1]), "tree plan: the made node's slot and the emptied parent's slot are the two children of the node above");
    Chk(TWrite(w, n, false) && TMoved(root, g2, before) && TSound(root, NULL, 0, 3) && TAbove(root, 3, 2, 2) == TP(made[0].node) && TP(made[0].node)->parent == TA(q0) && TP(made[0].node)->ch[0] == TA(M),
        "tree step: M stands under the made parent, which points at the node above it; no internal node is left without a child");
    Chk(!q0->ch[1] && !pm->parent && !pm->ch[0] && !pm->ch[1] && !pm->ch[2] && !pm->ch[3], "tree step: the emptied parent is out of the tree: no slot holds it, it has no parent link and no child");
    Chk(TWrite(w, n, true) && back(n0) && TAbove(root, 3, 2, 1) == pm, "tree step: written back, every node of the scene is as before and the made node is fresh again"); }
  // two subtrees into a quadrant of 1024 m that does not exist: its node is made once, with a parent under it for each
  { g_tnN = 0; root = TNew(1); TN *x1 = TNew(0), *x2 = TNew(1); TPut(root, 3, 0, 3, x1); TPut(root, 3, 2, 3, x2); TPut(root, 3, 5, 5, TNew(0));
    TMap(root, g2, before); memcpy(g_tnCopy, g_tn, sizeof g_tn); const int n0 = g_tnN; TN* const q0 = TAbove(root, 2, 0, 0);
    const int v = full(root, g2);
    Chk(v == mwm::kTreeGo && nd.nMade == 3 && nd.nDead == 3 && made[0].slot == TA(&root->ch[2]) && made[1].slot == TA(&TP(made[0].node)->ch[0]) && made[2].slot == TA(&TP(made[0].node)->ch[1]),
        "tree plan: a missing node of 1024 m is made once, the two parents under it after it");
    Chk(dead[2].node == TA(q0) && dead[2].slot == TA(&root->ch[0]), "tree plan: the node above two emptied parents is taken out after them");
    Chk(TWrite(w, n, false) && TMoved(root, g2, before) && TSound(root, NULL, 0, 3) && !root->ch[0] && TAt(root, 3, 0, 4) == TA(x1) && TAt(root, 3, 2, 4) == TA(x2) && x2->parent == TA(TAbove(root, 3, 2, 4)) && TAt(root, 3, 5, 5),
        "tree step: both stand one cell south under made nodes; the emptied quadrant is gone; the other slot's subtree stands");
    Chk(TWrite(w, n, true) && back(n0), "tree step: written back"); }
  // a node that gets a made child is not taken out; an empty node the step does not touch stands
  { g_tnN = 0; root = TNew(1); TN* x1 = TNew(0); TPut(root, 3, 0, 0, x1); TN* const q0 = TAbove(root, 2, 0, 0); TN* const idle = TNew(1); idle->parent = TA(q0); q0->ch[2] = TA(idle);
    memcpy(g_tnCopy, g_tn, sizeof g_tn); const int n0 = g_tnN;
    Chk(mwm::TreeGeoOf(2048, 0, 0, west, 512, 0, &g2) && full(root, g2) == mwm::kTreeGo && nd.nMade == 1 && nd.nDead == 1 && TWrite(w, n, false) && TAt(root, 3, 2, 0) == TA(x1) && root->ch[0] == TA(q0) && q0->ch[2] == TA(idle) && idle->parent == TA(q0),
        "tree step: two cells east inside one node of 1024 m: it loses a parent and gets a made one, and stands; an empty node the step did not touch stands");
    Chk(TWrite(w, n, true) && back(n0), "tree step: written back"); }
  // EA's maker gives none, or a node that is not fresh
  root = TScene(&K, &B, &L, &M, &E, &F); TAbove(root, 2, 1, 0)->ch[1] = 0; memcpy(g_tnCopy, g_tn, sizeof g_tn);
  { const int n0 = g_tnN; g_tmkLeft = 0; const int noNode = full(root, g); const int made0 = nd.nMade; g_tmkLeft = 1 << 30;
    g_tmkOdd = 2; const int odd2 = full(root, g); g_tmkOdd = 1; const int odd = full(root, g); g_tmkOdd = 0;
    Chk(noNode == mwm::kTreeMake && made0 == 0 && odd2 == mwm::kTreeShape && odd == mwm::kTreeShape && nd.nMade == 1 && !memcmp(g_tnCopy, g_tn, (size_t)n0 * sizeof(TN)), "tree plan: no node to be had refuses as a parent to make; a node that is not EA's fresh one is another layout, and is listed to be given back"); }
  root = TScene(&K, &B, &L, &M, &E, &F); TAbove(root, 2, 1, 0)->ch[1] = 0; nd.cap = 0;
  Chk(full(root, g) == mwm::kTreeMake && nd.nMade == 0, "tree plan: a node list too short makes no node");
  nd.cap = 128; root = TScene(&K, &B, &L, &M, &E, &F); TP(TA(TAbove(root, 3, 0, 0)))->ch[0] = 0; nd.cap = 0;
  Chk(full(root, g) == mwm::kTreeEmptied && s.emptied == 1 && nd.nDead == 0, "tree plan: an emptied parent that cannot be listed refuses");
  nd.cap = 128; TAbove(root, 3, 0, 0)->parent = TA(root);
  Chk(full(root, g) == mwm::kTreeShape, "tree plan: an emptied parent whose parent link is not the node above it: another layout");
  root = TScene(&K, &B, &L, &M, &E, &F); { const int n0 = g_tnN;   // K goes under a parent to make, M leaves the slot
  Chk(mwm::TreeGeoOf(2048, 0, 0, west, 512, 512, &g2) && full(root, g2) == mwm::kTreeLeaving && s.make >= 1 && g_tnN == n0 && nd.nMade == 0, "tree plan: a step refused for a leaving subtree makes no node"); }
  // random trees: every plan that goes moves exactly the slot's subtrees and comes back
  int go = 0, bad = 0, refused[8] = { 0 }, nMade = 0, nDead = 0;   // go: plans that go and move something
  for (int run = 0; run < 400; run++) {
    const int d = 2 + Rnd(3), nn = 1 << d; mwm::Rect r; r.i0 = Rnd(nn - 1); r.i1 = r.i0 + 1 + Rnd(nn - r.i0); r.j0 = Rnd(nn - 1); r.j1 = r.j0 + 1 + Rnd(nn - r.j0);
    // one draw a declarator: two draws in one expression or one argument list have no fixed order, and the trees changed with the compiler's choice
    const int ox = Rnd(17) - 8, onx = Rnd(3) != 0, oz = Rnd(17) - 8, onz = Rnd(3) != 0, mnx = 32 * ox * onx, mnz = 32 * oz * onz, stx = Rnd(3) - 1, stz = Rnd(3) - 1;
    if (!mwm::TreeGeoOf(256 << d, mnx, mnz, r, 256 * stx, 256 * stz, &g2)) { bad++; continue; }
    g_tnN = 0; root = TNew(1);
    for (int tj = 0; tj < nn; tj++) for (int ti = 0; ti < nn; ti++) {
      const bool in = mwm::Has(g2.in, ti, tj);
      if ((mwm::Has(g2.touch, ti, tj) && !in) || (in && !mwm::Has(g2.in, ti + g2.sx, tj + g2.sz)) || Rnd(8) == 0) continue;
      TN* x = TNew((unsigned)Rnd(2)); if ((x->kind & 3) == 1) x->ch[Rnd(4)] = TA(TNew(0));
      TPut(root, d, ti, tj, x);
    }
    TMap(root, g2, before); memcpy(g_tnCopy, g_tn, sizeof g_tn);
    const int n0 = g_tnN, dry = plan(root, g2, kTnVt, 1200), moved = s.moved, need = s.make, empt = s.emptied; refused[dry]++;
    if (dry != mwm::kTreeGo && dry != mwm::kTreeMake && dry != mwm::kTreeEmptied) continue;
    // the dry plan's moves are a part of the whole step's (it plans none under a parent that is missing)
    if (full(root, g2) != mwm::kTreeGo || s.moved < moved || (need > 0) != (nd.nMade > 0) || nd.nMade < need || (empt > 0) != (nd.nDead > 0) || nd.nDead < empt) { bad++; continue; }
    if (dry == mwm::kTreeGo && (nd.nMade || nd.nDead)) bad++;
    go += s.moved > 0; nMade += nd.nMade; nDead += nd.nDead;
    for (int i = 0; i < nd.nMade; i++) if (!TFresh(made[i])) bad++;
    if (memcmp(g_tnCopy, g_tn, (size_t)n0 * sizeof(TN)) || !TWrite(w, n, false) || !TMoved(root, g2, before) || !TSound(root, NULL, 0, d)) { bad++; continue; }
    for (int i = 0; i < nd.nDead; i++) { const TN* q = TP(dead[i].node); if (q->parent || q->ch[0] || q->ch[1] || q->ch[2] || q->ch[3] || TRd(dead[i].slot)) bad++; }
    for (int i = 0; i < nd.nMade; i++) if (TRd(made[i].slot) != made[i].node) bad++;
    if (!TWrite(w, n, true) || !back(n0)) bad++;
  }
  Chk(!bad && go >= 150 && refused[mwm::kTreeMake] + refused[mwm::kTreeEmptied] >= 60 && nMade >= 60 && nDead >= 20 && !refused[mwm::kTreeShape] && !refused[mwm::kTreeHigh] && !refused[mwm::kTreeEdge] && !refused[mwm::kTreeLeaving] && !refused[mwm::kTreeFull],
      "tree step: 400 random trees and slots: every step goes with EA's maker, moves the slot's subtrees only, leaves no internal node without a child, and comes back; the dry plan refuses the ones that need a node made or taken out");
  if (bad || go < 150 || getenv("MWMASK_VERBOSE")) printf("  tree random: go %d, bad %d, dry make %d, dry emptied %d, nodes made %d, taken out %d\n", go, bad, refused[mwm::kTreeMake], refused[mwm::kTreeEmptied], nMade, nDead);
}

int main() {
  RotTests();
  StripTests();
  ShiftTests();
  ArmTests();
  WinTests();
  SlideTests();
  TreeTests();
  ProbeTests();
  printf("mwmask self-check: %s (%d checks, %d failed)\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
