// Offline self-check of native/atlas/mwmaskcore.h (docs/049 MW-2, the masked slide's pure core): the sub-grid rotation
// against a whole-table reference, on the whole table and on a rectangle taken out as a table of its own; the wrapped
// test; the R-9 strip plan of a rectangle; the per-cell site H table; the arm gate; the slot's window; the slide's two refusals.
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
}

int main() {
  RotTests();
  StripTests();
  ShiftTests();
  ArmTests();
  WinTests();
  SlideTests();
  printf("mwmask self-check: %s (%d checks, %d failed)\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
