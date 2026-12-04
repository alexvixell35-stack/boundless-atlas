// Offline self-check of native/atlas/entercore.h (docs/036 §13, G-695): region frame, regions under the window, lot
// record, lot rectangle, the decision for one lot, the lot rows of a package index. Synthetic bytes only; no EA bytes.
//   native\atlas\test-enter\build.cmd          (tools/selftest/enter/run.ts runs it again on each mutant of the core)
#include <stdio.h>
#include <string.h>
#include <vector>
#include "entercore.h"

static int g_checks, g_fails;
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }

// a lot record: version, 24 bytes, three strings of the given lengths, x, y, z, rotation, size x, size z
static std::vector<unsigned char> Record(unsigned short ver, en_u32 s0, en_u32 s1, en_u32 s2, float x, float y, float z, float rot, en_u32 sx, en_u32 sz) {
  std::vector<unsigned char> b(26, 0);
  memcpy(&b[0], &ver, 2);
  const en_u32 s[3] = { s0, s1, s2 };
  for (int i = 0; i < 3; i++) { size_t at = b.size(); b.resize(at + 4 + (size_t)s[i] * 2, 0x41); memcpy(&b[at], &s[i], 4); }
  size_t at = b.size(); b.resize(at + 24);
  const float f[4] = { x, y, z, rot }; memcpy(&b[at], f, 16); memcpy(&b[at + 16], &sx, 4); memcpy(&b[at + 20], &sz, 4);
  return b;
}
struct E { en_u32 type, group; en_u64 inst; en_u32 off, fsz, msz, comp; };
static std::vector<unsigned char> Index(const std::vector<E>& es, bool constGroup) {
  std::vector<en_u32> q;
  q.push_back(constGroup ? 2u : 0u);
  if (constGroup) q.push_back(es[0].group);
  for (const E& e : es) {
    q.push_back(e.type); if (!constGroup) q.push_back(e.group);
    q.push_back((en_u32)(e.inst >> 32)); q.push_back((en_u32)e.inst);
    q.push_back(e.off); q.push_back(e.fsz | 0x80000000u); q.push_back(e.msz); q.push_back(e.comp | 0x10000u);
  }
  std::vector<unsigned char> b(q.size() * 4); memcpy(b.data(), q.data(), b.size());
  return b;
}

int main() {
  { // frame: window = set + shift, region (1, 0) of a 2048 m grid
    const int at0[2] = { 0, 0 }, slid[2] = { -1792, 256 }; int d[2], rec[2];
    EnShift(1, 0, 2048, at0, d); Chk(d[0] == 2048 && d[1] == 0, "shift: region (1, 0) lies one region east of the window at load");
    EnShift(1, 2, 2048, slid, d); Chk(d[0] == 256 && d[1] == 4352, "shift: the window's shift is added on both axes");
    EnPageRec(1, 2, 2048, rec); Chk(rec[0] == -2048 && rec[1] == -4096, "page record: minus the region's origin");
    Chk(slid[0] - rec[0] == d[0] && slid[1] - rec[1] == d[1], "page record: shift now - record = the lot's shift");
  }
  { // floor division and the regions under the window
    Chk(EnFloorDiv(-1, 2048) == -1 && EnFloorDiv(-2048, 2048) == -1 && EnFloorDiv(-2049, 2048) == -2 && EnFloorDiv(2047, 2048) == 0 && EnFloorDiv(2048, 2048) == 1, "floor division rounds down");
    EnRegion r[4]; const int at0[2] = { 0, 0 };
    Chk(EnRegions(2048, 2048, at0, r, 4) == 0, "regions: at load the window is the loaded world's own region");
    const int east[2] = { -256, 0 };
    Chk(EnRegions(2048, 2048, east, r, 4) == 1 && r[0].rx == 1 && r[0].rz == 0, "regions: one step east touches region (1, 0), not (0, 0)");
    const int whole[2] = { -2048, 0 };
    Chk(EnRegions(2048, 2048, whole, r, 4) == 1 && r[0].rx == 1, "regions: a whole region east is region (1, 0) only");
    const int diag[2] = { -256, -512 };
    Chk(EnRegions(2048, 2048, diag, r, 4) == 3 && r[0].rx == 1 && r[0].rz == 0 && r[1].rx == 0 && r[1].rz == 1 && r[2].rx == 1 && r[2].rz == 1, "regions: a diagonal shift touches the three neighbours");
    const int west[2] = { 256, 0 };
    Chk(EnRegions(2048, 2048, west, r, 4) == 0, "regions: nothing below the set origin");
    const int sw[2] = { 256, -256 };
    Chk(EnRegions(2048, 2048, sw, r, 4) == 1 && r[0].rx == 0 && r[0].rz == 1, "regions: below the origin on x only, the z neighbour is kept");
    Chk(EnRegions(2048, 2048, diag, r, 1) == 3 && r[0].rx == 1, "regions: the count is the need, the cap bounds the writes");
    Chk(EnRegions(0, 2048, east, r, 4) == 0 && EnRegions(2048, 0, east, r, 4) == 0, "regions: no size, no region");
  }
  { // lot record
    EnLot l; memset(&l, 0, sizeof l);
    std::vector<unsigned char> b = Record(0x45, 3, 0, 5, 100.5f, 30.0f, 200.25f, 0.0f, 20, 30);
    Chk(EnRecord(b.data(), b.size(), &l) == 0 && l.x == 100.5f && l.y == 30.0f && l.z == 200.25f && l.rot == 0.0f && l.sx == 20 && l.sz == 30 && l.ver == 0x45, "record: the place follows the three strings");
    Chk(EnRecord(b.data(), b.size() - 1, &l) == -1 && EnRecord(b.data(), 25, &l) == -1 && EnRecord(b.data(), 28, &l) == -1, "record: a short record is refused");
    b = Record(0x45, 513, 0, 0, 1, 2, 3, 0, 20, 30); Chk(EnRecord(b.data(), b.size(), &l) == -2, "record: a string over 512 is refused");
    b = Record(0x45, 512, 0, 0, 1, 2, 3, 0, 20, 30); Chk(EnRecord(b.data(), b.size(), &l) == 0 && l.z == 3.0f, "record: a string of 512 is read");
    b = Record(0x45, 0, 0, 0, 1, 2, 3, 0, 0, 30); Chk(EnRecord(b.data(), b.size(), &l) == -3, "record: size 0 is refused");
    b = Record(0x45, 0, 0, 0, 1, 2, 3, 0, 20, 65); Chk(EnRecord(b.data(), b.size(), &l) == -3, "record: size 65 is refused");
    b = Record(0x45, 0, 0, 0, 1, 2, 3, 0, 64, 1); Chk(EnRecord(b.data(), b.size(), &l) == 0, "record: sizes 64 and 1 are read");
    const en_u32 infBits = 0x7F800000u, nanBits = 0x7FC00000u; float inf, nan; memcpy(&inf, &infBits, 4); memcpy(&nan, &nanBits, 4);
    b = Record(0x45, 0, 0, 0, inf, 2, 3, 0, 20, 30); Chk(EnRecord(b.data(), b.size(), &l) == -3, "record: a place that is not finite is refused");
    b = Record(0x45, 0, 0, 0, 1, 2, 3, nan, 20, 30); Chk(EnRecord(b.data(), b.size(), &l) == -3, "record: a rotation that is not a number is refused");
    b = Record(0x2D, 1, 1, 1, 1, 2, 3, 0, 20, 30); Chk(EnRecord(b.data(), b.size(), &l) == -4 && l.ver == 0x2D && l.x == 1.0f, "record: version 45 is read and marked (no shell)");
    b = Record(0x46, 1, 1, 1, 1, 2, 3, 0, 20, 30); Chk(EnRecord(b.data(), b.size(), &l) == -4, "record: a version above 0x45 gets no shell");
  }
  { // rectangle
    EnLot l; memset(&l, 0, sizeof l); l.x = 100; l.z = 200; l.sx = 20; l.sz = 30; float b[4]; const int d[2] = { 256, -64 };
    EnBox(&l, d, b); Chk(b[0] == 356 && b[1] == 376 && b[2] == 136 && b[3] == 166, "box: an unrotated lot grows to +x and +z from its shifted corner");
    l.rot = 1.5707964f; const int d0[2] = { 0, 0 };   // a quarter turn: u runs to -z, v to +x
    EnBox(&l, d0, b); Chk(fabsf(b[0] - 100) < 0.01f && fabsf(b[1] - 130) < 0.01f && fabsf(b[2] - 180) < 0.01f && fabsf(b[3] - 200) < 0.01f, "box: a quarter turn swaps the sides and turns u toward -z");
  }
  { // decision
    EnAsk a = { false, 0, false, false, true, 0, 1 }; const float in[4] = { 10, 30, 0, 2048 }, low[4] = { -0.5f, 30, 10, 40 }, high[4] = { 10, 2048.5f, 10, 40 }, lowz[4] = { 10, 30, -1, 40 }, highz[4] = { 10, 30, 10, 2049 };
    Chk(EnWhy(&a, in, 2048) == kEnMake, "why: a listed lot wholly in the window, not live, under the cap: make");
    Chk(EnWhy(&a, low, 2048) == kEnOutside && EnWhy(&a, high, 2048) == kEnOutside && EnWhy(&a, lowz, 2048) == kEnOutside && EnWhy(&a, highz, 2048) == kEnOutside, "why: a lot over any window edge waits");
    a.live = true; Chk(EnWhy(&a, in, 2048) == kEnLive && EnWhy(&a, low, 2048) == kEnLive, "why: a live id is never made again"); a.live = false;
    a.rec = -4; Chk(EnWhy(&a, in, 2048) == kEnVersion, "why: an old record version is refused by name");
    a.rec = -1; Chk(EnWhy(&a, in, 2048) == kEnRecord, "why: an unread record is refused"); a.rec = 0;
    a.hasRouting = true; Chk(EnWhy(&a, in, 2048) == kEnRouting, "why: lot routing in the region frame is refused");
    a.takeRouting = true; Chk(EnWhy(&a, in, 2048) == kEnMake, "why: unless the switch takes it"); a.hasRouting = a.takeRouting = false;
    a.takeRouting = true; Chk(EnWhy(&a, in, 2048) == kEnMake, "why: the routing switch alone changes nothing"); a.takeRouting = false;
    a.hasPoints = true; Chk(EnWhy(&a, in, 2048) == kEnPoints, "why: a point list of the region frame is refused");
    a.takeRouting = true; Chk(EnWhy(&a, in, 2048) == kEnPoints, "why: and no switch takes it"); a.hasPoints = a.takeRouting = false;
    a.listed = false; Chk(EnWhy(&a, in, 2048) == kEnUnlisted, "why: a lot not on the region's born-skip list is refused"); a.listed = true;
    a.made = 1; Chk(EnWhy(&a, in, 2048) == kEnCap, "why: the probe cap"); a.cap = 2; Chk(EnWhy(&a, in, 2048) == kEnMake, "why: under a larger cap");
    Chk(!strcmp(kEnWhy[kEnMake], "make") && !strcmp(kEnWhy[kEnCap], "probe-cap") && !strcmp(kEnWhy[kEnRouting], "lot-routing-frame") && !strcmp(kEnWhy[kEnPoints], "lot-points-frame") && !strcmp(kEnWhy[kEnUnlisted], "not-listed"), "why: names line up with the codes");
  }
  { // index
    std::vector<E> es = { { 0x4D1A5589, 0, 0x11, 100, 50, 50, 0 }, { kEnLotRecord, 0, 0x11, 200, 40, 90, 0xFFFF }, { kEnLotRecord, 1, 0x12, 300, 40, 40, 0 },
                          { kEnLotRouting, 0, 0x13, 400, 10, 10, 0 }, { kEnLotRecord, 0, 0x13, 500, 60, 60, 0 }, { kEnLotRecord, 0, 0x14, 990, 20, 20, 0 },
                          { kEnLotPoints, 0, 0x11, 600, 8, 8, 0 }, { kEnLotPoints, 7, 0x13, 610, 20, 84, 0xFFFF } };
    std::vector<unsigned char> ix = Index(es, false); EnEntry o[8]; memset(o, 0, sizeof o);
    int n = EnIndex(ix.data(), (en_u32)ix.size(), (en_u32)es.size(), 1000, o, 8);
    Chk(n == 2 && o[0].id == 0x11 && o[0].off == 200 && o[0].fsz == 40 && o[0].msz == 90 && o[0].comp == 0xFFFF && !o[0].routing, "index: a lot record is kept with its place, sizes and compression word");
    Chk(n == 2 && o[1].id == 0x13 && o[1].routing, "index: lot routing listed before the record still marks the lot");
    Chk(n == 2 && !o[0].points && o[1].points && !o[0].routing, "index: a point list with entries marks its lot, an empty one (8 bytes) does not");
    Chk(EnIndex(ix.data(), (en_u32)ix.size(), (en_u32)es.size(), 1010, o, 8) == 3, "index: a record that ends inside the file is kept");
    Chk(EnIndex(ix.data(), (en_u32)ix.size(), (en_u32)es.size(), 1000, o, 1) == 2 && o[0].id == 0x11, "index: the count is the need, the cap bounds the writes");
    Chk(EnIndex(ix.data(), (en_u32)ix.size() - 4, (en_u32)es.size(), 1000, o, 8) == -1 && EnIndex(ix.data(), 0, 1, 1000, o, 8) == -1, "index: a short block is refused");
    std::vector<E> g0 = { { kEnLotRecord, 0, 0x21, 10, 5, 5, 0 }, { kEnLotRouting, 0, 0x21, 20, 5, 5, 0 } };
    ix = Index(g0, true); n = EnIndex(ix.data(), (en_u32)ix.size(), 2, 1000, o, 8);
    Chk(n == 1 && o[0].id == 0x21 && o[0].routing, "index: a constant group in the header is read");
    std::vector<E> hi = { { kEnLotRecord, 0, 0x6C11001D00000007ull, 10, 5, 5, 0 } };
    ix = Index(hi, false); Chk(EnIndex(ix.data(), (en_u32)ix.size(), 1, 1000, o, 8) == 1 && o[0].id == 0x6C11001D00000007ull, "index: the whole 64-bit id");
  }
  printf("enter core: %s (%d checks, %d failed)\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
