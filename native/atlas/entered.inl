// Entered-column lot shells, G-695 (docs/036 §13). Included by pagedlots.cpp after predict.inl; not a translation unit.
//
// Switch: [Rebase] EnteredLots=0 (default off). Needs [PagedLots] Probe=1 (the internal calls) and Steam 1.67 (the
// probe's gate). Asked by the script half after a one-way slide (BornMark op 6, P1 version 6).
//   1 = plan. Every region file the window touches is read with our own file reads (package index, lot records, the
//       region's born-skip list) and each lot gets its decision (entercore.h EnWhy). Logging only: no EA call is made
//       and no EA object is written.
//   2 = the one-shell probe (job J11 of docs/handoff/g695-lots-1204.md): the first lot the plan allows becomes a lot
//       shell, one per session (kEntCap), and the session's saves are blocked. Needs BornPaged=1 on.
//   3 = the same as 2 (the first build took lots with lot routing only at 3).
//
// The shell. Every step is a static read of Steam 1.67 (docs/036 §13.1); none has ever run after a world load:
//   node    factory 0xC64420(WM, kind 1, no name, id): 0x4C0 bytes, constructor, id, script event "lot added".
//   tree    EA's run-time lot layer 0xAFF070(WM, 1), then the layer's vtable +0x44 (0xAAA080), as EA's run-time
//           create 0x792CA0 does.
//   context { package, 1, path, &stream context, 0, io set }, the six fields LoadLots 0xC678D0 fills; stream context,
//           io set and reader are P1's (In). The region package stays open: the lot keeps it in lot+0x70.
//   load    lot vtable +0x18 (0xACF9D0 -> Lot_Load 0xACF520).
//   frame   the record holds a region-local corner. EA's record reader 0xAC68D0 has one call, 0xACF727; it goes
//           through EnRecThunk, which adds the region's shift to lot+0x190 / +0x198 after EA's read and before
//           anything is built from them (matrix 0xAB8CF0, index flag 0xC5FEC0, building, renderer, finish-load).
//   objects BornThunk answers "loaded" for the lot in flight, so EA builds the empty object layer and creates nothing.
//   routing the region file's lot routing 0x046A7235 holds the region's frame in its matrices, portal points and chunk
//           references; the seam does not reach them. EA's finish-load reads it (0xAB4920 -> 0x82CA10) only while EA's
//           config byte [0x1166054] is set (setter 0x829460, one caller, the config read 0xEC99B3). The byte is 0 for
//           the one load and put back after it: 0x82CA10 then reads nothing, and the routing world's handler makes
//           the lot's planner entry from the lot itself (0x630CF0, the lot's own builders), as EA does for every lot
//           without usable lot routing. EA then clears RW+0x976 itself. Refused while RW+0x980 (load mode) is set:
//           the byte's only other reader (0x835C4E, a message case that may run on another thread) reads it only
//           then (docs/036 §13.2 "The config byte and other threads"); the shell line gives RW+0x980 after the load. A lot with a point list 0x0DC1E525 that is not empty is refused
//           (lot-points-frame): finish-load reads it (0xB66220) and no switch stops that.
//   fail    0xC65A20(WM, node, 1), as LoadLots does for a node whose load answered 0.
//   after   the post-load event 0x792140(id) (script: Lot.PostWorldLoad, EnsureLotObjects), as 0x792CA0 posts it.
// Not called and not written, because unread: the routing add 0x835110, 0xAB22B0, 0xC645F0, WM+0x40 and layer+0x76
// (all in EA's run-time create of an empty lot). The shell has no routing entry of its own making.
// Leaving strip: the shell is an empty shell for the R-9 gate (EaR9Shell) and the script half (BornMark op 7), as a born
// shell is: it leaves with the step and comes back with it.
// Not built: page-in of an entered lot (born entry with the region file as source and EnPageRec as its shift record),
// the save manifest for it.
//
// Household rule: no Sim is read or touched. Only lots on the region file's own born-skip list are taken (P1's rules,
// written by "born mark" in a session that loaded that region file: community lots without a household).

int AtlasRebaseRegionM();                                  // rebase-strip-grid.inl: side of a region and of the window in metres, 0 = no slid terrain
bool AtlasRebaseRegionFile(int rx, int rz, wchar_t* out);  //   the region file of grid (rx, rz)

static const DWORD aNodeFactory = 0x00C64420, aLotLayer = 0x00AFF070, aNodeRemove = 0x00C65A20, aLotPostLoad = 0x00792140, aRecRead = 0x00AC68D0;
static const DWORD aRoutingFileSet = 0x00829460, kRoutingFileByte = 0x01166054, kRoutingWorldPP = 0x011D9128, aPlannerHas = 0x00628A90;
static const DWORD kEntSeamAt = 0x00ACF728, kEntSeamWant = 0xFFFF71A4;   // the rel32 of the call at 0xACF727
static const int kEntLots = 1024;  // lot records taken per region file; more are counted in the line and left out
static int g_ent, g_entShape;   // g_entMade, g_entIds, kEntCap: pagedlots.cpp, before born.inl
static bool g_entSeam;
static EnEntry g_entE[kEntLots];   // sim thread only

struct EntFn { DWORD a; BYTE n; BYTE b[12]; const char* what; };   // tools/shape-rows-check.ts reads these rows
static const EntFn kEntFn[] = {
  { 0x00C64420, 12, { 0x56, 0x8B, 0xF1, 0x8B, 0x4C, 0x24, 0x08, 0x33, 0xC0, 0x83, 0xE9, 0x01 }, "node factory" },
  { 0x00ACF9D0, 12, { 0x8B, 0x41, 0x4C, 0x8B, 0x51, 0x48, 0x6A, 0x00, 0x50, 0x8B, 0x44, 0x24 }, "lot load entry" },
  { 0x00ACF520, 12, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0xC4, 0x00, 0x00, 0x00 }, "lot load" },
  { 0x00AC68D0, 12, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x44, 0x8B, 0x45, 0x0C }, "lot record reader" },
  { 0x00ACF170, 12, { 0x81, 0xEC, 0x24, 0x01, 0x00, 0x00, 0x56, 0x8B, 0xF1, 0x85, 0xF6, 0x74 }, "lot finish-load" },
  { 0x00ACE0D0, 12, { 0x83, 0xEC, 0x24, 0x56, 0x8B, 0xF1, 0x83, 0xBE, 0xD0, 0x02, 0x00, 0x00 }, "lot object layer" },
  { 0x00AFF070, 12, { 0x57, 0x8B, 0x7C, 0x24, 0x08, 0x85, 0xFF, 0x74, 0x41, 0x56, 0x68, 0xA0 }, "run-time lot layer" },
  { 0x00AAA080, 12, { 0x51, 0x53, 0x8B, 0xD9, 0x8B, 0x8B, 0xA4, 0x00, 0x00, 0x00, 0x8B, 0x83 }, "layer add" },
  { 0x00C65A20, 12, { 0x8B, 0x54, 0x24, 0x04, 0x85, 0xD2, 0x53, 0x8B, 0xD9, 0x0F, 0x84, 0x95 }, "node remove" },
  { 0x00792140, 12, { 0x83, 0xEC, 0x40, 0x56, 0x57, 0x8D, 0x44, 0x24, 0x4C, 0x33, 0xFF, 0xBE }, "post-load event" },
  { 0x00829460, 10, { 0x8A, 0x44, 0x24, 0x04, 0xA2, 0x54, 0x60, 0x16, 0x01, 0xC3 }, "lot routing file switch" },
  { 0x0082CA10, 12, { 0x83, 0xEC, 0x24, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF9, 0x8D, 0xAF, 0x18 }, "lot routing load" },
  { 0x00AB4920, 12, { 0x83, 0xEC, 0x20, 0x56, 0x8B, 0xF1, 0x8D, 0x86, 0xA8, 0x03, 0x00, 0x00 }, "lot routing load scope" },
  { 0x00628A90, 12, { 0x83, 0xEC, 0x08, 0x53, 0x8B, 0x5C, 0x24, 0x14, 0x56, 0x57, 0x8B, 0x7C }, "planner entry lookup" } };
static const int kEntFnN = (int)(sizeof kEntFn / sizeof kEntFn[0]);
int AtlasSiteCheck(DWORD a, const BYTE* want, int n);   // rebase.cpp: 0 differs, 1 as read, 2 behind a ts3native entry detour
// A row passes as read. The planner entry lookup also passes behind s3 ts3native's entry detour: its route gate sits on
// 0x628A90 in every session, runs EA's code, and every EA caller goes through it (first game run, 2026-12-05: the row
// failed 15/16 and the probe stood down). No other row is taken detoured: the shell relies on EA's own bodies there.
static bool EntRowOk(const EntFn& r, int site) { return site == 1 || (site == 2 && r.a == aPlannerHas); }
// EA's functions and the two vtable slots as read; the first mismatch is named. Returns the count that match (of kEntFnN + 2).
static int EntShapes(const char** first) {
  int ok = 0; *first = NULL;
  for (int i = 0; i < kEntFnN; i++) { if (EntRowOk(kEntFn[i], AtlasSiteCheck(kEntFn[i].a, kEntFn[i].b, kEntFn[i].n))) ok++; else if (!*first) *first = kEntFn[i].what; }
  if (Readable(kLotVtable, 0x28) && RD(kLotVtable + 0x18) == 0x00ACF9D0) ok++; else if (!*first) *first = "lot vtable +0x18";
  if (Readable(kAtlasLayerVtable, 0x48) && RD(kAtlasLayerVtable + 0x44) == 0x00AAA080) ok++; else if (!*first) *first = "layer vtable +0x44";
  return ok;
}

// ---- the frame seam and the shell in flight ----

// after EA's record read of the lot in flight: the corner moves from the region's frame into the window's
static void EntSeam(DWORD lot, DWORD read) {
  if (!g_entLot || lot != g_entLot || !(read & 0xFF)) return;
  RF(lot + 0x190) += (float)g_entD[0]; RF(lot + 0x198) += (float)g_entD[1];
  g_entSeen |= 1;
}
// in place of EA's 0xAC68D0 at 0xACF727 (thiscall, four arguments); every other lot load passes through unchanged
static DWORD __fastcall EnRecThunk(P lot, P, DWORD stream, DWORD lo, DWORD hi, DWORD keep) {
  const DWORD r = T4(aRecRead, lot, stream, lo, hi, keep);
  EntSeam((DWORD)(DWORD_PTR)lot, r);
  return r;
}

// ---- the region file: lot rows, records, the region's born-skip list (our own file reads, no EA call) ----

static bool EntReadAt(HANDLE h, u64 off, void* p, DWORD n) {
  LARGE_INTEGER li; li.QuadPart = (LONGLONG)off; DWORD got = 0;
  return SetFilePointerEx(h, li, NULL, FILE_BEGIN) && ReadFile(h, p, n, &got, NULL) && got == n;
}
// the lot rows of the file into g_entE; returns the lots found, -1 not opened, -2 not a package, -3 index not read
static int EntIndex(const wchar_t* path, HANDLE* fh) {
  *fh = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, NULL);
  if (*fh == INVALID_HANDLE_VALUE) return -1;
  LARGE_INTEGER sz; BYTE h[96]; ps_u32 count = 0, ioff = 0, isize = 0;
  if (!GetFileSizeEx(*fh, &sz) || !EntReadAt(*fh, 0, h, sizeof h) || PsHeader(h, (u64)sz.QuadPart, &count, &ioff, &isize) || !count) return -2;
  BYTE* idx = isize <= (64u << 20) ? (BYTE*)malloc(isize) : NULL;
  const int n = idx && EntReadAt(*fh, ioff, idx, isize) ? EnIndex(idx, isize, count, (u64)sz.QuadPart, g_entE, kEntLots) : -1;
  free(idx);
  return n < 0 ? -3 : n;
}
// EnRecord's answer for the record of one row (-1 also when the bytes cannot be read or unpacked)
static int EntRecord(HANDLE fh, const EnEntry* e, EnLot* lot) {
  if (!e->fsz || e->fsz > 0x10000 || (e->comp && e->comp != 0xFFFF)) return -1;
  BYTE* raw = (BYTE*)malloc(e->fsz); BYTE* rec = raw; DWORD n = e->fsz; int r = -1;
  if (raw && EntReadAt(fh, e->off, raw, e->fsz)) {
    if (e->comp) rec = DcRefPack(raw, e->fsz, &n);
    if (rec) r = EnRecord(rec, n, lot);
  }
  if (rec != raw) free(rec);
  free(raw);
  return r;
}
// the region file's born-skip list (born.inl's format and version rule, read apart from born's own cache);
// -1 = no list, -2 = written for another version of the file
static int EntList(const wchar_t* region, BornLot* out, int cap) {
  wchar_t f[MAX_PATH]; DWORD n = 0; BYTE* p = BornListPath(region, f) ? ReadAll(f, &n) : NULL;
  if (!p) return -1;
  u64 ls = 0, lt = 0, ws = 0, wt = 0;
  const bool ok = BornListHead((const char*)p, n, &ls, &lt) && BornStat(region, &ws, &wt) && ls == ws && lt == wt;
  const int k = ok ? BornParseList((const char*)p, n, out, cap) : -2;
  free(p);
  return k;
}

// ---- the one-shell probe (EnteredLots 2 / 3) ----

// 0 = the shell is in the world tree and loaded; < 0 = refused or failed (each with its line)
static int EntMake(const wchar_t* path, u64 id, const int d[2]) {
  if (!g_bornLive || !g_entSeam) { Log("atlas:entered REFUSED lot=0x%016I64X: %s", id, !g_bornLive ? "born paging is off (the thunk keeps the shell empty)" : "the record seam is not installed"); return -30; }
  if (g.stage || g_bornReq) { Log("atlas:entered REFUSED lot=0x%016I64X: a P1 cycle or a born page-in is open", id); return -1; }
  if (AtlasOopPagingStopped(false)) return -7;
  if (AtlasRebaseStripWait("entered") < 0) { Log("atlas:entered REFUSED lot=0x%016I64X: strip-pending (the R-9 background strip did not finish)", id); return -2; }
  const DWORD wm = World();
  if (!wm || FindLot(id)) return -3;
  const DWORD rw = Readable(kRoutingWorldPP, 4) ? RD(kRoutingWorldPP) : 0;
  if (!rw || !Readable(rw, 0x990) || !Readable(kRoutingFileByte, 1)) { Log("atlas:entered REFUSED lot=0x%016I64X: no routing world", id); return -34; }
  if (RB(rw + 0x980)) { Log("atlas:entered REFUSED lot=0x%016I64X: the routing world is in load mode (RW+0x980)", id); return -35; }
  const BYTE rf0 = RB(kRoutingFileByte), r974 = RB(rw + 0x974), r976 = RB(rw + 0x976); bool rfOff = false; int entry = -1;
  g_step = "entered: region package";
  const DWORD pkg = OpenPackage(path, false);   // never closed: the shell keeps it (lot+0x70), as a world's lots keep the world file
  if (!pkg) { Log("atlas:entered FAIL lot=0x%016I64X: region package not opened: %S", id, Rel(path)); return -5; }
  int err = 0; DWORD lot = 0, layer = 0, added = 0, loaded = 0;
  const BYTE wm40 = RB(wm + 0x40);
  __try {
    g_step = "entered: stream context"; T2(aCtxCtor, g.ctx, pkg, 1);
    g_step = "entered: io set";
    memset(g.set, 0, sizeof g.set);
    T0(aSetInit, g.set); T0(aReaderCtor, g.rw); T2(aSetFill, g.set, g.rw, 0);
    const DWORD script = ScriptCtx(g.set, NULL, NULL);
    err = !script ? -10 : RB(script + 0x42) ? -11 : RB(script + 0x41) || RB(script + 0x40) ? -12 : 0;
    if (!err) {
      g_step = "entered: node factory (0xC64420)";
      lot = T4(aNodeFactory, wm, 1, 0, (DWORD)id, (DWORD)(id >> 32));
      if (!lot || !Readable(lot, 0x4C0) || RD(lot) != kLotVtable) err = -31;
    }
    if (!err) {
      g_step = "entered: run-time lot layer (0xAFF070)";
      layer = ((DWORD(__cdecl*)(DWORD, DWORD))(DWORD_PTR)aLotLayer)(wm, 1);
      if (!layer || !Readable(layer, 0xB8) || RD(layer) != kAtlasLayerVtable) err = -32;   // the node is in no tree and is left as it is
    }
    if (!err) {
      g_step = "entered: layer add (vtable +0x44)";
      added = T1(VT(layer, 0x44), layer, lot) & 0xFF;
      if (!added) err = -33;
    }
    if (!err) {
      DWORD ctx[6] = { pkg, 1, 0, (DWORD)(DWORD_PTR)g.ctx, 0, (DWORD)(DWORD_PTR)g.set };
      g_step = "entered: package path (vtable +0x28)"; ctx[2] = T0(VT(pkg, 0x28), pkg);
      g_step = "entered: lot routing from the file off (0x829460)"; ((void(__cdecl*)(DWORD))(DWORD_PTR)aRoutingFileSet)(0); rfOff = true;
      g_entD[0] = d[0]; g_entD[1] = d[1]; g_entSeen = 0; g_entLot = lot;
      g_step = "entered: lot load (vtable +0x18)";
      loaded = T1(VT(lot, 0x18), lot, (DWORD)(DWORD_PTR)ctx) & 0xFF;
      g_entLot = 0;
      g_step = "entered: lot routing file switch back (0x829460)"; ((void(__cdecl*)(DWORD))(DWORD_PTR)aRoutingFileSet)(rf0); rfOff = false;
      if (!loaded) { g_step = "entered: node remove (0xC65A20)"; T2(aNodeRemove, wm, lot, 1); err = -20; }
      else {
        g_step = "entered: post-load event (0x792140)"; ((void(__cdecl*)(DWORD, DWORD))(DWORD_PTR)aLotPostLoad)((DWORD)id, (DWORD)(id >> 32));
        const DWORD planner = RD(rw + 0x95C);
        g_step = "entered: planner entry lookup (0x628A90)"; if (planner) entry = (int)(T2(aPlannerHas, planner, (DWORD)id, (DWORD)(id >> 32)) & 0xFF);
      }
    }
  } __finally { // also when a fault unwinds through here
    g_entLot = 0;
    if (rfOff) RB(kRoutingFileByte) = rf0;   // a plain store: no EA call while a fault unwinds
    Quiet("stream context", aCtxDtor, g.ctx); Quiet("io set", aSetDtor, g.set); Quiet("reader", aReaderDtor, g.rw);
  }
  if (err && lot) AtlasSaveBlock(6, "an entered-column lot shell failed part-way (G-695 probe)");
  if (err) { Log("atlas:entered FAIL lot=0x%016I64X rc=%d at '%s': node 0x%08X layer 0x%08X added %lu loaded %lu, steps seen %d", id, err, g_step, lot, layer, added, loaded, g_entSeen); return err; }
  AtlasSaveBlock(6, "an entered-column lot shell exists (G-695 probe): its page source is not in any save manifest");
  Log("atlas:entered shell lot=0x%016I64X rc=0 record-shift %d object-layer-skip %d: corner (%.2f, %.2f) cells x %ld..%ld z %ld..%ld, type %lu, loaded %d, objects %d, object layer %s, index flag %d, WM+0x40 %d -> %d, layer+0x76 %d; routing: file switch %d (0 for the load), RW+0x974 %d, RW+0x976 %d -> %d, RW+0x980 0 -> %d, planner entry %d; saves blocked",
      id, g_entSeen & 1, (g_entSeen >> 1) & 1, RF(lot + 0x190), RF(lot + 0x198), (long)RD(lot + 0x154), (long)RD(lot + 0x158), (long)RD(lot + 0x15C), (long)RD(lot + 0x160),
      RD(lot + 0x408), RB(lot + 0x74), LotObjects(lot, NULL), RD(lot + 0x2D0) ? "made" : "absent", RB(wm + 0x1CC), wm40, RB(wm + 0x40), RB(layer + 0x76), rf0, r974, r976, RB(rw + 0x976), RB(rw + 0x980), entry);
  return 0;
}

// ---- the plan (EnteredLots >= 1), asked after a slide ----

static void EntRegion(const EnRegion& rg, int W, const int shift[2], int why[kEnWhyN], int* lots) {
  wchar_t path[MAX_PATH]; HANDLE fh = INVALID_HANDLE_VALUE;
  if (!AtlasRebaseRegionFile(rg.rx, rg.rz, path) || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) { Log("atlas:entered region (%d, %d): no region file (the set ends there, or no strip pack is set)", rg.rx, rg.rz); return; }
  const int n = EntIndex(path, &fh);
  if (n < 0) { if (fh != INVALID_HANDLE_VALUE) CloseHandle(fh); Log("atlas:entered region (%d, %d) %S: lot rows not read (%d)", rg.rx, rg.rz, Rel(path), n); return; }
  static BornLot list[kBornMax]; const int ln = EntList(path, list, kBornMax);
  int d[2], mine[kEnWhyN], said = 0; EnShift(rg.rx, rg.rz, W, shift, d); memset(mine, 0, sizeof mine);
  for (int i = 0; i < n && i < kEntLots; i++) {
    const EnEntry e = g_entE[i]; EnLot lot; memset(&lot, 0, sizeof lot); float box[4] = { 0, 0, 0, 0 };
    EnAsk a; a.live = FindLot(e.id) != 0; a.rec = a.live ? 0 : EntRecord(fh, &e, &lot);
    a.hasRouting = e.routing; a.takeRouting = g_entShape == kEntFnN + 2; a.hasPoints = e.points; a.listed = ln > 0 && BornFind(list, ln, e.id) >= 0; a.made = g_entMade; a.cap = g_ent >= 2 ? kEntCap : kBornMax;
    if (!a.live && (!a.rec || a.rec == -4)) EnBox(&lot, d, box);
    const int w = EnWhy(&a, box, W);
    mine[w]++;
    if (w == kEnMake || g_bornVerbose || (w != kEnLive && w != kEnOutside && said++ < 8))
      Log("atlas:entered lot=0x%016I64X region (%d, %d) record v%u corner (%.2f, %.2f) size %lux%lu rot %.3f, lot routing %d, points %d, listed %d -> window x %.2f..%.2f z %.2f..%.2f: %s",
          e.id, rg.rx, rg.rz, lot.ver, lot.x, lot.z, (unsigned long)lot.sx, (unsigned long)lot.sz, lot.rot, e.routing ? 1 : 0, e.points ? 1 : 0, a.listed ? 1 : 0, box[0], box[1], box[2], box[3], kEnWhy[w]);
    if (w == kEnMake && g_ent >= 2 && g_entMade < kEntCap && !EntMake(path, e.id, d)) g_entIds[g_entMade++] = e.id;
  }
  CloseHandle(fh);
  char t[280]; int k = 0;
  for (int i = 0; i < kEnWhyN && k >= 0 && (size_t)k < sizeof t; i++) { const int m = _snprintf(t + k, sizeof t - k, "%s%s %d", i ? ", " : "", kEnWhy[i], mine[i]); k = m < 0 ? -1 : k + m; why[i] += mine[i]; }
  t[k > 0 && (size_t)k < sizeof t ? k : 0] = 0;
  Log("atlas:entered region (%d, %d) %S: lot records %d%s, born-skip list %d%s, lot shift (%d, %d): %s", rg.rx, rg.rz, Rel(path), n, n > kEntLots ? " (over the cap, the rest left out)" : "",
      ln < 0 ? 0 : ln, ln == -1 ? " (no list: run 'born mark' in a game loaded from this region file)" : ln == -2 ? " (refused: written for another version of the file)" : "", d[0], d[1], t);
  *lots += n < kEntLots ? n : kEntLots;
}
// BornMark op 6. Returns the lots the plan would make (mode 1) or allowed (2 / 3), -1 off, < -1 refused.
static int EntRun() {
  if (!g_ent) return -1;
  const char* busy = Busy(); if (busy) { Log("atlas:entered REFUSED %s", busy); return -2; }
  const int W = AtlasRebaseRegionM(); int shift[2]; AtlasRebaseShiftNow(shift);
  if (W <= 0) { Log("atlas:entered REFUSED no slid terrain (the rebase holds no square cell grid)"); return -3; }
  EnRegion rg[4]; const int nr = EnRegions(W, W, shift, rg, 4);
  int why[kEnWhyN], lots = 0; memset(why, 0, sizeof why);
  for (int r = 0; r < nr && r < 4; r++) EntRegion(rg[r], W, shift, why, &lots);
  Log("atlas:entered plan EnteredLots=%d shift (%d, %d) region side %d m: regions %d, lot records %d, make %d, live %d, shells made this session %d of %d", g_ent, shift[0], shift[1], W, nr, lots,
      why[kEnMake], why[kEnLive], g_entMade, kEntCap);
  return why[kEnMake];
}

// ---- self-check (part of born's: BornSelfCheck gates the thunk this needs) and install ----

static void EntSelfCheck() {
  static __declspec(align(16)) BYTE mem[2][0x200]; memset(mem, 0, sizeof mem);
  const DWORD a = (DWORD)(DWORD_PTR)mem[0], b = (DWORD)(DWORD_PTR)mem[1];
  const DWORD lot0 = g_entLot; const int seen0 = g_entSeen, d0[2] = { g_entD[0], g_entD[1] }; const LONG calls0 = bc.calls;
  RF(a + 0x190) = 100.5f; RF(a + 0x194) = 30.0f; RF(a + 0x198) = 200.25f; RF(b + 0x190) = 7.0f; RF(b + 0x198) = 9.0f;
  g_entLot = 0; g_entD[0] = 256; g_entD[1] = -64; g_entSeen = 0;
  EntSeam(a, 1); Chk(RF(a + 0x190) == 100.5f && !g_entSeen, "entered: no shell in flight, the record read is left alone");
  g_entLot = a;
  EntSeam(b, 1); Chk(RF(b + 0x190) == 7.0f && RF(b + 0x198) == 9.0f && !g_entSeen, "entered: another lot's record is left alone");
  EntSeam(a, 0xFFFFFF00); Chk(RF(a + 0x190) == 100.5f && !g_entSeen, "entered: a record EA refused is left alone");
  EntSeam(a, 0xFFFFFF01); Chk(RF(a + 0x190) == 356.5f && RF(a + 0x194) == 30.0f && RF(a + 0x198) == 136.25f && g_entSeen == 1, "entered: the corner of the shell in flight moves by the region's shift, the height stays");
  BYTE flag = 1; const int set0 = g_setN;
  Chk(BornThunk((P)(DWORD_PTR)a, 0, 0, 0, 0, &flag) == 1 && !flag && g_entSeen == 3 && g_setN == set0 && bc.calls == calls0, "entered: the thunk leaves the shell in flight empty and it joins no born set");
  const char* first = NULL; const int ok = EntShapes(&first);
  Chk(ok >= 0 && ok <= kEntFnN + 2 && (ok == kEntFnN + 2) == (first == NULL), "entered: the shape count and the first mismatch agree");
  { const EntFn& look = kEntFn[kEntFnN - 1];
    Chk(look.a == aPlannerHas && EntRowOk(look, 1) && EntRowOk(look, 2) && !EntRowOk(look, 0) && EntRowOk(kEntFn[0], 1) && !EntRowOk(kEntFn[0], 2) && !EntRowOk(kEntFn[0], 0),
        "entered: a row passes as read; behind a ts3native entry detour only the planner entry lookup passes"); }
  const int made0 = g_entMade; const u64 id0 = g_entIds[0];
  g_entMade = 0; g_entIds[0] = 0x61; Chk(!AtlasLotEnteredShell(0x61), "entered: no shell made, no lot is an entered shell");
  g_entMade = 1; Chk(AtlasLotEnteredShell(0x61) && !AtlasLotEnteredShell(0x62) && !AtlasLotEnteredShell(0), "entered: the shell made is a shell for the leaving strip, no other lot is");
  Chk(BornMarkImpl(7, 0x61, 0, 0, 0) == 1 && BornMarkImpl(7, 0x62, 0, 0, 0) == 0, "entered: the script half is told the same (BornMark op 7)");
  g_entMade = made0; g_entIds[0] = id0;
  g_entLot = lot0; g_entSeen = seen0; g_entD[0] = d0[0]; g_entD[1] = d0[1];
}
// the rel32 of a call in EA's code: the page stays executable while it is written (another thread may run in it)
static const char* EntPoke(DWORD at, DWORD want, DWORD put) {
  if (!Readable(at, 4)) return "SKIP the call site is not mapped";
  if (RD(at) != want) return "SKIP the call at 0x00ACF727 does not go to EA's record reader (another module's patch or another build)";
  DWORD old = 0;
  if (!VirtualProtect((void*)(DWORD_PTR)at, 4, PAGE_EXECUTE_READWRITE, &old)) return "SKIP VirtualProtect failed";
  InterlockedExchange((LONG*)(DWORD_PTR)at, (LONG)put);
  VirtualProtect((void*)(DWORD_PTR)at, 4, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)(DWORD_PTR)(at - 1), 5);
  return RD(at) == put ? NULL : "SKIP read-back differs";
}
static void EntInit(const wchar_t* ini) {
  g_ent = (int)GetPrivateProfileIntW(L"Rebase", L"EnteredLots", 0, ini);
  if (g_ent < 0 || g_ent > 3) g_ent = 0;
  if (g_ent == 3) g_ent = 2;
  if (g_ent && !g_bornSelfOk) { Log("atlas:entered SKIP self-check failed (first: %s): EnteredLots off", g_firstFail ? g_firstFail : "?"); g_ent = 0; return; }
  if (!g_ent) { Log("atlas:entered start EnteredLots=0: off, nothing read or written"); return; }
  const char* first = NULL; g_entShape = EntShapes(&first);
  const char* why = g_ent < 2 ? "plan only" : g_entShape != kEntFnN + 2 ? "SKIP shape mismatch" : !g_bornLive ? "SKIP born paging is off" : NULL;
  if (!why) { why = EntPoke(kEntSeamAt, kEntSeamWant, (DWORD)(DWORD_PTR)EnRecThunk - (kEntSeamAt + 4)); g_entSeam = !why; }
  if (!g_entSeam && g_ent >= 2) g_ent = 1;   // the probe stands down to the plan
  Log("atlas:entered start EnteredLots=%d EA shapes %d/%d%s%s: %s", g_ent, g_entShape, kEntFnN + 2, first ? ", first mismatch: " : "", first ? first : "",
      g_entSeam ? "one-shell probe on, call 0x00ACF727 -> record seam, read back ok" : why);
}
