// Multi-window MW-2, the masked slide's pure core (docs/049 §6.1; docs/handoff/mw2-mask-1204.md). No EA address, no
// Windows call: the arithmetic a slide needs to work on one slot's rectangle of terrain cells instead of the whole
// grid. Tested offline with mutants (native/atlas/test-mwmask, tools/selftest/mwmask/run.ts) and, inside atlas.asi,
// against the whole-world slide's own functions on a full rectangle and on a rectangle taken out as a world of its
// own (rebase-mask.inl, SelfCheckMask).
//
// One rectangle type for every pass. A slot is a rectangle of 256 m terrain cells; each table of the slide has a whole
// number of elements per cell side (Scale): 1 terrain cell and descriptor, 8 routing chunks of 32 m, 16 blend tiles of
// 16 m, 64 blocks of 4 m (type map, G cells).
#pragma once
#include <string.h>

namespace mwm {

struct Rect { int i0, j0, i1, j1; };   // half open: [i0, i1) x [j0, j1)
inline Rect Full(int cols, int rows) { Rect r = { 0, 0, cols, rows }; return r; }
inline Rect Scale(const Rect& r, int k) { Rect e = { r.i0 * k, r.j0 * k, r.i1 * k, r.j1 * k }; return e; }
inline bool Valid(const Rect& r, int cols, int rows) { return r.i0 >= 0 && r.j0 >= 0 && r.i0 < r.i1 && r.j0 < r.j1 && r.i1 <= cols && r.j1 <= rows; }
inline bool IsFull(const Rect& r, int cols, int rows) { return r.i0 == 0 && r.j0 == 0 && r.i1 == cols && r.j1 == rows; }
inline bool Has(const Rect& r, int i, int j) { return i >= r.i0 && i < r.i1 && j >= r.j0 && j < r.j1; }
inline int Mod(int a, int n) { return ((a % n) + n) % n; }

// ---- sub-grid rotation (blocker 3) ----
// The elements of rectangle e of a table (w elements per row, esz bytes each) rotate by (sx, sz) elements inside e;
// nothing outside e is read or written. tmp holds at least the rectangle. On the whole table this is the slide's
// Rotate / TtRot; the inverse is the same call with (-sx, -sz). The caller has checked e against the table (Valid).
inline void RotSub(void* t, void* tmp, int esz, int w, const Rect& e, int sx, int sz) {
  const int W = e.i1 - e.i0, H = e.j1 - e.j0;
  if (!t || !tmp || W <= 0 || H <= 0) return;
  const int ax = Mod(sx, W), az = Mod(sz, H);
  if (!ax && !az) return;
  unsigned char* b = (unsigned char*)t; unsigned char* c = (unsigned char*)tmp;
  for (int z = 0; z < H; z++) memcpy(c + (size_t)z * W * esz, b + ((size_t)(e.j0 + z) * w + e.i0) * esz, (size_t)W * esz);
  for (int z = 0; z < H; z++) for (int x = 0; x < W; x++)
    memcpy(b + ((size_t)(e.j0 + (z + az) % H) * w + e.i0 + (x + ax) % W) * esz, c + ((size_t)z * W + x) * esz, esz);
}
// After RotSub by (dcx, dcz): element (x, z) of e holds content that wrapped around (its source lies across e's edge).
// A one-way slide clears or rebuilds exactly these (the entered strip). On the whole table: the slide's Wrapped.
inline bool Wrapped(const Rect& e, int x, int z, int dcx, int dcz) { return Has(e, x, z) && !Has(e, x - dcx, z - dcz); }

}   // namespace mwm
