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

// ---- R-9 strip plan of a rectangle (blocker 1) ----
// A one-way step of (dx, dz) metres (whole cells) inside cell rectangle r: the cells whose content wrapped in are the
// entered strip, each rebuilt from its place's source. The fields are R9Cell's first nine (rebase-strip.inl R9Plan; on
// the whole grid the plans are equal): slot index and place (x, z), the source (sx, sz) = place - (shift + step) with
// shift the metres the rectangle's content stood shifted before the step, and for the rollback the cell that wrapped
// in: its place after the step's add (ox, oz) and its source (osx, osz).
// Bounds: (x, z) always lies in r, so inside the grid: EA's builders are asked by (x, z) only (they test the grid
// unsigned and return outside it). (ox, oz) lies one step outside r and is written to the cell's fields only.
// Returns the number of cells; -1 more than cap; -2 r not inside the grid, or a step that is not whole cells.
struct Cell { int slot, x, z, sx, sz, ox, oz, osx, osz; };
inline int StripPlan(int cols, int rows, const Rect& r, int dx, int dz, const int shift[2], Cell* out, int cap) {
  if (!Valid(r, cols, rows) || dx % 256 || dz % 256) return -2;
  const int sx = dx / 256, sz = dz / 256, W = r.i1 - r.i0, H = r.j1 - r.j0; int n = 0;
  for (int j = r.j0; j < r.j1; j++) for (int i = r.i0; i < r.i1; i++) {
    const int fi = i - sx, fj = j - sz;
    if (Has(r, fi, fj)) continue;
    if (n >= cap) return -1;
    Cell& e = out[n++];
    e.slot = j * cols + i; e.x = 256 * i; e.z = 256 * j;
    e.sx = e.x - (shift[0] + dx); e.sz = e.z - (shift[1] + dz);
    const int wi = r.i0 + Mod(fi - r.i0, W), wj = r.j0 + Mod(fj - r.j0, H);   // the cell that wraps in
    e.ox = 256 * wi + dx; e.oz = 256 * wj + dz;
    e.osx = 256 * wi - shift[0]; e.osz = 256 * wj - shift[1];
  }
  return n;
}
// (x, z) metres stands in r and its cell's content leaves r with the step: the leaving strip (lots there refuse or
// page out first). On the whole grid: R9InLeaving.
inline bool InLeaving(const Rect& r, int dx, int dz, int x, int z) {
  if (x < 0 || z < 0) return false;
  const int i = x / 256, j = z / 256;
  return Has(r, i, j) && !Has(r, i + dx / 256, j + dz / 256);
}

// ---- site H per cell (blocker 4) ----
// R-8's site H subtracts one terrain shift for every cell. Once a slot slides alone, the content of its cells stands
// shifted by the whole grid's shift plus an extra of that slot. tab: 2 ints per cell (extra x, extra z, metres), row
// by row; NULL until a slot first moves alone, so a single window never reads it and site H is as before.
// (x, z): a point of the cell in metres (site H has the cell's centre). 0 without a table or outside the grid.
inline int ShiftAt(const int* tab, int cols, int rows, int x, int z, int axis) {
  if (!tab || x < 0 || z < 0) return 0;
  const int i = x >> 8, j = z >> 8;
  return i < cols && j < rows ? tab[2 * (j * cols + i) + axis] : 0;
}
// a masked step of (dx, dz) metres: every cell of the slot's rectangle, and only those
inline void ShiftAdd(int* tab, int cols, const Rect& r, int dx, int dz) {
  for (int j = r.j0; j < r.j1; j++) for (int i = r.i0; i < r.i1; i++) { tab[2 * (j * cols + i)] += dx; tab[2 * (j * cols + i) + 1] += dz; }
}
// One slot, one extra: true and (*ex, *ez) when every cell of r holds the same extra. A rectangle that mixes two is
// not one slot (the strip plan's shift would be wrong for part of it): the gate refuses it.
inline bool ShiftOf(const int* tab, int cols, const Rect& r, int* ex, int* ez) {
  *ex = *ez = 0;
  if (!tab) return true;
  *ex = tab[2 * (r.j0 * cols + r.i0)]; *ez = tab[2 * (r.j0 * cols + r.i0) + 1];
  for (int j = r.j0; j < r.j1; j++) for (int i = r.i0; i < r.i1; i++) if (tab[2 * (j * cols + i)] != *ex || tab[2 * (j * cols + i) + 1] != *ez) return false;
  return true;
}

// ---- the slot's window (Session, RebaseNative.Window) ----
// A slot's cells in metres (out: x0, x1, z0, z1): the window the item passes and the script half test in place of the
// whole one. The terrain cells are counted from 0 (the strip plan's places are 256 x the cell index), so the routing
// graph, w x h chunks of 32 m from (ox, oz), has to be the cell grid: 8 chunks a cell side from 0. False: it is not,
// or r is not inside the grid; then no slot can slide alone.
enum { kGo = 0, kNotCellGrid = -96, kSlotMoved = -97, kNoTerrain = -98 };   // the slide's results for its own refusals (Session)
inline bool SlotWin(const Rect& r, int cols, int rows, float ox, float oz, int w, int h, float out[4]) {
  if (!Valid(r, cols, rows) || ox != 0.0f || oz != 0.0f || w != 8 * cols || h != 8 * rows) return false;
  out[0] = 256.0f * r.i0; out[1] = 256.0f * r.i1; out[2] = 256.0f * r.j0; out[3] = 256.0f * r.j1;
  return true;
}

// ---- the slide's refusals while slots stand apart (Session) ----
// Does any cell stand shifted alone? A slot that slid back home has extra 0 again and does not count.
inline bool AnyExtra(const int* tab, int cols, int rows) {
  if (!tab) return false;
  for (int k = 0; k < 2 * cols * rows; k++) if (tab[k]) return true;
  return false;
}
// part: a mask for part of the grid is armed, so one slot slides alone.
// kSlotMoved: the whole window is asked to slide (no mask, or the whole grid armed) while a slot stands moved. The
// strip plan and the seam would use the window's one frame for cells of two.
inline int WholeVerdict(bool part, const int* tab, int cols, int rows) { return !part && AnyExtra(tab, cols, rows) ? kSlotMoved : kGo; }
// kNoTerrain: one slot is asked to slide alone and the terrain tables do not move with the step (r8: R-8 is active,
// that is TerrainSlide on and a step of whole cells). A slot's step is kept in the site H table, and only the table
// step of pass T writes it: without it the slot's frame would stand while its items moved.
inline int PartVerdict(bool part, bool r8) { return part && !r8 ? kNoTerrain : kGo; }

// ---- the mask: the rectangle argument of the slide (blocker 2) ----
// May the slides that follow be limited to slot `slot` with cell rectangle r? tab: the site H table (NULL = none).
// kPartial is the state of the build, not of the design: the passes that work on whole tables do not take a rectangle
// yet, so only the whole grid is armed, and that is the single window's own slide.
enum { kArmed = 1, kBadSlot = -91, kNoGrid = -92, kBadRect = -93, kMixed = -94, kPartial = -95 };
inline int ArmVerdict(int slot, const Rect& r, int cols, int rows, const int* tab) {
  if (slot < 1) return kBadSlot;
  if (cols <= 0 || rows <= 0) return kNoGrid;
  if (!Valid(r, cols, rows)) return kBadRect;
  int ex, ez;
  if (!ShiftOf(tab, cols, r, &ex, &ez)) return kMixed;
  if (!IsFull(r, cols, rows)) return kPartial;
  return kArmed;
}

}   // namespace mwm
