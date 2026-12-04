// Offline self-check of native/atlas/tilelocal.h (docs/022 §8.8.29, slide speedups step 1): P1's page sidecar as tile id
// + tile origin. A page written at one window shift, read at another: every object lands bit-exact where the window
// puts it; old "x z" files read as before; the step equals the old format's for the same write.
//   native\atlas\test-tilelocal\build.cmd
#include <stdio.h>
#include <string.h>
#include "../tilelocal.h"

static int g_checks, g_fails;
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }
static unsigned Bits(float f) { unsigned u; memcpy(&u, &f, 4); return u; }
// rebase.cpp's page-in step (Sh / Exact): a value moves only when the step is exact both ways
static float Sh(float v, float d) { return d == 0.0f ? v : v + d; }
static bool Exact(float v, float d) {
  if (d == 0.0f) return true;
  volatile float a = v + d; volatile float b = a - d;
  return Bits(b) == Bits(v) && (double)a == (double)v + (double)d;
}

int main() {
  // window shifts (metres): whole 2048 m steps, 32 m steps and mixed signs; the world lot origins across tiles
  const int shifts[][2] = { { 0, 0 }, { -2048, 0 }, { 2048, -4096 }, { -32, 64 }, { -6144, 2048 }, { 4064, -96 } };
  const float lots[][2] = { { 300.25f, 400.75f }, { 2048.0f, 0.0f }, { 4095.5f, 2047.9375f }, { -1.0f, -2048.0f }, { 6200.125f, 10.5f } };
  const float objs[] = { 0.0f, 0.25f, 15.5f, 31.9375f, -7.75f };   // object offsets from the lot origin
  const int NS = sizeof shifts / sizeof shifts[0], NL = sizeof lots / sizeof lots[0], NO = sizeof objs / sizeof objs[0];
  int trips = 0, moved = 0, sameStep = 0, lotBack = 0;
  bool allExact = true, allSame = true, allLot = true, allTile = true, allLocal = true;
  for (int w = 0; w < NS; w++) for (int n = 0; n < NS; n++) for (int l = 0; l < NL; l++) {
    const int sw[2] = { shifts[w][0], shifts[w][1] }, sn[2] = { shifts[n][0], shifts[n][1] };
    // page-out in window shift sw: the lot origin and the objects in that frame (world + shift)
    const float lx = lots[l][0] + sw[0], lz = lots[l][1] + sw[1];
    TlRec r = TlMake(lx, lz, sw[0], sw[1]);
    char t[96]; const int len = TlFormat(r, t, sizeof t);
    TlRec b = TlParse(t);
    allTile &= len > 0 && b.kind == kTlTile && b.tx == r.tx && b.tz == r.tz && b.ox == r.ox && b.oz == r.oz && Bits(b.lx) == Bits(r.lx) && Bits(b.lz) == Bits(r.lz);
    allLocal &= r.lx >= 0.0f && r.lx < kTlTileM && r.lz >= 0.0f && r.lz < kTlTileM && r.tx == TlTileOf(lots[l][0], 0) && r.tz == TlTileOf(lots[l][1], 0);
    // page-in in window shift sn
    int d[2]; TlDelta(b, sn[0], sn[1], d);
    TlRec old; memset(&old, 0, sizeof old); old.kind = kTlOld; old.ox = sw[0]; old.oz = sw[1];
    int dOld[2]; TlDelta(old, sn[0], sn[1], dOld);
    int fr[2]; TlFrame(b, fr);
    const bool same = d[0] == dOld[0] && d[1] == dOld[1] && fr[0] == sw[0] && fr[1] == sw[1];
    allSame &= same; sameStep += same;
    for (int o = 0; o < NO; o++) {
      const float px = lx + objs[o], pz = lz - objs[o];               // the page's bytes (write frame)
      const float ex = lots[l][0] + objs[o] + sn[0], ez = lots[l][1] - objs[o] + sn[1];   // where the window puts it now
      if (!Exact(px, (float)d[0]) || !Exact(pz, (float)d[1])) continue;   // left in place and counted in the game
      const float ax = Sh(px, (float)d[0]), az = Sh(pz, (float)d[1]);
      allExact &= Bits(ax) == Bits(ex) && Bits(az) == Bits(ez); moved++;
    }
    // the lot origin from tile + local in the new frame (the page-in sanity check)
    const float bx = TlAt(b.tx, b.lx, sn[0]), bz = TlAt(b.tz, b.lz, sn[1]);
    const bool lb = Bits(bx) == Bits(lots[l][0] + sn[0]) && Bits(bz) == Bits(lots[l][1] + sn[1]);
    allLot &= lb; lotBack += lb; trips++;
  }
  Chk(allTile, "tile format: text round trip keeps tile, origin and the local bits");
  Chk(allLocal, "tile id is the world tile of the lot; local in [0, 2048)");
  Chk(allSame, "tile format gives the same whole-metre step and write frame as the old shift format");
  Chk(allExact && moved == trips * NO, "page written at one window shift, read at another: every object bit-exact at world + shift now");
  Chk(allLot, "lot origin: tile + local + origin(tile, now) bit-exact");
  // old files (PR #18) and bad files
  { TlRec o = TlParse("-32 64"); int d[2], f[2]; TlDelta(o, 0, 0, d); TlFrame(o, f);
    Chk(o.kind == kTlOld && d[0] == 32 && d[1] == -64 && f[0] == -32 && f[1] == 64, "old file \"-32 64\": frame (-32, 64), step to shift 0 is (32, -64)"); }
  { TlRec o = TlParse("0 0"); int d[2]; TlDelta(o, -2048, 4096, d);
    Chk(o.kind == kTlOld && d[0] == -2048 && d[1] == 4096, "old file \"0 0\": the world frame, step = shift now"); }
  { TlRec o = TlParse("garbage"); int f[2]; TlFrame(o, f);
    Chk(o.kind == kTlNone && f[0] == 0 && f[1] == 0, "unreadable file: (0, 0), as the old reader"); }
  { TlRec o = TlParse("tile 1 2 3"); int f[2]; TlFrame(o, f);
    Chk(o.kind == kTlNone && f[0] == 0 && f[1] == 0, "truncated tile line: (0, 0), never a half record"); }
  { TlRec o; memset(&o, 0, sizeof o); o.kind = kTlOld; o.ox = -32; o.oz = 64; char t[96];
    Chk(TlFormat(o, t, sizeof t) > 0 && !strcmp(t, "-32 64"), "switch off: the old text, byte for byte"); }
  { char t[8]; TlRec o = TlMake(300.25f, 400.75f, -2048, 0); Chk(TlFormat(o, t, sizeof t) < 0, "a buffer too small is refused, not cut"); }
  Chk(TlTileOf(-0.5f, 0) == -1 && TlTileOf(0.0f, 0) == 0 && TlTileOf(2047.99f, 0) == 0 && TlTileOf(2048.0f, 0) == 1 && TlTileOf(100.0f, -2048) == 1,
      "tile of: floor in the world frame (negative side, edges, shifted window)");
  printf("tilelocal: %d checks, %d failed (%d trips, %d objects moved, %d same step, %d lot origins back)\n", g_checks, g_fails, trips, moved, sameStep, lotBack);
  return g_fails ? 1 : 0;
}
