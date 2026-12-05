// Multi-window MW-2 (docs/049 §6.1; docs/handoff/mw2-mask-1204.md), the mask: the rectangle argument of the slide.
// Included by rebase.cpp after rebase-strip.inl. [MultiWindow] Mask=0 (default off; read by multiwindow.cpp, which owns
// the internal call and refuses before it reaches this file).
//
// One armed state instead of a parameter on forty functions: the slide is asked as today (RebaseNative.Slide) and every
// pass that works on the whole grid reads g_mk for its rectangle. Arming is the gate: slot id, the rectangle inside the
// live terrain grid, one extra shift over it (one slot), and, until the table passes take the rectangle (pass Rt with
// its seam and G steps, R-8's tables and trees, the world-lot tree, the R-9 gate, roads and ponds re-entry, the sea),
// only the whole grid. So a mask that can be armed today is the single window's own slide with a slot id on it: no
// pass reads the rectangle yet, and nothing of the slide changes.
static const char* MkWhy(int v) {
  return v == mwm::kBadSlot ? "mask-slot" : v == mwm::kNoGrid ? "mask-no-grid" : v == mwm::kBadRect ? "mask-rect" : v == mwm::kMixed ? "mask-two-slots" : v == mwm::kPartial ? "mask-pass-unbuilt" : "mask";
}
// The window a slide moves and RebaseNative.Window(0..3) answers, in metres: the whole routing window (w x h chunks of
// 32 m from (ox, oz)), or with a mask for part of the grid the armed slot's cells. False: such a mask is armed and the
// routing graph is not the cell grid (mwm::SlotWin); *win is then the whole window, and Session refuses the slide.
// The whole routing window, whatever is armed: what stays live round an armed slot (RebaseNative.Window(33..36), the
// script half's LivePoint).
static Win MkAll(float ox, float oz, int w, int h) { const Win all = { ox, ox + 32.0f * w, oz, oz + 32.0f * h }; return all; }
static bool MkWin(float ox, float oz, int w, int h, Win* win) {
  *win = MkAll(ox, oz, w, h);
  if (!MkPart()) return true;
  float v[4];
  if (!mwm::SlotWin(g_mk.r, g_mk.cols, g_mk.rows, ox, oz, w, h, v)) return false;
  const Win slot = { v[0], v[1], v[2], v[3] }; *win = slot;
  return true;
}
// Session's own refusals (mwm::kGo, or the slide's result). Whole: asked at the window, before anything is listed.
// Part: asked after R-8's gate, where the terrain tables join the run or do not.
static int MkWholeGate() { return mwm::WholeVerdict(MkPart(), g_mkH, g_mkHCols, g_mkHRows); }
static int MkPartGate() { return mwm::PartVerdict(MkPart(), g_ttActive != 0); }
// The guard: one slot steps no further than the guard round it is wide (asked at the window, with MkWholeGate).
static int MkStepGate(int dx, int dz) { return mwm::StepVerdict(MkPart(), dx, dz); }
static int MkProbe();   // rebase.cpp: the test probe of EA's node maker and release (UhNodeProbe) on the live world
// The commit's step of the window shift. A slot that slid alone leaves it: pass T put the step into the site H table
// (MkShiftStep), so the slot's frame (MkSlotShift) has moved and the whole window's has not.
static void MkShiftCommit(int dx, int dz) { if (MkPart()) return; g_shift[0] += dx; g_shift[1] += dz; }
// slot > 0: arm it for the slides that follow (mwm::kArmed, or the refusal; a refusal leaves nothing armed).
// slot 0: disarm. -1: the one slot the slides are limited to (0: none armed, or the whole grid: every slot moves).
// -2: the armed slot id. -3: 1 once a masked step has moved a slot alone (the site H table exists). Sim thread (an internal call), as the slide itself.
// -4 / -5 (native 8): the extra shift in metres, on x / z, of cells [i0, i1) x [j0, j1), or with i1 <= i0 of the armed
// slot (0: nothing armed); mwm::kNoExtra when the cells are not one slot's. For the script half: a slot's frame is the
// window shift plus this, and the sidecar's `off` is this in cells.
// -6: TEST ONLY, EA's node maker and release once on the live planner (MkProbe; multiwindow.cpp asks it only with
// [MultiWindow] MaskProbe=1).
int AtlasRebaseMask(int slot, int i0, int j0, int i1, int j1) {
  if (slot == -1) return g_mk.slot && !mwm::IsFull(g_mk.r, g_mk.cols, g_mk.rows) ? g_mk.slot : 0;
  if (slot == -2) return g_mk.slot;
  if (slot == -3) return g_mkH ? 1 : 0;   // a slot has slid alone: its content no longer lies where the real world has it
  if (slot == -4 || slot == -5) {
    const bool armed = i1 <= i0;
    if (armed && !g_mk.slot) return 0;
    const mwm::Rect asked = { i0, j0, i1, j1 }; const int* t = g_mkH;
    int cols = g_mkHCols, rows = g_mkHRows;   // the table's own grid; without a table the live one
    if (!t && (!g_spGrid || !g_spGrid(&cols, &rows))) return mwm::kNoExtra;
    return mwm::ExtraOf(t, cols, rows, armed ? g_mk.r : asked, slot == -4 ? 0 : 1);
  }
  if (slot == -6) return MkProbe();
  if (slot == 0) { if (g_mk.slot) Log("mask: slot %d disarmed (the slide is the whole window's)", g_mk.slot); g_mk.slot = 0; return 0; }
  int cols = 0, rows = 0;
  if (!g_spGrid || !g_spGrid(&cols, &rows)) cols = rows = 0;
  const mwm::Rect r = { i0, j0, i1, j1 };
  const int v = mwm::ArmVerdict(slot, r, cols, rows, g_mkH);
  g_mk.slot = 0;
  if (v != mwm::kArmed) {
    g_mkRefused++;
    Log("mask: REFUSED %s: slot %d cells x [%d, %d) z [%d, %d) of a %d x %d grid; nothing armed", MkWhy(v), slot, i0, i1, j0, j1, cols, rows);
    return v;
  }
  g_mk.slot = slot; g_mk.r = r; g_mk.cols = cols; g_mk.rows = rows; g_mkArms++;
  Log("mask: slot %d armed, cells x [%d, %d) z [%d, %d) = the whole %d x %d grid (the single window's slide)", slot, i0, i1, j0, j1, cols, rows);
  return v;
}
