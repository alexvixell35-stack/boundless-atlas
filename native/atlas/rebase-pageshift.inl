// D-set page shift (docs/022 §8.8.27, I-022-102): P1 pages hold world-absolute object positions, so a page written
// before a slide comes back in the old frame. pagedlots.cpp records the window shift at page-out in a sidecar next to the
// page (<page>.shift) and calls these two around EA's lot load at page-in: Begin lists the root transforms that exist,
// End adds (now - recorded) to the x / z of every root transform the load created, before EA's scene add builds shapes,
// models and footprints from them [inferred: scene add 0xAC1130 reads the transform; I-022-107]. Whole-metre steps; a
// value the step cannot move exactly is left in place and counted (inexact: the safety net, logged). Sim thread only.
static u64* g_psIds; static int g_psN, g_psD[2], g_psArmed;
static int PsCmp(const void* a, const void* b) { u64 x = *(const u64*)a, y = *(const u64*)b; return x < y ? -1 : x > y; }
static void PsFree() { free(g_psIds); g_psIds = NULL; g_psN = 0; g_psArmed = 0; }
// 1 = armed (delta not 0), 0 = nothing to do, < 0 = the object list could not be read (no shift; logged by the caller)
static int PageShiftBegin(DWORD svc, DWORD bit, int dx, int dz) {
  PsFree();
  if (!dx && !dz) return 0;
  int nr = 0, n = EnumObjects(svc, bit, NULL, 0, &nr);
  if (n < 0) return -1;
  Item* it = (Item*)calloc(n + 1, sizeof(Item)); g_psIds = (u64*)calloc(n + 1, sizeof(u64));
  if (!it || !g_psIds) { free(it); PsFree(); return -2; }
  n = EnumObjects(svc, bit, it, n, &nr);
  if (n < 0) { free(it); PsFree(); return -1; }
  for (int i = 0; i < n; i++) g_psIds[i] = it[i].id;
  free(it);
  qsort(g_psIds, n, sizeof(u64), PsCmp);
  g_psN = n; g_psD[0] = dx; g_psD[1] = dz; g_psArmed = 1;
  return 1;
}
// shifts the root transforms created since Begin; *inexact counts values rounded to the nearest float (one-way, §8.8.43:
// a page-in never goes back). A value whose sum is not the nearest float (broken FPU state) is left in place, not counted
// as moved. Returns the number moved.
static int PageShiftEnd(DWORD svc, DWORD bit, int* inexact) {
  *inexact = 0;
  if (!g_psArmed) return 0;
  int nr = 0, n = EnumObjects(svc, bit, NULL, 0, &nr), moved = 0;
  Item* it = n > 0 ? (Item*)calloc(n + 1, sizeof(Item)) : NULL;
  if (it) n = EnumObjects(svc, bit, it, n, &nr);
  const float dx = (float)g_psD[0], dz = (float)g_psD[1];
  for (int i = 0; it && i < n; i++) {
    if (bsearch(&it[i].id, g_psIds, g_psN, sizeof(u64), PsCmp)) continue;   // there before the load: already in the window frame
    const DWORD p = it[i].p; const float x = RF(p + 0x20), z = RF(p + 0x28);
    if (!OneUlp(x, dx) || !OneUlp(z, dz)) continue;
    if (!Exact(x, dx) || !Exact(z, dz)) (*inexact)++;
    RF(p + 0x20) = Sh(x, dx); RF(p + 0x28) = Sh(z, dz); moved++;
    const DWORD q = it[i].a;   // G-687: the pose root follows (EA would copy the transform in at the next animation update)
    if (q && OneUlp(RF(q), dx) && OneUlp(RF(q + 8), dz)) { RF(q) = Sh(RF(q), dx); RF(q + 8) = Sh(RF(q + 8), dz); }
  }
  free(it); PsFree();
  return n < 0 ? -1 : moved;
}
// pagedlots.cpp entry points (live addresses)
void AtlasRebaseShiftNow(int out[2]) { out[0] = g_shift[0]; out[1] = g_shift[1]; }
// MW-2: the frame a place stands in: the window shift plus the extra of the slot whose cell holds it (no slot has
// slid alone: the window shift). A lot's page is written and read back in its lot's frame, not the window's.
void AtlasRebaseShiftAt(float x, float z, int out[2]) { out[0] = g_shift[0] + MkExtra((int)x, (int)z, 0); out[1] = g_shift[1] + MkExtra((int)x, (int)z, 1); }
int AtlasRebasePageInBegin(const int now[2], int recX, int recZ) {
  if (!Readable(kObjSvcPP, 4) || !Readable(kTransformBitP, 4)) return 0;
  g_animBit = AnimBitLive();
  return PageShiftBegin(RD(kObjSvcPP), RD(kTransformBitP), now[0] - recX, now[1] - recZ);
}
int AtlasRebasePageInEnd(int* inexact) {
  *inexact = 0;
  if (!Readable(kObjSvcPP, 4) || !Readable(kTransformBitP, 4)) { PsFree(); return 0; }
  g_animBit = AnimBitLive();
  return PageShiftEnd(RD(kObjSvcPP), RD(kTransformBitP), inexact);
}

static void SelfCheckPageShift() {
  // fake object service as in the main self-check: page out at shift 0, slide by (-32, 64), page in
  const int NO = 40, NL = 10;
  BYTE* svc = (BYTE*)calloc(1, 0x1040); BYTE* objs = (BYTE*)calloc(NO + NL, 0x60); BYTE* comps = (BYTE*)calloc(NO + NL, 0x40);
  if (!svc || !objs || !comps) { Chk(false, "pageshift: memory"); free(svc); free(objs); free(comps); return; }
  auto add = [&](int i, float x, float z) {
    BYTE* o = objs + i * 0x60; BYTE* c = comps + i * 0x40;
    *(DWORD*)(o + 8) = 5000 + i; *(DWORD*)(o + 0xC) = 9; *(DWORD*)(o + 0x2C) = 1; *(DWORD*)(o + 0x34) = (DWORD)(DWORD_PTR)c;
    *(float*)(c + 0x20) = x; *(float*)(c + 0x28) = z;
    DWORD b = (DWORD)(i * 37) % 0x409;
    *(DWORD*)(o + 0x10) = *(DWORD*)(svc + 0x10 + 4 * b); *(DWORD*)(svc + 0x10 + 4 * b) = (DWORD)(DWORD_PTR)o;
  };
  const DWORD S = (DWORD)(DWORD_PTR)svc;
  // the live world after the slide: positions already in the new frame
  for (int i = 0; i < NO; i++) add(i, 100.0f + i - 32.0f, 200.5f + 64.0f);
  int rec[2] = { 0, 0 }, now[2] = { -32, 64 }, inex = 0;
  Chk(PageShiftBegin(S, 1, 0, 0) == 0 && PageShiftEnd(S, 1, &inex) == 0, "pageshift: no slide since page-out, nothing moved");
  Chk(PageShiftBegin(S, 1, now[0] - rec[0], now[1] - rec[1]) == 1 && g_psN == NO, "pageshift: begin lists the live roots");
  // the page-in: EA creates the lot's objects at their page (old frame) positions; one value cannot move exactly
  for (int i = 0; i < NL; i++) add(NO + i, 300.25f + i, 400.75f);
  *(float*)(comps + (NO + NL - 1) * 0x40 + 0x20) = 1.0e9f;
  int moved = PageShiftEnd(S, 1, &inex);
  bool ok = true;
  for (int i = 0; i < NL - 1; i++) ok &= *(float*)(comps + (NO + i) * 0x40 + 0x20) == 300.25f + i - 32.0f && *(float*)(comps + (NO + i) * 0x40 + 0x28) == 400.75f + 64.0f;
  for (int i = 0; i < NO; i++) ok &= *(float*)(comps + i * 0x40 + 0x20) == 100.0f + i - 32.0f && *(float*)(comps + i * 0x40 + 0x28) == 264.5f;
  Chk(moved == NL && ok, "pageshift: page out, slide, page in: new objects at the slid positions, live ones untouched");
  Chk(inex == 1 && *(float*)(comps + (NO + NL - 1) * 0x40 + 0x20) == (float)(1.0e9 - 32.0), "pageshift: an inexact value moves to the nearest float and is counted (§8.8.43)");
  Chk(!g_psArmed && !g_psIds, "pageshift: end frees the list");
  Chk(PageShiftEnd(S, 1, &inex) == 0 && inex == 0, "pageshift: end without begin does nothing");
  free(svc); free(objs); free(comps);
}
