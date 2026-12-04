// Pure part of the entered-column lot shells (docs/036 §13, G-695): where a lot of a region file lies in the window,
// which region files the window touches, the lot record's place, the lots of a region file's index, and the decision
// for one lot. No EA types, no Windows calls: native/atlas/test-enter checks it offline (tools/selftest/enter: mutants).
#pragma once
#include <string.h>
#include <math.h>

typedef unsigned long long en_u64;
typedef unsigned int en_u32;

// window = set + shift (rebase-p3.inl g_shift). A region file is region-local and region (rx, rz) starts at
// (rx, rz) * regionM in the set, so a region-local x / z gains d to become a window x / z.
static inline void EnShift(int rx, int rz, int regionM, const int shift[2], int d[2]) { d[0] = rx * regionM + shift[0]; d[1] = rz * regionM + shift[1]; }
// The page-shift record of a page in a region's own frame (pagedlots.cpp ShiftRead's form: delta = shift now - record).
static inline void EnPageRec(int rx, int rz, int regionM, int rec[2]) { rec[0] = -rx * regionM; rec[1] = -rz * regionM; }

static inline int EnFloorDiv(int a, int b) { const int q = a / b; return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q; }
// The regions a window of windowM metres touches at this shift, without the loaded world's own region (0, 0) and
// without regions below the set origin (the set ends there). Returns the count; at most cap are written.
struct EnRegion { int rx, rz; };
static inline int EnRegions(int windowM, int regionM, const int shift[2], EnRegion* out, int cap) {
  if (windowM <= 0 || regionM <= 0) return 0;
  const int x0 = EnFloorDiv(-shift[0], regionM), x1 = EnFloorDiv(-shift[0] + windowM - 1, regionM);
  const int z0 = EnFloorDiv(-shift[1], regionM), z1 = EnFloorDiv(-shift[1] + windowM - 1, regionM);
  int n = 0;
  for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) {
    if (x < 0 || z < 0) continue;
    if (!x && !z) continue;
    if (n < cap) { out[n].rx = x; out[n].rz = z; }
    n++;
  }
  return n;
}

// The lot record 0xD063545B (tools/world-stitch.ts parseLot): u16 version, 24 bytes, three strings (u32 count + UTF-16),
// f32 x, y, z, rotation (radians), u32 size x, size z. 0 = read; -1 short, -2 a string too long, -3 values not as
// decoded, -4 read, but not version 0x45: EA's finish-load 0xACF170 asks the routing manager for older records
// (0x834DC0, unread), so only the current version gets a shell.
struct EnLot { float x, y, z, rot; en_u32 sx, sz; unsigned short ver; };
static inline bool EnFinite(float v) { return v == v && fabsf(v) < 1.0e9f; }
static inline int EnRecord(const unsigned char* p, size_t n, EnLot* o) {
  if (n < 26) return -1;
  memcpy(&o->ver, p, 2);
  size_t at = 26;
  for (int i = 0; i < 3; i++) {
    en_u32 c;
    if (at + 4 > n) return -1;
    memcpy(&c, p + at, 4);
    if (c > 512) return -2;
    at += 4 + (size_t)c * 2;
  }
  if (at + 24 > n) return -1;
  memcpy(&o->x, p + at, 16); memcpy(&o->sx, p + at + 16, 8);
  if (o->sx < 1 || o->sx > 64 || o->sz < 1 || o->sz > 64) return -3;
  if (!EnFinite(o->x) || !EnFinite(o->y) || !EnFinite(o->z) || !EnFinite(o->rot)) return -3;
  return o->ver == 0x45 ? 0 : -4;
}

// The lot's rectangle in the window: corner + u (cos r, -sin r) + v (sin r, cos r), u in 0..size x, v in 0..size z
// (world-stitch.ts lotPoints). b = min x, max x, min z, max z.
static inline void EnBox(const EnLot* l, const int d[2], float b[4]) {
  const float c = cosf(l->rot), s = sinf(l->rot), X = l->x + (float)d[0], Z = l->z + (float)d[1];
  b[0] = b[1] = X; b[2] = b[3] = Z;
  for (int i = 1; i < 4; i++) {
    const float u = (i & 1) ? (float)l->sx : 0.0f, v = (i & 2) ? (float)l->sz : 0.0f;
    const float x = X + u * c + v * s, z = Z - u * s + v * c;
    if (x < b[0]) b[0] = x;
    if (x > b[1]) b[1] = x;
    if (z < b[2]) b[2] = z;
    if (z > b[3]) b[3] = z;
  }
}

// Why a lot of a region file gets no shell now; kEnMake = make it. The checks run in this order.
enum { kEnMake = 0, kEnLive, kEnRecord, kEnVersion, kEnOutside, kEnRouting, kEnPoints, kEnUnlisted, kEnCap, kEnWhyN };
static const char* const kEnWhy[kEnWhyN] = { "make", "live", "record", "record-version", "outside-window", "lot-routing-frame", "lot-points-frame", "not-listed", "probe-cap" };
// live: a lot with this id is in the world tree. rec: EnRecord's answer. hasRouting: the region file holds lot routing
// for the lot (region frame); takeRouting: the load will not read it (EA builds the lot's routing from the lot). listed:
// on the region's born-skip list. hasPoints: the region file holds a point list with entries for the lot (region frame,
// read by EA's finish-load whatever we do).
struct EnAsk { bool live; int rec; bool hasRouting, takeRouting, listed; int made, cap; bool hasPoints; };
static inline int EnWhy(const EnAsk* a, const float box[4], int windowM) {
  if (a->live) return kEnLive;
  if (a->rec == -4) return kEnVersion;
  if (a->rec) return kEnRecord;
  if (box[0] < 0.0f || box[2] < 0.0f) return kEnOutside;
  if (box[1] > (float)windowM || box[3] > (float)windowM) return kEnOutside;
  if (a->hasRouting && !a->takeRouting) return kEnRouting;
  if (a->hasPoints) return kEnPoints;
  if (!a->listed) return kEnUnlisted;
  if (a->made >= a->cap) return kEnCap;
  return kEnMake;
}

// One lot of a region file: where its record lies and whether the file also holds lot routing under the lot's id.
struct EnEntry { en_u64 id; en_u32 off, fsz, msz; unsigned short comp; bool routing, points; };
static const en_u32 kEnLotRecord = 0xD063545Bu, kEnLotRouting = 0x046A7235u, kEnLotPoints = 0x0DC1E525u;
// DBPF 2.0 index block walk (predictcore.h PsIndex's form, with the type kept). pass 0 keeps every lot record of group 0
// whose bytes lie in the file; pass 1 marks the kept lots that have lot routing, and those with a point list that is not
// empty (u32 1, u32 n, n x 76 bytes, docs/063 §3: more than 8 bytes unpacked). Returns the lots found (at most cap are
// written), or -1 when the block is short or damaged.
static inline int EnIndex(const unsigned char* idx, en_u32 isize, en_u32 count, en_u64 fileSize, EnEntry* out, int cap) {
  int n = 0;
  for (int pass = 0; pass < 2; pass++) {
    const en_u32* q = (const en_u32*)idx, * end = (const en_u32*)(idx + (isize & ~3u));
    if (q >= end) return -1;
    en_u32 flags = *q++, k[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < 4; i++) if (flags & (1u << i)) { if (q >= end) return -1; k[i] = *q++; }
    for (en_u32 e = 0; e < count; e++) {
      en_u32 f[4];
      for (int i = 0; i < 4; i++) if (flags & (1u << i)) f[i] = k[i]; else { if (q >= end) return -1; f[i] = *q++; }
      if (q + 4 > end) return -1;
      const en_u32 off = q[0], fsz = q[1] & 0x7FFFFFFF, msz = q[2]; const unsigned short comp = (unsigned short)q[3]; q += 4;   // low half: 0 stored, 0xFFFF RefPack
      const en_u64 id = (en_u64)f[2] << 32 | f[3];
      if (!pass && f[0] == kEnLotRecord && f[1] == 0 && (en_u64)off + fsz <= fileSize) {
        if (n < cap) { out[n].id = id; out[n].off = off; out[n].fsz = fsz; out[n].msz = msz; out[n].comp = comp; out[n].routing = out[n].points = false; }
        n++;
      }
      if (pass && f[0] == kEnLotRouting) for (int i = 0; i < n && i < cap; i++) if (out[i].id == id) out[i].routing = true;
      if (pass && f[0] == kEnLotPoints && msz > 8) for (int i = 0; i < n && i < cap; i++) if (out[i].id == id) out[i].points = true;
    }
  }
  return n;
}
