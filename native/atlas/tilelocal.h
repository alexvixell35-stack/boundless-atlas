// Tile-local storage at rest (docs/022 §8.8.29 "Storage model", step 1 of the slide speedups). A stored position is
// tile id + position relative to that tile's origin; the tile's origin in the window frame is applied once, at load or
// page-in. Window = world + shift (metres, rebase-p3.inl g_shift); a tile is the 2048 m region unit (docs/022 §2.1), so
// origin(tile, shift) = tile * 2048 + shift.
//
// P1's page sidecar (<page>.shift, pagedlots.cpp) has two formats:
//   old   "x z"                       the window shift at page-out (PR #18); absent = (0, 0), the world frame
//   tile  "tile tx tz ox oz lx lz"    the lot's tile, that tile's origin in the window frame at page-out (whole metres)
//                                     and the lot origin local to the tile (float, round-trip text)
// EA's page bytes keep the object positions of the write frame (EA's format is not rewritten), so each one is
// local + (ox, oz); at page-in it becomes local + origin(tile, now): every object moves by origin(tile, now) - (ox, oz),
// the same whole-metre step the old format gives (shift now - shift at write). Plain C++, no Windows headers: compiled
// into atlas.asi (pagedlots.cpp) and the offline check native/atlas/test-tilelocal.
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { kTlTileM = 2048, kTlNone = 0, kTlOld = 1, kTlTile = 2 };
struct TlRec { int kind, tx, tz, ox, oz; float lx, lz; };   // kTlOld: (ox, oz) = the recorded shift, tx = tz = 0

// tile of a window-frame coordinate (floor, so negative world coordinates fall in tile -1, -2, ...)
static inline int TlTileOf(float v, int shift) { return (int)floor(((double)v - shift) / kTlTileM); }
static inline int TlOrigin(int tile, int shift) { return tile * kTlTileM + shift; }

// the record of a write in window shift (sx, sz) for a lot whose origin is (x, z) in that frame
static inline TlRec TlMake(float x, float z, int sx, int sz) {
  TlRec r; r.kind = kTlTile; r.tx = TlTileOf(x, sx); r.tz = TlTileOf(z, sz);
  r.ox = TlOrigin(r.tx, sx); r.oz = TlOrigin(r.tz, sz);
  r.lx = (float)((double)x - r.ox); r.lz = (float)((double)z - r.oz);
  return r;
}
// sidecar text; < 0 = does not fit
static inline int TlFormat(const TlRec& r, char* out, int cap) {
  int n = r.kind == kTlTile ? _snprintf(out, cap, "tile %d %d %d %d %.9g %.9g", r.tx, r.tz, r.ox, r.oz, (double)r.lx, (double)r.lz)
                            : _snprintf(out, cap, "%d %d", r.ox, r.oz);
  return n < 0 || n >= cap ? -1 : n;
}
// either format; anything else = kTlNone with (0, 0), as the old reader did for a missing or bad file
static inline TlRec TlParse(const char* t) {
  TlRec r; memset(&r, 0, sizeof r);
  if (!strncmp(t, "tile ", 5)) {
    if (sscanf(t + 5, "%d %d %d %d %f %f", &r.tx, &r.tz, &r.ox, &r.oz, &r.lx, &r.lz) == 6) r.kind = kTlTile;
    else memset(&r, 0, sizeof r);
  } else if (sscanf(t, "%d %d", &r.ox, &r.oz) == 2) r.kind = kTlOld;
  else r.ox = r.oz = 0;
  return r;
}
// the step (metres) page objects take at page-in in window shift (nx, nz)
static inline void TlDelta(const TlRec& r, int nx, int nz, int out[2]) {
  if (r.kind == kTlTile) { out[0] = TlOrigin(r.tx, nx) - r.ox; out[1] = TlOrigin(r.tz, nz) - r.oz; }
  else { out[0] = nx - r.ox; out[1] = nz - r.oz; }
}
// the window shift of the write frame (what rebase-pageshift.inl takes as "recorded"): same step as TlDelta
static inline void TlFrame(const TlRec& r, int out[2]) {
  out[0] = r.kind == kTlTile ? r.ox - r.tx * kTlTileM : r.ox;
  out[1] = r.kind == kTlTile ? r.oz - r.tz * kTlTileM : r.oz;
}
// a lot origin read now from tile + local (the sanity check at page-in: the live lot must stand there)
static inline float TlAt(int tile, float local, int shift) { return (float)((double)local + TlOrigin(tile, shift)); }
