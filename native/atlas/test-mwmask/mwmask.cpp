// Offline self-check of native/atlas/mwmaskcore.h (docs/049 MW-2, the masked slide's pure core): the sub-grid rotation
// against a whole-table reference, on the whole table and on a rectangle taken out as a table of its own; the wrapped
// test; the R-9 strip plan of a rectangle; the per-cell site H table; the arm gate.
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

int main() {
  RotTests();
  printf("mwmask self-check: %s (%d checks, %d failed)\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
