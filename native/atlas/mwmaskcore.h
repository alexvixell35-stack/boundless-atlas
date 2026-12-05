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
// The guard (docs/049 §3.2): between two slots lie at least kGuardCells empty cells; whoever arms a slot keeps them
// (the script half's slot table, MwArmCore). A slot's step leans on it: undoing a step, a key that left the
// rectangle's index range comes back from one step outside it (MkKeyIn), and the horizon sea tiles are rebuilt one
// step out. kStepOverGuard: one slot is asked to step further than the guard is wide, where another slot may stand.
// The whole window has no neighbour and steps as far as it is asked.
enum { kGuardCells = 1, kStepOverGuard = -89 };
inline int StepVerdict(bool part, int dx, int dz) {
  const int g = 256 * kGuardCells;
  return part && (dx > g || dx < -g || dz > g || dz < -g) ? kStepOverGuard : kGo;
}
// The extra shift (metres) the cells of r stand at, on one axis: what the script half asks for a slot's frame and
// the sidecar's `off`. kNoExtra (no whole-cell number): r is not inside the grid, or its cells hold more than one
// extra (not one slot).
enum { kNoExtra = 0x7FFFFFFF };
inline int ExtraOf(const int* tab, int cols, int rows, const Rect& r, int axis) {
  int e[2];
  return Valid(r, cols, rows) && ShiftOf(tab, cols, r, &e[0], &e[1]) ? e[axis != 0] : kNoExtra;
}

// ---- the world-lot routing tree: one slot's step (docs/049 §6.1) ----
// EA's lot quadtree keeps no coordinate in a node: a cell is its path from the root. The root square starts at the
// tree's min (mnx, mnz; whole metres) and has a side of s0 = 2^(levels - 1) metres, so the cells of 256 m are the
// depth d = log2(s0 / 256), n = 2^d a side, and a slot's step of whole cells moves each depth-d subtree of the slot
// by (sx, sz) cells. in: the tree cells wholly inside the slot; they move. touch: the tree cells that reach into the
// slot. The two differ where the tree's lattice is offset from the cell grid (min not a multiple of 256): the cells
// in between cross the slot's edge, hold only guard, and must be empty.
struct TreeGeo { int d, n, sx, sz; Rect in, touch; };
inline int FloorDiv(int a, int b) { return a >= 0 ? a / b : -((b - 1 - a) / b); }
// False: the tree has no level of 256 m cells with a parent above it (s0 is not 256 x 2^d, d >= 1), r is no
// rectangle of cells counted from 0, or the step is not whole cells.
inline bool TreeGeoOf(int s0, int mnx, int mnz, const Rect& r, int dx, int dz, TreeGeo* g) {
  int d = 1; while (d < 20 && (256 << d) < s0) d++;
  if ((256 << d) != s0 || r.i0 < 0 || r.j0 < 0 || r.i0 >= r.i1 || r.j0 >= r.j1 || dx % 256 || dz % 256) return false;
  const int n = 1 << d;
  g->d = d; g->n = n; g->sx = dx / 256; g->sz = dz / 256;
  // tree cell t covers [min + 256 t, min + 256 (t + 1)); the slot covers [256 i0, 256 i1)
  const int lo[2] = { 256 * r.i0 - mnx, 256 * r.j0 - mnz }, hi[2] = { 256 * r.i1 - mnx, 256 * r.j1 - mnz }; int v[8];
  for (int a = 0; a < 2; a++) {
    v[a] = -FloorDiv(-lo[a], 256); v[2 + a] = FloorDiv(hi[a], 256);       // in: from the ceiling of the low edge to the floor of the high edge
    v[4 + a] = FloorDiv(lo[a], 256); v[6 + a] = -FloorDiv(-hi[a], 256);   // touch: from the floor to the ceiling
  }
  for (int k = 0; k < 8; k++) v[k] = v[k] < 0 ? 0 : v[k] > n ? n : v[k];
  const Rect in = { v[0], v[1], v[2] < v[0] ? v[0] : v[2], v[3] < v[1] ? v[1] : v[3] }, touch = { v[4], v[5], v[6], v[7] };
  g->in = in; g->touch = touch;
  return true;
}
// Node layout (docs/022 §8.7.8 item 1; s3 docs/98 §3.1): +4 bits 0-1 the kind (0 leaf, 1 internal). Internal: its
// parent at +8, its children at +0xC + 4k, child k at cell offset (k & 1, k >> 1); 0 is empty space. Leaf: its entry
// list starts at +8, so a leaf has no parent link. rd(addr): one 32-bit read. vt: the vtable an internal node
// carries (0: not tested).
enum { kTreeGo = 0, kTreeShape, kTreeHigh, kTreeEdge, kTreeLeaving, kTreeMake, kTreeEmptied, kTreeFull };
struct TreeWrite { unsigned addr, v0, v1; };   // one planned value: as it is, and after the step
struct TreeStat { int moved, high, edge, leaving, make, emptied; };
// A node the step puts into the tree (made) or takes out of it (dead), and the child slot that holds it.
struct TreeLink { unsigned node, slot; };
struct TreeNodes { TreeLink* made; TreeLink* dead; int cap, nMade, nDead; };
inline int TreeSlot(int ti, int tj, int bit) { return (((tj >> bit) & 1) << 1) | ((ti >> bit) & 1); }
// The depth d - 1 node above cell (ti, tj). 0 with *st 0: none, the cell lies in empty space. *st 1: the path ends in
// a leaf above depth d, an entry that covers a whole cell of 512 m or more (the step cannot move part of it). *st 2:
// a node of another shape.
template <class Rd> unsigned TreeParent(Rd rd, unsigned root, int d, int ti, int tj, unsigned vt, int* st) {
  unsigned node = root; *st = 0;
  for (int bit = d - 1; node; bit--) {
    const unsigned kind = rd(node + 4) & 3;
    if (kind != 1 || (vt && rd(node) != vt)) { *st = kind == 0 ? 1 : 2; return 0; }
    if (bit == 0) return node;
    node = rd(node + 0xC + 4 * TreeSlot(ti, tj, bit));
  }
  return 0;
}
// The step's values for one tree: child slots of the depth d - 1 parents, and the parent link of each moved subtree
// root that is an internal node. kTreeGo: out[0 .. *nOut) is the whole step, to be written all or not at all (every
// v0 is the value read here). Else the first refusal that applies; s counts each kind:
//   kTreeHigh     cells of the slot under a leaf above depth d (high)
//   kTreeEdge     cells across the slot's edge that hold a subtree (edge)
//   kTreeLeaving  cells that hold a subtree whose place after the step is not the slot's (leaving)
//   kTreeMake     parents that do not exist and get a subtree, and were not made (make)
//   kTreeEmptied  parents left with four empty children, and not taken out (emptied)
// Nothing outside `in` is planned, and no subtree of another slot is read as a source.
// nd NULL (the dry plan): no node is made or taken out, so every parent of those two kinds is counted and refuses.
// nd given (the apply half; EA's rules as read in TS3W 1.67, handoff §16): mk() gives EA's fresh internal node (kind
// 1, no parent, no child; 0 = none to be had) for each missing node on the way down to a parent, and its two links
// are planned values like every other (the slot above it 0 -> node, its parent link 0 -> the node above). EA keeps
// no internal node without a child: a parent left empty leaves the tree (its slot -> 0, its parent link -> 0), and
// so does each node above it left with none, after every make. The root's own slot is the tree's and is not planned:
// a root left empty counts as emptied. nd->made lists the nodes in the order made, nd->dead in the order taken out:
// whoever writes the values owns a made node while the old values stand and a dead node once the new ones do. A
// step refused for an edge, a leaving subtree or a high leaf makes no node; any other refusal can leave made nodes
// in nd->made for the caller to give back.
template <class Rd, class Mk> int TreePlan(Rd rd, Mk mk, unsigned root, const TreeGeo& g, unsigned vt, TreeWrite* out, int cap, int* nOut, TreeStat* s, TreeNodes* nd) {
  const TreeStat zero = { 0, 0, 0, 0, 0, 0 }; *s = zero; *nOut = 0;
  if (nd) nd->nMade = nd->nDead = 0;
  int st = 0, n = 0; bool full = false, odd = false;
  auto child = [&](int ti, int tj) -> unsigned { const unsigned p = TreeParent(rd, root, g.d, ti, tj, vt, &st); return p ? rd(p + 0xC + 4 * TreeSlot(ti, tj, 0)) : 0; };
  auto emit = [&](unsigned addr, unsigned v0, unsigned v1) { if (n >= cap) { full = true; return; } out[n].addr = addr; out[n].v0 = v0; out[n].v1 = v1; n++; };
  // the depth d - 1 node above cell (ti, tj), made with the nodes above it where the path ends in empty space
  auto above = [&](int ti, int tj) -> unsigned {
    if (!nd || !root || s->high || s->edge || s->leaving) return 0;
    unsigned node = root;
    for (int bit = g.d - 1; bit > 0; bit--) {
      const unsigned slot = node + 0xC + 4 * TreeSlot(ti, tj, bit);
      unsigned c = rd(slot);
      for (int i = 0; !c && i < nd->nMade; i++) if (nd->made[i].slot == slot) c = nd->made[i].node;   // made for a parent before this one
      if (!c) {
        if (nd->nMade >= nd->cap || !(c = mk())) return 0;
        nd->made[nd->nMade].node = c; nd->made[nd->nMade++].slot = slot;
        if ((rd(c + 4) & 3) != 1 || (vt && rd(c) != vt) || rd(c + 8)) odd = true;
        for (int k = 0; k < 4; k++) if (rd(c + 0xC + 4 * k)) odd = true;
        if (odd) return 0;   // not EA's fresh node
        emit(slot, 0, c); emit(c + 8, 0, node);
      }
      node = c;
    }
    return node;
  };
  for (int tj = g.touch.j0; tj < g.touch.j1; tj++) for (int ti = g.touch.i0; ti < g.touch.i1; ti++) {
    const unsigned c = child(ti, tj);
    if (st == 2) return kTreeShape;
    if (st == 1) s->high++;
    else if (!c) continue;
    else if (!Has(g.in, ti, tj)) s->edge++;
    else if (!Has(g.in, ti + g.sx, tj + g.sz)) s->leaving++;
  }
  if (g.in.i0 < g.in.i1 && g.in.j0 < g.in.j1)
    for (int pj = g.in.j0 >> 1; pj <= (g.in.j1 - 1) >> 1; pj++) for (int pi = g.in.i0 >> 1; pi <= (g.in.i1 - 1) >> 1; pi++) {
      unsigned p = TreeParent(rd, root, g.d, 2 * pi, 2 * pj, vt, &st);
      if (st) continue;   // under a high leaf: counted above
      bool changed = false, all0 = true, missing = false;
      for (int k = 0; k < 4; k++) {
        const int ti = 2 * pi + (k & 1), tj = 2 * pj + (k >> 1), si = ti - g.sx, sj = tj - g.sz;
        const unsigned cur = p ? rd(p + 0xC + 4 * k) : 0;
        unsigned nw = cur;
        if (Has(g.in, ti, tj)) nw = Has(g.in, si, sj) ? child(si, sj) : 0;
        if (nw) all0 = false;
        if (nw == cur) continue;
        changed = true;
        if (!p && !(p = above(ti, tj))) { if (odd) return kTreeShape; missing = true; continue; }
        emit(p + 0xC + 4 * k, cur, nw);
        if (!nw) continue;
        s->moved++;
        if ((rd(nw + 4) & 3) != 1) continue;   // a leaf: no parent link
        const unsigned from = TreeParent(rd, root, g.d, si, sj, vt, &st);
        if (rd(nw + 8) != from) return kTreeShape;
        if (from != p) emit(nw + 8, from, p);
      }
      if (missing) s->make++;
      else if (changed && all0 && !nd) s->emptied++;
    }
  if (nd && !s->high && !s->edge && !s->leaving && !s->make && g.in.i0 < g.in.i1 && g.in.j0 < g.in.j1) {
    auto planned = [&](unsigned addr) -> unsigned { for (int i = 0; i < n; i++) if (out[i].addr == addr) return out[i].v1; return rd(addr); };
    for (int qj = g.in.j0 >> 1; 2 * qj < g.in.j1; qj++) for (int qi = g.in.i0 >> 1; 2 * qi < g.in.i1; qi++) {
      unsigned node = TreeParent(rd, root, g.d, 2 * qi, 2 * qj, vt, &st);
      // up from the parent while the step leaves the node without a child; D: the node's depth, (i, j) its cell there
      for (int D = g.d - 1, i = qi, j = qj; node; D--, i >>= 1, j >>= 1) {
        bool had = false, has = false;
        for (int k = 0; k < 4; k++) { had |= rd(node + 0xC + 4 * k) != 0; has |= planned(node + 0xC + 4 * k) != 0; }
        if (!had || has) break;   // a node the step did not empty stands as it is
        if (D == 0 || nd->nDead >= nd->cap) { s->emptied++; break; }
        const unsigned par = TreeParent(rd, root, D, i, j, vt, &st), slot = par + 0xC + 4 * TreeSlot(i, j, 0);
        if (!par || rd(slot) != node || rd(node + 8) != par) return kTreeShape;
        emit(slot, node, 0); emit(node + 8, par, 0);
        nd->dead[nd->nDead].node = node; nd->dead[nd->nDead++].slot = slot;
        node = par;
      }
    }
  }
  *nOut = n;
  return s->high ? kTreeHigh : s->edge ? kTreeEdge : s->leaving ? kTreeLeaving : s->make ? kTreeMake : s->emptied ? kTreeEmptied : full ? kTreeFull : kTreeGo;
}
// What the tree step takes for granted of EA's tree, counted on one tree (the test probe, handoff §17; read only):
// internal nodes and leaves; internal nodes whose count byte +7 is not 1 (count), whose parent link is not the node
// above them (link), that have no child (bare: EA keeps none), or that carry another vtable (odd; not walked
// further). cut: the walk stopped at cap nodes or 32 levels.
struct TreeCensus { int inner, leaves, count, link, bare, odd, cut; };
template <class Rd> void TreeCount(Rd rd, unsigned node, unsigned up, unsigned vt, int cap, int depth, TreeCensus* s) {
  if (!node) return;
  if (s->inner + s->leaves >= cap || depth > 32) { s->cut = 1; return; }
  if ((rd(node + 4) & 3) != 1) { s->leaves++; return; }
  s->inner++;
  if (vt && rd(node) != vt) { s->odd++; return; }
  if ((rd(node + 4) >> 24) != 1) s->count++;
  if (rd(node + 8) != up) s->link++;
  bool any = false;
  for (int k = 0; k < 4; k++) { const unsigned c = rd(node + 0xC + 4 * k); any |= c != 0; TreeCount(rd, c, node, vt, cap, depth + 1, s); }
  if (!any) s->bare++;
}
// EA's fresh internal node, as its maker leaves it (handoff §16.1): kind 1 with every other bit below the count
// clear, count 1, no parent, no child.
template <class Rd> bool TreeFresh(Rd rd, unsigned n, unsigned vt) {
  if (!n || (vt && rd(n) != vt) || rd(n + 4) != 0x01000001u || rd(n + 8)) return false;
  for (int k = 0; k < 4; k++) if (rd(n + 0xC + 4 * k)) return false;
  return true;
}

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
