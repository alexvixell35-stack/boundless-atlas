# Handoff: toward MW-2, the masked slide (2026-12-04)

Branch `feature/mw2-mask-1204` from the combined build `feature/atlas-all-1204` @ `8f8713d`. Design: docs/049 §6.1, §7,
§11. The six blockers are the list of `mw-next-1204.md` §7. **Build only: no game run, no CAW run.** The one new switch
is `[MultiWindow] Mask=0`; with it off, and with it on for the whole grid, the slide is the single window's.

Tags: **[verified]** = read in the code or run here; **[inferred]** = reasoned, with the check that settles it.
**Our choice** marks a format or policy the owner may overrule; each one keeps the single window as it is today.

## 1. Status per blocker

| # | Blocker | Status | Where |
|---|---|---|---|
| 1 | R-9 one-way strip builder | **plan built** for a slot's rectangle, proved equal to `R9Plan`. The builder itself (`R9One`, `R9Gate`) still plans the whole grid | `mwmaskcore.h` `StripPlan`, `InLeaving` |
| 2 | a rectangle on every slide pass | **settled and gated**: one armed mask that the passes read. The item passes need no change. **The table passes read it since the second step (§13)**; the gate still arms the whole grid only, until the world-lot tree step is whole (`Session` narrows the window since the third step, §14; the tree step's plan half since the fourth, §15) | `mwmaskcore.h` `ArmVerdict`, `rebase-mask.inl`, `[MultiWindow] Mask` |
| 3 | terrain sub-grid rotation | **built**, proved equal to `Rotate` and `TtRot`. Not called by a pass yet | `mwmaskcore.h` `RotSub`, `Wrapped`, `Scale` |
| 4 | per-cell site H | **built and wired**: site H subtracts the cell's extra. No table exists until a slot slides alone | `mwmaskcore.h` `ShiftAt` / `ShiftAdd` / `ShiftOf`, `rebase.cpp` `g_mkH`, `rebase-r7.inl` |
| 5 | a `Busy` flag per slot | **built and wired** (controller, tracker task). Always "no single slot" today | `MwBudgetCore.cs` `BusySlot`, `Rebase.SlideSlot`, `MultiWindow.cs` |
| 6 | the final R-1 line format | **settled**: the R-1 line is not changed; the load rule for moved slots is built | `MwSidecarCore.cs` `Rebuild(.., r1Window)` |
| - | MW-10 `InSameSlot` callers | **wired** in the lot pager's four distance rules; separates only moved slots | `PagedLots.cs` `SameSlot`, `MwSameSlotCore.cs` `Moved` |

## 2. The mask (blocker 2)

- **One state, not forty parameters** [our choice]. `g_mk` (slot id, cell rectangle, the grid it was checked against)
  is armed before the slide; the slide is asked as today (`RebaseNative.Slide`). The script half needs no rectangle of
  its own: every test it makes (`Box`, `Dropped`, `HouseholdStep`, `SlideRefusal`, `LeavingLots`, the task-locals scan)
  reads the window through `RebaseNative.Window(0..3)`, which the masked slide narrows.
- **A slot is a rectangle of 256 m terrain cells**, half open. Every table has a whole number of elements per cell
  side (`mwm::Scale`): 1 cell and descriptor, 8 routing chunks, 16 blend tiles, 64 blocks of 4 m.
- **Gate** (`mwm::ArmVerdict`, `AtlasRebaseMask`): slot id from 1 (`-91`), a live terrain grid (`-92`), the rectangle
  inside it (`-93`), one extra shift over it, that is one slot (`-94`), and the whole grid only (`-95`,
  `mask-pass-unbuilt`). A refused arm leaves nothing armed. World quit disarms. `Mask=0`: `-90`, no line, no slide code.
- **What can be armed today is the whole grid.** No pass reads the rectangle, so the slide is byte for byte the
  release's [verified: no line of `Session`, `Slice`, `RouteApply`, `TtTables`, `R9Gate` is changed].

Passes, and what each needs before `-95` can go (lines at this head):

| Pass | Whole-world code | With a mask |
|---|---|---|
| O, P, V, T items, M, L | `Apply(it, r.win[dir], ..)` `rebase.cpp:1062`, `Precheck`, `SnapItems`, `OwnerMarks` | nothing: they test `RunState::win`. `Session` (`rebase.cpp:3220`) sets `win` to the slot's metres: origin + 256 x the cell rectangle. Needs 8 routing chunks per terrain cell at the same origin [inferred; check `RF(wm+0xB4)` against the cell grid's origin in the gate] |
| Rt chunk table, colour index | `Rotate` `rebase.cpp:967`, `985`, `986` | `mwm::RotSub(t, tmp, 4, w, Scale(rect, 8), dcx, dcz)` |
| Rt column clear and restore | `Wrapped` in `ColumnClear` / `ColumnRestore` `rebase.cpp:426`, `436` | `mwm::Wrapped(Scale(rect, 8), x, z, dcx, dcz)` |
| Rt seam (R-3) | `SeamCompact` `:966`, `SeamRestore` `:973`, `SeamScan` `:974` | the dropped column is the rectangle's, not the table's. Not read here. MW-7 adds "restore only to a tile live in the same slot" |
| Rt G keys | `GkErase` `:979`, `GridApply` `:982`, `:984` | key remaps of chunks inside the rectangle only. Not read here |
| Rt G cells, layers, trees | `TtGrid` `rebase-tt.inl:86` (called `rebase.cpp:988`) | `RotSub` with `Scale(rect, 64)`; G's row has a padding column, so the whole-grid call must pass the whole row to equal `TtRot`. The four tree walks add one index delta to every node: each needs the rectangle test |
| Rt world-lot tree, polygons, lot entries | `UhApply` `:989` | docs/049 §6.1: the tree step at depth levels - 9 with `mwTreeHighEntries`. Not started |
| T terrain tables (R-8) | `TtTables` `rebase-tt.inl:120` (called `rebase.cpp:1069`): `TtRot` x 6, the descriptor adds, the road keys, `g_ttShift`, `TtModels` | `RotSub` per table (1, 64, 16 elements per cell), the adds on the rectangle's descriptors only, `MkShiftStep(cols, rows, rect, dx, dz)` instead of `g_ttShift +=`, the models of the rectangle's cells only |
| R-9 gate and build | `R9Plan` `rebase-strip.inl:255`, `R9InLeaving` `:259`, `rebase.cpp:1193`, `1199`; `R9Plan` in `rebase-strip-pre.inl:167` | `mwm::StripPlan(cols, rows, rect, dx, dz, shift, ..)` with shift = `g_ttShift` + the slot's extra (`mwm::ShiftOf`); `mwm::InLeaving`. The grid half (`R9GridOf`, the type map and blend moves) sizes a region as the whole grid: not read here |
| R-9 follow-ups | `WrReenterPlan` `rebase-strip.inl:267`, `SeaStep` `rebase-strip-step.inl:53`, the split set `R9SplitShapes` | held roads and ponds, sea tiles and split shapes of the rectangle only. Not read here |
| Rd (script) | `Rebase.Walk` with the native window | follows the window; the typed walk's range test is the window test [inferred, not read] |

- **R-9 bounds** (the rollback fix `d31d615`, kept): `StripPlan` puts every entered place (x, z) inside the rectangle,
  so inside the grid, and refuses a rectangle outside the grid or a step that is not whole cells. `R9One` must go on
  asking EA's builders by (e.x, e.z). The rollback place (ox, oz) lies one step outside the rectangle: with a mask
  that can be another slot's guard cell, so it goes to the cell's own fields only [verified in the self-check: bound].

## 3. Per-cell site H (blocker 4)

- **The table holds the extra on top of `g_ttShift`**, not the whole shift [our choice]. A whole-window slide never
  touches it; with no masked slide there is no table and site H gives what it gave before [verified, self-check
  through `R7Site` with a fake stack].
- Site H: centre - `g_ttShift` - `ShiftAt(centre)`. The cell is found by the centre, `>> 8`; a negative centre or
  one past the grid gets 0.
- `MkShiftStep` makes the table at the first masked step. `TtReset` hides it (and disarms). The buffer is freed by
  the next table, not by the reset: a key site on another thread may hold the pointer.
- **Open**: the R-7 sites A-G take the source from the per-cell side table `R7Ent` (set by `R9One` and `R7Moved`), so
  they follow a masked step once pass T and R-9 are masked [inferred]. Re-homing a slot to another rectangle (MW-7)
  must move its extra with it.

## 4. Busy per slot (blocker 5)

- `Rebase.SlideSlot` = `MultiWindowNative.Mask(-1)`: the armed slot when its rectangle is part of the grid, else 0.
- `MwBudgetCore.Inputs.BusySlot`: that window takes no optional step (no grow, no first sizing, no shrink of its
  tier or of the camera's render radius) and `TryCut` answers no. Required tiers are served. The other windows go on.
- The tracker task samples during a slide of one slot; any other running command stops the sample, as before.
- **Our choice**: a slide of the whole window answers slot 0 and holds every slot through the old path
  (`Rebase.Busy`). So nothing changes until a part of the grid can be armed.
- **Open**: during a slide of one slot the tracker still reads that slot's Sims, whose positions step with the slide:
  it should hold that location as it is until the slide ends [inferred; only logging depends on it today].
- **Open**: the slot stays busy only while the hub command runs. A background strip (`StripBackground`) outlives the
  command; `RebaseNative.Window(17)` (strip cells pending) should hold the slot too once strips are per slot.

## 5. The R-1 line (blocker 6)

**Our choice**: the R-1 line keeps its format, `{"atlasRebase":2,"key":..,"ticks":..,"witness":..,"shift":[x,z],
"epoch":..,"stash":..,"r6":..}`. The slots stay in `<key>.slots.jsonl`, joined by the key and the clock.

- Why not an array in the R-1 file [verified, `rebase-wr.inl:163`, `rebase-p3.inl:470`]: `<key>.rebase.jsonl` already
  has a key `"slots"` (the `atlasWindow` line, a string of the region of every terrain cell), and the readers find a
  field by name anywhere in a line (`strstr` on `"shift":[`, `"epoch":`, `"ticks":"`). Slot objects there could be
  read as another field. Folding them in needs a parser, not a format string.
- `off` of a slot = its extra shift in whole cells on top of the R-1 `shift` (the site H table's number). A single
  window that slides has `off` 0 and `moved` 0: the line of today, byte for byte.
- Built: a line with `moved` 1 is placed only when the R-1 window of this save is in place (`Window(31)` on, session
  not damaged); else the verdict is *missing (moved slots without the R-1 window of this save)*.
- **Open**: nothing writes `moved` 1 or a non-zero `off` yet (the writer needs the tracker's slots mapped to cell
  rectangles and `mwm::ShiftOf`); the DAMAGED verdict still refuses no save (mw-next-1204.md §4).

## 6. `InSameSlot` (MW-10)

- **Callers** [verified]: `PagedLots.SameSlot` in the four distance rules: a household Sim within FarM
  (`PagedLots.cs:765`), the camera within FarM (`:766`), a routing Sim within FarM (`:782`), a household or unknown Sim
  within FarM (`:1680`). The slide's leaving-lot rule reaches the first three through `PagedLots.Refusal`.
- **Why these and not the slide's own tests**: the slide tests positions against its window, which the mask narrows.
  A distance has no window: once slots are packed side by side, a Sim of another slot can be 300 m away in EA metres
  and nowhere near in the Atlas world.
- **Our choice** (owner question 4 of mw-next-1204.md): the predicate answers true until a masked slide has moved
  content (`Table.Moved`, read from `Mask(-3)`: the site H table exists). Before that the rectangles lie in one real
  world and a lot between two of them is in no slot yet really is near a household Sim.
- **The same fault elsewhere, not changed** (each is a distance or a nearest pick across what will be slots):
  `HouseboatGuard.Near` (called beside each rule above; it is gated by the same `SameSlot` test there, not inside),
  the stream lane's `RecloudFarM` and tile page-out distances, `Rings` and fog distances from the camera, `Predict`
  viewer distances, `LongRoute` goal tests, and EA's own H1-H6 of docs/049 §3.5. None is reached with one window.

## 7. Switches

| Key | Default | On |
|---|---|---|
| `[MultiWindow] Mask` | 0 | the hub command `rebase mask <slot> <i0> <j0> <i1> <j1>` / `rebase mask off` and `MultiWindowNative.Mask` reach the slide's gate. Needs `[Rebase] Enable=1` for a terrain grid. Line at start: `atlas:mw mask on (Mask=1): ..` |

| `[MultiWindow] MaskProbe` | 0 | TEST ONLY, beside `Mask=1` and `[Rebase] WorldLotTree=1`: the hub command `rebase mask probe` runs EA's node maker and release once on the live planner and counts the real trees (§17.3). No tree is written. Line at start: `atlas:mw mask probe on (MaskProbe=1, TEST ONLY): ..` |

No other key. `atlas:mw native` is 8 since the sixth step (7 before it, 6 before MW-2), 10 internal calls (was 9). The start line is unchanged (`rebase=30`).

## 8. Checks

| Check | Count | Mutants |
|---|---|---|
| `native/atlas/test-mwmask` (`node tools/selftest/mwmask/run.ts`; new: the first mutation run on a native header) | 41 | 33 / 33 |
| `tools/selftest/multiwindow` | 152 (was 143) | 55 / 55 (was 46) |
| asi `AtlasRebaseSelfCheck`, `SelfCheckMask`: the core against the live `Rotate`, `TtRot`, `Wrapped`, `R9Plan`, `R9InLeaving`, `R7Site`, and the arm gate | 1072 (was 1045) | - |
| asi `AtlasSelfCheckMultiWindow` | 18 (was 16) | - |

The equality checks are the MW-2 self-check of docs/049 §11 ("against the whole-world slide on a full-Q rect"), plus
one step more: a rectangle gives what the whole-world function gives on that rectangle taken out as a world of its own.

## 9. Gates

Run here at the code head `61ac761` with `S3M_ROOT` = an s3 checkout at `afda8177`. The game was not started.

| Gate | Result |
|---|---|
| native `native/atlas/build.cmd` (/W4 /WX) | built |
| managed `node tools/build-mod.ts` | built |
| `tools/selftest/*` (25 with a `run.ts`, and `readable`) | all PASS; multiwindow 152 checks and 55 / 55 mutants, mwmask 41 and 33 / 33, rebasewalk 152, slidepark 54 and 13 / 13 |
| `native/atlas/test-*` (8, `test-mwmask` new) | PASS (longroute 121 checks) |
| asi rebase self-check, four ini states | PASS 1072 (was 1045) |
| asi meta scope `AtlasSelfCheckScope` | PASS, 15 self-checks, 1157 guarded globals (was 1128), 0 leaks |
| asi multi-window | PASS 18 (was 16) + isolate 24 |
| `icall-guard-check` | PASS |
| `selfcheck-standdown-check` | PASS (11 sites) |
| `swap-target-check` | PASS (1043 targets) |
| `log-formats diff` against `8f8713d` | +4 added (the three `atlas:rebase mask:` lines and `atlas:mw mask on`), 0 removed, 0 changed |
| queue rules (2080 scanned) | 0 break |
| total | 43 gates, 0 failed (first written as 44: a miscount, corrected in the second step) |

Not run: the terrainopt oracle and `shape-rows-check` (they need a game copy), as on the combined build. After the
last commit both halves were built again; read the commit field from the start line, do not copy it from here.

## 10. Game jobs (none run)

Baseline as every job: s3 current builds, Apex with its bridge (Bin state `apex`), atlas.asi and atlas.package of this
head. FAIL on `RESULT FAIL`, `damaged`, `MISMATCH`.

| Job | Setup | Expected lines | Pass |
|---|---|---|---|
| M1 off arm | job A of atlas-all-1204.md §3 (`AtlasSlide4096`, slide J1), `Mask=0` | `atlas:mw native 7 (..), 10 internal calls registered`; no `mask` line | slide lines, hashes and `Strip cost:` fields equal to the same job on `8f8713d` (compare inside one run pair); `scriptErrorsMax: 0` |
| M2 whole grid armed | as M1 with `[MultiWindow] Track=1 Budget=1 Mask=1`; before the slide `rebase mask 1 0 0 16 16` | `atlas:mw mask on (Mask=1)`; `atlas:rebase mask: slot 1 armed, cells x [0, 16) z [0, 16) = the whole 16 x 16 grid`; `hub: RESULT CHECKED rebase mask: slot 1 armed ..`; then the slide's lines as M1 | the slide passes as M1; `terrain bytes:` and strip hashes equal M1's; the budget line shows no held window (slot 0) |
| M3 refusals | as M2: `rebase mask 1 2 2 11 11`, `rebase mask 1 0 0 17 16`, `rebase mask off`, then a slide | `mask: REFUSED mask-pass-unbuilt: slot 1 cells x [2, 11) z [2, 11) of a 16 x 16 grid; nothing armed`; `REFUSED mask-rect`; `RESULT CHECKED rebase mask: off` | codes -95 and -93 in the hub results; the slide after them is M1's |
| M4 site H untouched | M1 with `[Rebase] TerrainSlide=1`, two slides and a save | `R-8 counters at ..: site H key builds N, terrain shift (..)` | N > 0 and terrain loads after the slides as on `8f8713d` (no missing cell mesh): the lookup adds 0 |
| M5 same-slot callers | job D of atlas-all-1204.md §3 (`SameSlot=1`, two locations) plus one `p1` page-out of a lot between them | `atlas:mw sameslot table 2 slots ..` at step B; at world quit `atlas:mw sameslot quit asked=N no=0 ..` | N > 0 (the pager asks), `no` stays 0 (nothing moved), the page-out is refused or allowed exactly as with `SameSlot=0` |

## 11. What remains for MW-2

In order; each step can ship behind `Mask` and lifts `-95` only when all are in. **Steps 2, 3, 4 and 6 were done in
the second step (§13), step 1 in the third (§14), the plan half of step 5 in the fourth (§15), its apply half in the
fifth (§16), step 7 and the guard step in the sixth (§17); left is the list of §17.5.**

1. `Session`: `win` from the armed rectangle; the gate check of the routing origin against the cell grid; and
   `IcWindow(0..3)` answering that same rectangle, which is what makes the script half follow (not built: with the
   whole grid armed the two are equal).
2. Pass Rt: `RotSub` and `Wrapped` at the five sites of §2; then the seam, `GkErase`, `GridApply` and `TtGrid` with
   their trees (each needs its EA layout read again for the rectangle test).
3. Pass T: `TtTables` on the rectangle, `MkShiftStep` for the shift, the models of the rectangle's cells.
4. R-9: `R9Gate` and the prebuild on `StripPlan` / `InLeaving`; the grid half per rectangle; `WrReenter`, sea, split.
5. The world-lot tree step at depth levels - 9 (docs/049 §6.1, `mwTreeHighEntries`). Not started, the largest piece.
6. A masked run in the asi self-check on the fake world of `SelfCheckP2`: a rectangle's slide equal to the
   whole-world slide of a world that is that rectangle; then the round trip job of docs/049 §11 (hashes).
7. The script half: who arms (MW-7's cut and the slide driver per slot), the strip-pending part of Busy, the sidecar
   writer's `off` and `moved`.

## 12. Found on the way

- **No bug found in the slide code read.** One fault of our own, fixed before its commit: the multi-window
  self-check used slot id -3 as its "bad id" example, which the next commit made a read operation.
- **Bash heredocs and backslashes**: a mutant text with `\'` lost its backslash on the way through a heredoc (a broken
  `run.ts`, caught by the run). Scripts with backslashes go through a file tool.
- `tools/selftest/mutate.ts` is C# only. `tools/selftest/mwmask/run.ts` does the same for a native header through
  `test-mwmask\build.cmd <dir> <tag>` (exit 3 = the mutant did not compile, which fails the run).
- **Second step**: a chunk table that does not fit the armed grid stood still while the others moved and pass Rt
  still answered 1 (our own hole, `2b8d5fd`). R-8 fails such a table in `TtRotIn`, R-9 in `StripPlan`; the sea and
  the re-entry use no table rectangle.

## 13. Second step (2026-12-04, later): the table passes read the armed rectangle

Head `fd312a4` was pushed; this step is seven commits on top, not pushed. Still build only. The gate is unchanged
(`-95` for part of the grid), so nothing here runs in a game yet; it runs in the self-check with the mask set by hand.

### 13.1 The mechanism

- `MkTab(w, h, &rect)` (`rebase.cpp`): the armed rectangle in a table's own elements, the scale found from the
  table's width (8 chunks, 16 blend tiles, 64 blocks a cell side; G's padding column falls outside every slot).
  It answers **no** without a mask and with the whole grid armed, and then every function below runs the code it
  ran before [verified: each change is a branch on it, or a helper that falls back to the old function].
- `MkKeyIn` / `MkPtIn`: is a keyed entry (linear index) or a point the slot's? Undoing a step (`g_mkBack`: the way
  back of a round trip, the rollback) it counts where the step puts it, so a key that left the rectangle's index
  range comes back. This leans on the guard: nothing else stands within one step of a slot [inferred].
- `MkGateExtra` / `MkSlotShift` / `MkTtShift`: the slot's frame = the whole grid's shift + the slot's extra as it
  stood at the gate (read at the first ask of a run, before pass T steps the site H table).
- `g_mkForce`: self-check only. Every pass takes the rectangle path with the whole table as the rectangle.

### 13.2 Per pass

| Pass | Commit | With a mask for part of the grid |
|---|---|---|
| Rt chunk table, colour index, column clear | `013742b` | `RotateTab` (RotSub inside the slot's chunks); `Wrapped`, `DroppedChunk`, `NearDropped` test the slot's own entered and leaving strip, so `ColumnClear`, `SeamCompact`, `GkCount` and `GkErase` follow without a change of their own |
| Rt seam | `013742b` | a stashed record is filed in the slot's frame (`MkSlotShift`); `SeamRestore` gets the slot's frame after the step. `SeamScan` stays a scan of the whole graph |
| Rt G keys | `013742b` | `GridApply`: only the slot's shoreline keys, reverse-map copies and blocked cells take the step. Part of an ordered tree cannot be re-keyed in place, so the slot's shoreline nodes are unlinked and linked again at their new keys with EA's own primitives (`ShoreAddIn`, as `GkErase` / `GkReinsert` use them); when every key is the slot's they are added in place, as before |
| Rt, a table that does not fit | `2b8d5fd` | the pass answers 3 and the run rolls back |
| R-8 tables | `8503adb` | `TtRotIn` per table; descriptor adds for the slot's cells; road keys go round the slot; the grid's own rectangle and `g_ttShift` stand; the step goes into the site H table (`MkShiftStep`); only the models of the slot's cells are written (`TtState::mcell`, `TtModelShift`) |
| R-8 in pass Rt (`TtGrid`) | `8503adb` | G's cells and layer grids rotate inside the slot; tree cells, key copies, lot shorelines, body seeds and polygon points move when they are the slot's |
| R-9 gate | `147299c` | `R9Plan` through `mwm::StripPlan` on the rectangle with the slot's terrain frame; `R9InLeaving` the slot's leaving strip; `R9ModelSwap` with the slot's model shift. The grid half, `R9One`, `R9Check` and `R9Undo` work per planned cell: no change. No strip is built ahead or taken (`StripPrebuild`) while part of the grid is armed |
| re-entry | `6dd69ae` | `WrReenterPlan`: the frame is the slot's terrain frame after the step. Which entries come back follows from the plan |
| sea | `0d10603` | `SeaStep`: a main tile over another slot's ground is left; a tile's source is looked for among the slot's tiles; the horizon tiles are still rebuilt |

### 13.3 Proof

- **Whole grid = the release pass.** `AtlasRebaseSelfCheck` runs the whole self-check a fifth time with `g_mkForce`
  (`self-check run 5: the masked passes forced on the whole grid`). Every check that states what the whole-window
  slide gives (the seam and G checks, the R-8 round trips and its one-way comparison with a world built at the
  shifted origin, the R-9 gate, build, background build and prebuild) passes through the rectangle code: 1112 of
  1112. Limit: in that run a key walk takes every key (`MkKeyIn` answers yes), as the whole-window pass does, so the
  key tests themselves are proved by the two-slot checks, not by run 5. The sea has no forced path; its check arms a
  slot that holds every tile and gets the whole window's set.
- **One slot alone, the other untouched** (two-slot fakes, the mask set by hand):
  - `SelfCheckMaskRt`: 16 x 8 chunks, the west 8 x 8 step 2 chunks. Chunk table and records of the east slot byte
    for byte; the seam compacts what the slot compacts as a world of its own; the whole-graph scan finds no bad
    reference; the rollback restores. G: a step that makes the west keys jump over east keys (tree in order
    again), the reverse map, the blocked buckets, a key that leaves the rectangle and returns, the one-way erase.
  - `SelfCheckMaskTt`: the 4 x 4 cell fake of `SelfCheckTt` as two slots of 2 x 4. Nine tables equal their snapshot
    rotated inside the slot; descriptors, models, road keys, the site H table, G's trees; a step of the other slot
    leaves this slot's entries alone; the inverse restores the terrain hash of the gate.
  - `SelfCheckMaskR9`: the same fake with EA's builders faked: gate, the item pass with the slot's window, R-8, the
    strip built and checked, the east slot's cells, descriptors and source keys as before, the rollback.
  - re-entry (in `SelfCheckWr`) and sea (in `SelfCheckSea`): 3 and 4 checks.
- Asi rebase self-check 1072 -> 1112, five runs. No change to `mwmaskcore.h` (41 checks, 33 mutants as before).

### 13.4 Our choices in this step

- The primitives carry the mask (`DroppedChunk`, `Wrapped`, ..), not each caller: fewer places to forget.
- One table for both frames: a slot's extra is the same for the window and the terrain, and it is stepped in pass
  T. So **a masked slide needs R-8 active** (`TerrainSlide=1`, whole cells); `Session` must refuse it otherwise.
- A round trip moves a slot's keys by the plain delta, out of the rectangle's index range and back, as the
  whole-window pass does at the window's edge (so the whole-grid case is equal to it); the tables wrap inside.

### 13.5 Still whole-world, or not read (the gate must keep `-95` until these are in)

**Items 1 and 2 were done in the third step (§14); the list as it stands now is §14.4.**

1. `Session`: `win` and `IcWindow(0..3)` (§11 step 1). The item passes and the script half follow from it.
2. `Session`'s commit steps `g_shift` for the whole window (`rebase.cpp`, `g_shift[0] += dx`): a masked slide must
   leave it. Its refusals to add: a mask for part of the grid without R-8 active; **any whole-window slide while a
   slot has an extra** (the site H table is live): `R9Plan` and the seam would use one frame for cells of two.
3. `UhApply` in pass Rt: the world-lot tree, footprint polygons, lot entries (docs/049 §6.1). Not started.
4. Not read for the mask: `StripBackground` (`rebase-strip-bg.inl`: the pending-cell height answers), the split
   shape set (`R9SplitShapes`), `rebase-pageshift.inl` (pages written before a slide), the UH passes for effects,
   scene maps and fog, the Rd walk's window, the task-locals scan.
5. `SeamRestore` tries every stashed record with the sliding slot's frame; a record of another slot is kept out
   only by the identity test (same chunk, same offset, same bytes) [inferred: sound, not proved for two slots whose
   frames are equal].
6. `MkKeyIn` undoing a step, and the horizon sea tiles, lean on the guard round a slot being empty and at least
   one step wide: the gate should refuse a step larger than the guard.

### 13.6 Gates of this step

Run at the code head `2b8d5fd` with `S3M_ROOT` = an s3 checkout at `afda8177`. The game was not started.

| Gate | Result |
|---|---|
| native build (/W4 /WX), managed build | built |
| `tools/selftest/*` (25 with a `run.ts`, and `readable`) | all PASS; multiwindow 152 and 55 / 55 mutants, mwmask 41 and 33 / 33 (both as before: this step changed no pure core) |
| `native/atlas/test-*` (8) | PASS |
| asi rebase self-check | PASS 1112 (was 1072), **five runs** (run 5: the masked passes forced on the whole grid) |
| asi meta scope | PASS, 15 self-checks, 1438 guarded globals (was 1157: a fifth rebase run), 0 leaks |
| asi multi-window | PASS 18 + isolate 24 |
| `icall-guard-check`, `selfcheck-standdown-check` (11 sites), `swap-target-check` | PASS |
| `log-formats diff` against the pushed head `fd312a4` | +3 added (`ERROR pass Rt: a routing table ..`, the two `self-check run 5` lines), 0 removed, 0 changed |
| queue rules (2080 scanned) | 0 break |
| total | 43 gates, 0 failed |

### 13.7 Game jobs

None new can run: no part of the grid can be armed. M1-M5 of §10 stand, on this head; M2 (the whole grid armed) is
the one that must show the same slide as M1 now that the passes carry the branches. Add to M1 and M2: the start
log holds no `ERROR pass Rt: a routing table .. does not fit` line.

## 14. Third step (2026-12-04, night): `Session`'s window and commit

Items 1 and 2 of §13.5, two commits on `f4fe625`: `0a96409` and `06c7f8e`, not pushed. Still build only. The arm
gate is unchanged (`-95` for part of the grid), so nothing here runs in a game; it runs in the checks with the mask
set by hand. **Nothing armed, or the whole grid armed: the slide is the release's** (§14.3).

### 14.1 Built

| Item | Commit | What |
|---|---|---|
| 1 window | `0a96409` | `MkWin` (`rebase-mask.inl`): the whole routing window, or with a mask for part of the grid the armed slot's cells in metres (`mwm::SlotWin`). `Session` and `IcWindow(0..3)` both call it, so the item passes and the script's `Box()` test one box. The slide's gate: the routing graph must be the cell grid, 8 chunks a cell side from the origin 0 (the cells are counted from 0: R-9's places, and the window restore's `wr-world-origin`). Else `RESULT REFUSED mask-not-cell-grid`, result -96. `Session` keeps `all`, the whole routing window, for what tests the world's extent |
| 2 commit | `06c7f8e` | `MkShiftCommit`: a slot's slide leaves `g_shift` (its step stands in the site H table since pass T). `MkPartGate`, asked after R-8's gate: `mask-needs-terrain`, -98, for a part mask when R-8 is not active for this step. `MkWholeGate`, asked at the window: `mask-slot-moved`, -97, for any whole-window run while a cell's extra is not 0 (`mwm::AnyExtra`) |

Our choices: results -96 to -98 are new numbers (the script half reads them as any refusal; it does not name them
yet). A slot back home (extra 0, the table still live) does not block the whole window. The identity run (0, 0) is
refused with a moved slot too. `g_epoch` steps with a slot's slide as with any one-way slide; the R-1 line holds the
whole window's shift only (§5).

New log lines (5): the three `RESULT REFUSED mask-..` lines, `mask: slot N slides alone: its window is ..` at the
gate, `mask: slot N slid alone by (dx, dz): the window shift stands, the slot's extra is (ex, ez)` at the commit.

### 14.2 Found on the way

**The run's window was taken for the whole grid** [verified; every place that reads `win`, `r.win[..]` or
`g_r.win[..]` was looked at]. With a slot's window:

| Place | What it did | Now |
|---|---|---|
| `TtShape` (R-8's gate: `r8-cell-outside-window`) | would refuse every slide of a slot | `TtGate` gets `all` |
| `MkPtIn` (G polygon points, our second step) | counted from the window's corner: a point of a slot that does not start at the grid's west or north edge was never the slot's. The second step's fakes slide the west slot under the whole fake window, so they passed | counts from the grid's origin (0 by the gate); check added |
| `R9SplitShapes` (G-621) | took every cell outside the window for a leaving cell: every cell of the other slots, whose shapes left pass P | under a part mask the cell must stand in the window; check added. It is off the list of §13.5 item 4 |
| vacated-range scan (`VsArm`, `VsStep`, `[Rebase] VacatedScan`) | holds every cell against `g_shift` and every pond and road against the box: after a slot's slide it would set damaged | not armed after a slot's slide. **Open**: the cell test with the per-cell extra, the whole box |
| `UhTreePlan` (`lox` from `win.x0`) | the world-lot tree is planned from the slot's corner | **open**, part of item 3 |
| `LotAudit` | a log line: lots leaving the slot's window | left |

The item tests (`Apply`, `Precheck`, `OwnerMarks`, `RootOut`, the pond range net, `TlGate` / `TlCommit`, `UhRoutes`,
`UhLoose`, the lot entries of `UhGate`, the split R-set) take the slot's window through `In` / `HeldIn` and need no
change [inferred from the call and the test of each; their bodies were not read in full, and only `Apply` runs on a
two-slot fake].

**The world-load entry kept the slots' extras and the armed mask.** `OnLoadWorld` resets `g_shift` and `g_ttShift`,
but the site H table and `g_mk` went only with the script's world quit (`TtReset`). A load that no world quit came
before would have kept the last world's extras: site H wrong, and with the new rule every slide refused. It calls
`MkHReset` now. The terrain shift is reset in these two places only [verified, grep]. No check of its own: the
hook's other steps touch EA state (`MkHReset` itself is checked).

### 14.3 Proof

- **Nothing armed, or the whole grid.** `MkWin` gives the release's four floats bit for bit (asi check: 200 random
  graphs, any origin and shape, both states). `MkWholeGate` and `MkPartGate` answer go with R-8 off, and
  `MkShiftCommit` steps `g_shift` (asi checks, both states). `R9SplitShapes` adds a clause that is true without a
  part mask. `MkPtIn` is reached only with a part mask. The forced-rectangle run (run 5) passes with the new checks
  in it: 1124 of 1124, five runs.
- **Pure core** (`mwmaskcore.h`: `SlotWin`, `AnyExtra`, `WholeVerdict`, `PartVerdict`): `test-mwmask` 55 checks (was
  41), 51 / 51 mutants (was 33): 8 on the window, 10 on the two refusals.
- **Glue** (asi self-check, 12 new checks: 1112 to 1124): the slot's window; the refusals and the commit on a two-slot
  table; the polygon point; the leaving shapes. Mutants of the glue, built and run by hand (three copies of
  `native/atlas`, the asi self-check on each): seven mutations, each failed the check written for it. Build A, five at once, five checks failed: `MkPtIn` back at the window's corner, `R9SplitShapes` without the clause, `MkShiftCommit` stepping always, `MkPartGate` taking R-8 for active, `MkWholeGate` without the table. Build B: `MkWin` ignoring the mask (2 checks). Build C: `MkWin` with the width for the height (the bit-for-bit check).

### 14.4 Still open (the arm gate keeps `-95` until 1 to 3 are in)

**The plan half of item 1 was built in the fourth step (§15); the list as it stands now is §15.4.**

1. `UhApply` in pass Rt: the world-lot tree, footprint polygons, lot entries (docs/049 §6.1), with `UhTreePlan`'s
   window. Not started; the largest piece.
2. The script half (§11 step 7): who arms, the slide driver per slot, the strip-pending part of Busy, the sidecar
   writer's `off` and `moved`. The 13 callers of `Box()` in `Rebase.cs` were not read one by one: the slide driver's
   edge distance (`Rebase.cs:517`) and `SlideParkCore.TakeDue` measure against the box, which is the slot's once a
   part mask is armed. Results -96 to -98 are not named there.
3. The guard: `MkKeyIn` undoing a step and the horizon sea tiles lean on an empty guard at least one step wide; the
   gate should refuse a step larger than the guard.
4. Not read for the mask: `StripBackground` (`rebase-strip-bg.inl`; `Session` still arms it after a slot's slide),
   `rebase-pageshift.inl` (pages written before a slide read `g_shift` without the slot's extra), the UH passes for
   effects, scene maps and fog, the Rd walk's window, the task-locals scan (it follows `IcWindow`), the vacated
   scan (§14.2).
5. `SeamRestore` with two slots whose frames are equal (§13.5 item 5) [inferred: sound, not proved].
6. `Session` on a fake world: its own lines (the two gates, the commit) are covered through the helpers they call,
   not by a run of `Session`, which reads EA's globals.

### 14.5 Gates of this step

Run at the code head `06c7f8e` with `S3M_ROOT` = an s3 checkout at `afda8177`. The game was not started.

| Gate | Result |
|---|---|
| native `native/atlas/build.cmd` (/W4 /WX), managed `node tools/build-mod.ts` | built |
| `tools/selftest/*` (25 with a `run.ts`, and `readable`) | all PASS (25 exit 0); mwmask 55 checks and 51 / 51 mutants; multiwindow 152 and 55 / 55, rebasewalk 152, slidepark 54 and 13 / 13 (as before); readable 9 |
| `native/atlas/test-*` (8) | PASS (mwmask 55, longroute 121). `test-longrouteuild.cmd` run by hand: exit 1 without `S3M_ROOT` in the environment, PASS with it [seen once each; the cause was not read] |
| asi rebase self-check | PASS 1124 (was 1112), five runs |
| asi meta scope | PASS, 15 self-checks, 1438 guarded globals (as before), 0 leaks |
| asi multi-window | PASS 18 + isolate 24 |
| `icall-guard-check`, `selfcheck-standdown-check` (11 sites), `swap-target-check` (1043 targets) | PASS |
| `log-formats diff` against `f4fe625` | +5 added (§14.1), 0 removed, 0 changed |
| queue rules (2080 scanned) | 0 break |

### 14.6 Game jobs

None new can run: no part of the grid can be armed. M1 to M5 of §10 stand on this head. Add to M1 and M2: the log
holds no `mask: slot .. slides alone` line and no `RESULT REFUSED mask-` line, and `window: shift` moves as on
`8f8713d`. When `-95` goes: a slot's slide with `TerrainSlide=0` (`mask-needs-terrain`); after a slot's slide that
passed, a whole-window slide (`mask-slot-moved`), and the same once the slot slid back (passes).

## 15. Fourth step (2026-12-05): the world-lot tree of a slot's slide, the plan half

Item 1 of §14.4, one commit on `4d2b4c7` (pushed): `fd14afd`, not pushed. Still build only. The arm gate is unchanged
(`-95`). **The item is not finished: this is the plan half** (the coordinator's cut for a piece too big for one
pass). What is left is §15.4.

### 15.1 Built

- **The step as planned values** (`mwm::TreeGeoOf`, `mwm::TreePlan` in `mwmaskcore.h`; `UhTreeMask` in
  `rebase-uh.inl`). The tree, its origin and its side stand, so the other slots' content stands. The slot's subtrees of
  256 m (depth d = log2(root side / 256)) move by the step: each child slot of a depth d - 1 parent that changes, and
  the parent link of each moved subtree root that is an internal node, becomes one `UhVal` (as it is, after the
  step). The existing writer does the rest: `UhApply` compares every value before it writes one, `UhVerify` checks
  the end values, `UhUndo` and a round trip's way back write the gate values. No allocation in the tree, no EA call.
- **`UhGate`** with a mask for part of the grid calls `UhTreeMask` in place of `UhTreePlan` (which moves the origin,
  that is every slot), and `UhPolys` gets the slot's window: a footprint level whose bounds have their centre outside
  it stands. The lot entries already tested the window.
- **Which cells move.** `in`: the tree cells wholly inside the slot. `touch`: the tree cells that reach into it. They
  differ when the tree's lattice is offset from the cell grid (the tree's min is `floor(rect - c)`, -1 on a world
  from 0, and UH-1 moves it with every whole-window slide). The cells between cross the slot's edge.
- **Refused, by name** (`RESULT REFUSED ..`, nothing written):

| Reason | When | Counted in the `UH-1 mask:` line |
|---|---|---|
| `mw-tree-shape` | c is not 1, the root side is not 256 x 2^d with d >= 1, a node of an unknown kind or another vtable on the path, an internal subtree root whose `+0x08` is not the node above it | - |
| `mw-tree-high-entries` | a cell of the slot lies under a leaf above depth d (an entry that covers 512 m or more) | `mwTreeHighEntries`: cells, not entries |
| `mw-tree-edge-occupied` | a cell across the slot's edge holds a subtree | cells |
| `mw-tree-leaving-occupied` | a subtree's place after the step is not the slot's | cells |
| `mw-tree-parent-missing` | a subtree moves under a depth d - 1 parent that does not exist | parents |
| `mw-tree-parent-emptied` | a parent is left with four empty children | parents |

New log lines (2): `UH-1 mask: slot N, tree ..` per tree at the gate, and `UH-1 mask counters at ..` at world quit
(only once a slot slid alone).

### 15.2 Found on the way

- **A leaf has no parent link** [the leaf layout is verified in s3 docs/98 §3.1; not read again in the binary].
  docs/049 §6.1 and docs/022 §8.7.8 item 1 both said the step rewrites "the parent link `+0x08` of each moved subtree
  root". A leaf keeps its entry list at `+0x08`: written there, the link would destroy the list. Both places are
  corrected; the plan writes `+0x08` for internal roots only, and a mutant that writes it for a leaf is caught.
  No code had the fault: UH-1 never wrote a parent link.
- **`UhTreePlan` got the slot's window since §14** (the open line of §14.2): with a mask it is not called any more.
- **Still against the whole table**: the three chunk range nets of UH-3 (`uh3-anchor-dropped`, `uh3-portal-dropped`,
  `uh3-edge-key-dropped`) test the routing table's bounds, not the slot's chunk rectangle. Open (§15.4).

### 15.3 Proof

- **Nothing armed, or the whole grid.** Every new line sits behind `MkPart()`: `UhGate` calls `UhTreePlan` and passes
  no window to `UhPolys`, as before. The forced-rectangle run (run 5) does not reach the tree code (it forces the
  table passes, not `MkPart()`); it passes with the new checks in it, 1132 of 1132, five runs. One asi check runs
  the same gate call on the same nodes without a mask: the origin moves, no node is written, every footprint moves.
- **Pure core**: `test-mwmask` 80 checks (was 55), 78 / 78 mutants (was 51): 27 on the tree. Directed two-slot cases
  (8 x 8 cells, two slots of 4 x 8): a step across two parents with one internal and three leaf roots, the east
  slot alone, a step south, each refusal; and 400 random trees, slots, offsets and steps: 81 plans go and move
  something, each checked cell by cell against the map before (the slot's cells hold what stood one step before,
  every other cell is as before, every internal root points at the node above it, no leaf's list is written) and
  written back to the same bytes; 61 need a parent made, 20 leave one empty.
- **Glue** (asi self-check, 8 new checks: 1124 to 1132), a two-slot fake through `UhGate`, `UhApply`, `UhVerify`
  and `UhUndo`: the west slot's step (7 values, the east nodes and footprint stand), the east slot's (its subtree and
  its footprint polygon), the rollback, four refusals by name. Glue mutants built by hand: three mutations in two copies of `native/atlas`, each failed checks written for it. Build D: the polygon filter inverted and the plan's refusal ignored (4 checks, among them the gate's count and the refusals by name). Build E: `UhGate` calling `UhTreePlan` under a mask (4 checks).

### 15.4 Still open (the arm gate keeps `-95` until 1 to 4 are in)

Item 1 was built in the fifth step (§16); the list as it stands now is §16.5.

1. **The apply half of the tree step.** Make a missing depth d - 1 parent (and the nodes above it) with EA's node
   maker on the split path, `0x628B70` [inferred name; its arguments and allocator are not read], and collapse a
   parent left empty as EA's insert does (the release `0x664CE0`). Then the two refusals `mw-tree-parent-missing` and
   `mw-tree-parent-emptied` go. Until then most real steps are refused (the random run: 81 go, 81 not). The planned
   values stay as they are: only the cases the plan refuses today need the calls. A parent left empty may be harmless
   (EA's walk reads a null child as empty space) [inferred, not relied on].
2. **Entries above the 256 m level** (`mw-tree-high-entries`): docs/049 §6.1 re-inserts such a footprint with EA's
   per-object re-make `0x8334A0`. Not built; none is expected on the world lot [inferred, docs/049].
3. **The script half** (§14.4 item 2, unchanged). New for it: which cells must be empty before a slot's step. The
   plan refuses a subtree in a cell whose place after the step is not the slot's, and with an offset lattice the
   last tree cell of the slot holds the last metre of the column before the guard: the cut must empty it.
4. **The guard** (§14.4 item 3, unchanged).
5. UH-3's three chunk range nets against the slot's chunk rectangle (§15.2).
6. Cached search cells: s3 docs/98 §3.2 keys a cell by (ix, iz, depth) with the node's pointer. A slot's step moves
   subtrees to other indices. UH-1's half-root step does the same to every cell and passes its jobs after EA's pin /
   unpin flush [inferred: the flush drops them; settle with a route across a slot after its slide].
7. Not read for the mask (§14.4 item 4, unchanged), `SeamRestore` (item 5), `Session` on a fake world (item 6).
8. `uh2-fp-shared` refuses a one-way slide for a shared footprint of any slot, not only the sliding one.

### 15.5 Gates of this step

Run at the code head `fd14afd` with `S3M_ROOT` = an s3 checkout at `afda8177`. The game was not started.

| Gate | Result |
|---|---|
| native `native/atlas/build.cmd` (/W4 /WX), managed `node tools/build-mod.ts` | built |
| `tools/selftest/*` (25 with a `run.ts`, and `readable`) | all PASS (25 exit 0); mwmask 80 checks and 78 / 78 mutants; the others as before |
| `native/atlas/test-*` (8) | PASS (mwmask 80, longroute 121; `S3M_ROOT` set) |
| asi rebase self-check | PASS 1132 (was 1124), five runs |
| asi meta scope | PASS, 15 self-checks, 1453 guarded globals (was 1438: three counters in five runs), 0 leaks |
| asi multi-window | PASS 18 + isolate 24 |
| `icall-guard-check`, `selfcheck-standdown-check` (11 sites), `swap-target-check` (1043 targets) | PASS |
| `log-formats diff` against `4d2b4c7` | +2 added (§15.1), 0 removed, 0 changed |
| queue rules | 2080 scanned, 0 break |

### 15.6 Game jobs

None new can run: no part of the grid can be armed. M1 to M5 of §10 stand on this head, with the lines of §14.6;
add: no `UH-1 mask` line in M1 and M2. When `-95` goes: a slot's slide on a world with `WorldLotTree=1`, the
`UH-1 mask:` line per tree with its counts, then a route across the slot (item 6 of §15.4).

## 16. Fifth step (2026-12-05, later): the world-lot tree step, the apply half

Item 1 of §15.4, one commit on `06e8960`: `691e37d`, not pushed. Still build only; the game was not started. The arm
gate is unchanged (`-95`). EA's node maker and the way EA takes an emptied node out were read in the binary; the two
refusals `mw-tree-parent-missing` and `mw-tree-parent-emptied` are gone wherever EA's two calls are found.

### 16.1 Read in the binary

`TS3W.exe` Steam 1.67 (the installed copy, 14 510 400 bytes), capstone, 2026-12-05. No Ghidra instance was running
(the bridge answered with none), and none was started beside the running game test. **[verified]** = the bytes were
disassembled and read here; **[inferred]** as marked. The image is the Steam 1.67 one: `tools/shape-rows-check.ts`
passes on it with the nine new rows (210 rows, 0 off). No fake-world run can settle these: EA's pool exists only in
the game (§16.7).

| What | Read | Mark |
|---|---|---|
| Node maker `0x628B70` | One stack argument, where the node goes (`ret 4`); `this` is not read (EA passes the planner `[tree+0x20]`). Takes 0x1C bytes from `0x667990`, sets vtable `0xFEC0C0`, `+0x04` = kind 1 with every other bit below the count clear, count `+0x07` = 1 at return, parent `+0x08` = 0, four children 0. Two callers: the split in the insert (`0x6655BD`) and the tree's load from a stream (`0x6650E0`, in `0x665090`) | verified |
| Its allocator `0x667990`, free `0x6679D0` | A pool of fixed blocks, object `[0x11CF430]`, free list head at `+0x10`: take pops the head (and grows the pool through `0x4E42F0` when it is empty), free pushes. The size argument is not read. One caller each (the maker; the node's `0x628A40`): internal nodes have this pool to themselves. No count of blocks in either | verified |
| A leaf | Made by `0x627470`: 0x14 bytes from `0x667920`, another allocator | verified call, its body not read |
| Child setter `0x668BC0` | thiscall on the parent, (k, child): an internal child gets `+0x08` = the parent; an internal old child gets `+0x08` = 0; when they differ the child's count goes up, the slot is written, the old child's count goes down and at 0 its vtable slot 0 runs with 1. Nine callers | verified |
| Release `0x664CE0` | thiscall on a slot: empties it, takes the node's count down, at 0 sets it to 1 and calls vtable slot 0 with 1 = `0x628A40`: destructor `0x668B70` (releases the four children it finds), then the pool free | verified |
| How EA takes an emptied node out | Insert `0x6653A0`: after the four recursive inserts into an internal node, when none stored and its four children are 0 (`0x66571D`): child setter (k, 0) on the cursor's parent, or root `[tree+0x24]` = 0; then `0x625560` and the release. Remove `0x666010`: the same when the four child cursors are empty after the recursion (`0x666237`); an emptied leaf leaves its slot the same way (`0x66614A`). `0x6657E0` merges four leaf children into one leaf. So no internal node without a child is left | verified |
| Parent links | The maker leaves 0; the split writes the cursor's parent (`0x6655CF`) and the child setter writes it again. The root's stays 0 (the root is assigned by `0x664330`, a counted pointer store: the new node's count up, the old one's down and released at 0) | verified |
| Counts | None of nodes: the insert reads the tree's `+0x20` (planner), `+0x24` (root) and `+0x40` (levels) only. Of the two planner calls made when a node goes, `0x625560` empties the children of an internal node through the child setter, and `0xB9C560` is an empty function (`ret 4`) | verified |
| Levels | The insert does not split at depth `[tree+0x40]` - 1 (`0x665463`) | verified |
| `+0x04` bits 3-23 of an internal node | 0 from the maker; a loaded tree takes the low 24 bits from the stream (`0x6651AD`). The test `0x667960` has three callers, each reads the kind first: `0x66ACA1` and `0x669D59` skip an internal node; `0x66B76E` compares the kind with `bl`, which is 1 there, so it skips an internal node too (§45) | verified |
| Who holds the routing lock | EA's deferred inserts and removes run inside the pin / unpin flush, which the gate calls under `world+0x918`. That every user of the node pool holds it | inferred: not every caller was read; settle with the first game job (§16.7) |
| The count of a node in the tree | 1 after the flush (its parent's). A higher count only delays the free, as in EA's release | inferred |
| Cached search cells | EA's own collapse frees a node with no call to a cache (`0xB9C560` is empty). That no cached cell keeps the pointer of a freed node | inferred; item 6 of §15.4 stands |

Corrected with this: docs/049 §6.1 (`0x628B70` was "inferred name") and docs/022 §8.7.8 item 1 (it named the release
`0x664CE0` as the node constructor).

### 16.2 Built

- **`mwm::TreePlan` takes a maker and two node lists** (`mwmaskcore.h`). Without them it is the dry plan of §15: no
  node is made, the two cases are counted and refuse. With them: on the way down to a parent that does not exist,
  each missing node is asked from the maker once (a node made for one parent serves the next one under it) and gets
  two planned values, the slot above it (0 to the node) and its parent link (0 to the node above). After every make,
  each parent the step leaves without a child is taken out by two planned values (its slot to 0, its parent link to
  0), and so is each node above it left with none. A node that gets a made child stays; an empty node the step did
  not touch stays. Refused still: a maker that gives none (`mw-tree-parent-missing`), a made node that is not EA's
  fresh one or an emptied node whose parent link is not the node above it (`mw-tree-shape`), a root left empty
  (`mw-tree-parent-emptied`: the root's slot is the tree's; no step can reach it while a leaving subtree refuses).
- **`UhTreeMask`** runs the dry plan first, so a step refused for an edge, a leaving subtree or a high entry makes no
  node. Only a step that needs a node runs the whole plan, with EA's maker, under the routing lock. A tree whose
  levels `+0x40` leave no room above the 256 m cells is `mw-tree-shape`.
- **Who owns a node outside the tree: the run.** `UhApply` and `UhUndo` keep which values stand. At the run's end
  (`UhTreeEnd`, in `UhFree`, and at a refused gate) the nodes outside the tree go back to EA's pool through EA's
  release, under the routing lock: the made ones when the gate's values stand (refused, rolled back, or a round trip
  that came home), newest first, so the pool's free list is as it was; the ones taken out when the step's values
  stand. Only a node that stands alone goes (not in its slot, no parent link, no child); any other, and every one
  when the lock is not taken, stays allocated and is counted.
- **EA's two calls are checked on their own** (`kUhNodeSite`, nine sites, read only with `WorldLotTree=1`). A
  differing byte leaves them unset: every UH part stays as it is, and a step that needs a node is refused by the two
  old names.

New log lines (4): `UH-1 mask: tree ..: nodes made ..` per tree that needs one, `UH-1 mask: the run ends on ..` when
nodes go back, `UH-1 mask nodes at ..` at world quit, `UH-1 mask: EA's node maker and release are not used ..` at boot
on a mismatch. None is written without a mask for part of the grid, bar the last.

### 16.3 Found on the way

- **The 400 random trees were not the same trees in every build.** The generator of `fd14afd` drew two random
  numbers in one expression (the tree's offset, twice) and two in one argument list (the step). C++ fixes no order
  for either, and the compiler changed the step's order when `TreePlan` grew (run 8 of the 400: step (-1, 1) at
  `fd14afd`, (1, -1) after, the same tree geometry): the dry plan's refusals went from 61 to make and 20 left empty
  to 39 and 20 with no change to the plan. Each draw now has its own declarator. The counts of §15.3 were of one
  such order. Looked for the same in every random test of `native/atlas` (`test-*`, the `rebase-*-check.inl`
  files): the other lines with two draws use declarators, statements or braced lists, which are ordered. No other
  place.
- The release's place in the split: `0x664CE0` runs before the maker, on the slot the maker then fills (docs/049
  said "the call before it" of the maker).

### 16.4 Proof

- **Nothing armed, or the whole grid.** As §15.3: every line of the step sits behind `MkPart()`. The run-state
  fields and `UhTreeEnd` do nothing without a node. Run 5 passes (1141 of 1141, five runs). The one difference with
  `WorldLotTree=1`: nine sites (68 bytes) are read at boot, and nothing is logged when they match.
- **Pure core**: `test-mwmask` 97 checks (was 80), 95 / 95 mutants (was 78): 17 new on the make and the collapse.
  Directed two-slot cases: a parent made and one taken out in one step, a missing node of 1024 m made once for two
  parents with the node above two emptied parents taken out after them, a node that loses a parent and gets a made
  one, an untouched empty node, no node to be had, a node that is not fresh, lists too short, a refused step that
  makes none. The 400 random trees: 154 steps move something and all of them go (the dry plan refuses 66 of them:
  52 for a parent to make, 14 for one left empty); 102 nodes made, 90 taken out. Each step is checked cell by cell
  as before, and: no internal node above the 256 m level is left without a child, each points at the node above it,
  each node taken out stands alone, and the values written back leave the scene's bytes as before and every made
  node fresh.
- **Glue** (asi self-check, 9 new checks: 1132 to 1141), the two-slot fake with a fake maker and release: without
  the two calls the two old names; a parent made (8 values), forward, verify, rollback, the made node given back at
  the run's end on the gate's values and kept on the step's; a parent left empty out of its slot, back by the
  rollback, given back only on the step's values; a step refused after the maker ran gives its node back at once.
  Glue mutants built by hand: three mutations in two copies of `native/atlas`, each failed checks written for it.
  Build F: `UhTreeEnd` reading the wrong way round which values stand, and the give-back of a refused step removed
  (5 checks in each run, among them the two run-end checks of the made node and the refused step's). Build G:
  `UhApply` not recording that the step's values stand (2 checks: the emptied parent is not given back at the run's
  end; the check after it counts the same releases).
- **Not covered by a check**: the lock not taken (the nodes stay allocated, counted), the test that a node stands
  alone before it goes back (no check builds a node that does not), and the give-back at a gate refused by a later
  tree or pass (in the checks `UhFree` follows at once and does the same).

### 16.5 Still open (the arm gate keeps `-95` until 1 to 4 are in)

**Items 3 and 4 were built in the sixth step (§17), with a test probe for item 1; the list as it stands now is §17.5
(and §18 for the readers of the window's frame and the probe's queue).**

1. **EA's two calls in the game.** They were read, not run: the self-checks use fakes, because EA's pool exists only
   in the game. The first masked job must show a step with `nodes made` and one with nodes taken out, a route
   across the slot after each, and world quit without a `left allocated` count.
2. Entries above the 256 m level (`mw-tree-high-entries`), as §15.4 item 2.
3. The script half (§15.4 item 3) and
4. the guard (§15.4 item 4), unchanged.
5. UH-3's three chunk range nets against the slot's chunk rectangle (§15.2).
6. Cached search cells (§15.4 item 6). New: the step now frees nodes, as EA's own collapse does without a cache
   call [verified]; the route across the slot of item 1 settles it.
7. Not read for the mask (§14.4 item 4), `SeamRestore` (item 5), `Session` on a fake world (item 6).
8. `uh2-fp-shared` for a shared footprint of any slot (§15.4 item 8).
9. The third caller of the node test `0x667960` (`0x66B76E`), and whether every user of the node pool holds the
   routing lock (§16.1).

### 16.6 Gates of this step

Run on the working tree that became the code head `691e37d`, with `S3M_ROOT` = an s3 checkout at `afda8177`. The
game was not started. After the last commit both halves were built again and the rebase self-check run on that
build; read the commit field from the start line, do not copy it from here.

| Gate | Result |
|---|---|
| native `native/atlas/build.cmd` (/W4 /WX), managed `node tools/build-mod.ts` | built |
| `tools/selftest/*` (25 with a `run.ts`, and `readable`) | all PASS (26 exit 0); mwmask 97 checks and 95 / 95 mutants; the others as before (multiwindow 152 and 55 / 55, slidepark 54 and 13 / 13, readable 9) |
| `native/atlas/test-*` (8) | PASS (mwmask 97, longroute 121; `S3M_ROOT` set) |
| asi rebase self-check | PASS 1141 (was 1132), five runs |
| asi meta scope | PASS, 15 self-checks, 1473 guarded globals (was 1453: four counters in five runs), 0 leaks |
| asi multi-window | PASS 18 + isolate 24 |
| `icall-guard-check`, `selfcheck-standdown-check` (11 sites), `swap-target-check` (1043 targets) | PASS |
| `shape-rows-check` on the installed Steam 1.67 image (read only) | PASS, 210 rows, 0 off (the nine new rows among them) |
| `log-formats diff` against `06e8960` | +4 added (§16.2), 0 removed, 0 changed |
| queue rules | 2080 scanned, 0 break |

Not run: the terrainopt oracle (it needs a game copy in `S3M_ROOT`).

### 16.7 Game jobs

None new can run: no part of the grid can be armed. M1 to M5 of §10 stand on this head with the lines of §14.6 and
§15.6; add for M1 and M2: no `UH-1 mask` line of any kind (with `WorldLotTree=1` the nine sites match silently).
When `-95` goes, on a world with `WorldLotTree=1` (item 1 of §16.5):

| Job | Expected lines | Pass |
|---|---|---|
| a slot's one-way slide whose step needs a parent | `UH-1 mask: tree ..: nodes made with EA's maker N, ..` with N > 0, then the slide's lines | the slide passes; a route across the slot after it; no `the run ends on the gate's values` line |
| the same as a round trip | the same, then `UH-1 mask: the run ends on the gate's values: N of N tree nodes made go back to EA's pool` | no `WARN` |
| a slot's one-way slide that leaves a parent empty | `.. nodes the step leaves empty and takes out M` with M > 0, then `UH-1 mask: the run ends on the step's values: M of M tree nodes taken out go back to EA's pool` | no `WARN`; a route across the slot after it |
| world quit after them | `UH-1 mask nodes at world quit: made .., taken out .., given back .., left allocated 0` | `left allocated 0` |

## 17. Sixth step (2026-12-05, night): the script half, the guard step, a test probe of EA's two calls

Items 3 and 4 of §16.5 and a probe for item 1, three commits on `3506a63`: `db79fbe` (the guard step), `de0324c` (the script
half), `c39f89b` (the probe), not pushed. Still build only; the game
was not started. **The arm gate is unchanged (`-95`)**, so no slot can be armed and nothing below is reached in a
game except the probe behind its own test switch. Native MW is 8 (was 7), still 10 internal calls.

### 17.1 Built

| Piece | Where | What |
|---|---|---|
| The guard step | `mwm::StepVerdict`, `MkStepGate`, `Session` | One slot steps no further than the guard is wide (`mwm::kGuardCells` = 1 cell, the packer's `MwSlotsCore.kGuardM`): `RESULT REFUSED mask-step-over-guard`, result -89, asked at the window beside `mask-slot-moved`, before anything is listed. The whole window (nothing armed, or the whole grid) steps as far as it is asked |
| Who arms | `Rebase.ArmSlot`, `MwArmCore.Table` / `Refusal` | Every arm goes through one place: the hub command `rebase mask`, the slide driver, and MW-7's cut when it is built. `sSlots` keeps the cells each slot was last armed for (part of the grid only; the whole grid armed clears it: one window). Before the native gate it refuses an arm closer than the guard to another slot's cells (the native gate knows one rectangle only), and an arm of another slot, or `mask off`, while a slot's entered strip is still being built |
| The slide driver per slot | `Rebase.DriveTick`, `MwArmCore.Find` | With slots in cells of their own the driver arms the slot that holds the selected Sim (once, when it changes; its back-offs and set edges are forgotten then) and measures against that slot's box, which `RebaseNative.Window(0..3)` already answers. A selected Sim in no slot holds the window. Slots without the selected Sim are not driven (MW-7) |
| A slot's frame | `Rebase.ShiftNow`, `Mask(-4 / -5)` | The window shift plus the armed slot's extra: the driver's set edges and the tile-local records of parked Sims and objects use it. `Mask(-4 / -5, rect)` reads the extra of any cells (`mwm::ExtraOf`; `kNoExtra` when they are not one slot's) |
| Parked records per slot | `SlideParkCore.Parked.Slot`, `Shift` / `TakeDue` with a slot | A record carries the slot whose slide parked it. A slot's slide moves and restores its own records only; a whole-window slide every one, as before |
| Busy, the strip-pending part | `Rebase.BusySlot`, `MwArmCore.Held` | The slot that slid last stays held (budget controller) while `Window(17)` strip cells pend after the command; a running command holds its slot as before |
| The sidecar writer | `MultiWindowTask.SavePost`, `MwArmCore.Place` | `moved` = a slot stands moved alone (`Mask(-3)`). A slot with cells of its own is written as those cells in metres with `off` = its extra in cells |
| Refusal names | `MwArmCore.Why`, the hub's result line | -89, -96, -97, -98 are named (`RESULT REFUSED mask-.. (code N)`) |
| Saves with a moved slot | `Rebase.WindowGate` | **Our choice**: refused (`window save: refused: a slot stands moved alone ..`), as a window that cannot be recorded is: the R-1 line holds the window shift only and no load restores a slot's extra |
| The test probe | `UhNodeProbe` / `UhProbeOn` (`rebase-uh.inl`), `mwm::TreeCount`, `mwm::TreeFresh`, `[MultiWindow] MaskProbe=0` | §17.3 |

Every managed line of the above sits behind `sSlots.Count > 0` (or `sStripSlot != 0`), which needs a mask armed for
part of the grid. Until then the only new native calls are reads that answer as before: `Switch("Version")` and
`Mask(-3)` once per sidecar write (`Sidecar=1`; 0: not moved), and `Switch("Version")` and `Mask(-1)` after an arm
that succeeded (`Mask=1`, the whole grid; 0: no single slot, so the table stays empty).

### 17.2 Found on the way

**The script half took the window's frame and box for every parked record** [verified, read]. With one slot armed:

| Place | What it would do | Now |
|---|---|---|
| `RestoreParked`, `RestoreParkedObjects` (`SlideParkCore.Shift`, `TakeDue`) | A tile-local record is placed at the window shift, which a slot's slide leaves: it stays in the dropped column, reads inside the box and comes straight back into the world. A plain record of another slot takes this slot's step | records carry their slot; `ShiftNow` is the slot's frame |
| `ParkSims`, `ParkObjects` (`ToTile`) | the record's tile is taken with the window shift, not the slot's | `ShiftNow` |
| `DriveTick` (`Reached`, `ClipLow`, `MayAsk`, `NeedProbe`, `SetEdge`) | the set's low edge and a closed direction are judged by the window shift, which never moves under a slot | `ShiftNow` |
| `LoadParkedObjects` | records of a save are placed with the window shift | the slot that shows a record places it in its own frame (§18.1); inert until a load restores slots |
| `Rebase.LivePoint` (HB-4, the houseboat guard) | with a part mask armed it answers for the armed slot's box only: a point of another slot, or of the unmoved rest, is "not live" | the whole window, `Window(33..36)` (§18.1) |
| `LongRoute.cs:76` | set coordinates from `Window(4 / 5)`, the window shift without the slot's extra | the slot's own window and frame (§18.1) |
| `Rebase.WindowGate`: `slid` | "the window is slid" is the window shift only | a moved slot refuses the save before it |

The other callers of `Box()` (`HouseholdStep`, `SlideRefusal`, `WillPark`, `MoveToRecord`, the entered column, the
Rd walk's window, `hhwatch`) test positions against the box of the slide in hand and follow the armed slot [each
call read; the bodies of `RebaseWalk` and `SlideParkCore.Choose` were not read again].

- Our own, fixed before its commit: the first `kNoExtra` was `0x80000000`, a multiple of 256, so a caller that only
  tested "whole cells" would have written an offset of -8388608 cells. It is `0x7FFFFFFF` (checked: not a multiple).
  Looked for the same in the other sentinel of this code, `-90 .. -98` and `-89`: none is read as metres.
- `tools/selftest/slidepark` printed its count before its last block could run: the line is printed last now.

### 17.3 The test probe

`[MultiWindow] MaskProbe=1` beside `Mask=1`, with `[Rebase] WorldLotTree=1` (default 0; `atlas.ini`). Hub command
`rebase mask probe` (`MultiWindowNative.Mask(-6)`); never asked by a slide. Sim thread, under the routing lock
`world+0x918`, as the tree step. One line, `UH-1 mask probe (TEST ONLY, MaskProbe=1): PASS | FAIL | NOT RUN ..`:

1. **Read only: what the tree step takes for granted, counted on every world-lot tree** (`mwm::TreeCount`): internal
   nodes and leaves; nodes whose count `+0x07` is not 1 (reported, not a failure: §16.1 has it as inferred, and a
   higher count only delays the free); a parent link that is not the node above; an internal node without a child;
   another vtable; a tree with no 256 m level and a node above it.
2. **EA's maker and release, once**: the pool's free list head `[[0x11CF430]+0x10]` is read; the maker `0x628B70` is
   called with the live planner; the node must be EA's fresh one (`mwm::TreeFresh`) and the pool's former head; EA's
   release `0x664CE0` takes it back; the head must be as before. **The node is never linked: no tree is written.**
   The 0x1C bytes of the block are put back as they were, so the pool is byte for byte as before. A pool without a
   free block is not asked (the maker would grow it, which cannot be taken back): `NOT RUN`, code -4.

Read for it in the installed Steam 1.67 image (capstone by hand, 2026-12-05) **[verified]**: take `0x667990` loads
the pool `[0x11CF430]`, tests `+0x10`, grows through `0x4E42F0` while it is 0, then pops (`head = [head]`: a free
block's next is its `+0`); free `0x6679D0` writes the head into the block's `+0` and the block into the head. Three
site rows (`kUhProbeSite`), checked when the probe runs; `shape-rows-check` has them (213 rows).

What it does not show: a node that was in a tree going back (the release sees the same node either way), the
routing lock being enough (item 9 of §16.5), and cached search cells (item 6).

**How a job uses it**: `[Rebase] Enable=1 WorldLotTree=1`, `[MultiWindow] Mask=1 MaskProbe=1`; in live mode, once
the world has loaded, `rebase mask probe`. Pass: `hub: RESULT
CHECKED rebase mask probe: pass` and the `UH-1 mask probe .. PASS` line with `parent link not the node above: 0,
without a child: 0, another vtable: 0`, `fresh`, `emptied`, `as before`. Then a route across the town and a save,
as in any job. `NOT RUN (EA's pool has no free block)`: let the game run a while and ask again (EA's own removes fill the
free list [inferred]). The count-not-1 number goes into
the job's report (it settles the inferred row of §16.1).

### 17.4 Proof

- **`Mask=0`, nothing armed, or the whole grid: the release.** Native: `MkStepGate` answers go for any step without
  a part mask (asi check, both states); the forced-rectangle run (run 5) passes with the new checks in it, 1152
  of 1152, five runs. `IcMwMask` with `Mask=0` answers 0 for -4 and -5 and -90 for the probe (asi multi-window
  check, 22 checks, was 18). Managed: no line of the script half runs with an empty slot table (§17.1); the old `Shift` / `TakeDue`
  are the new ones with slot 0, which takes every record (slidepark check and two mutants).
- **Pure core, native** (`mwmaskcore.h`): `test-mwmask` 113 checks (was 97), 116 / 116 mutants (was 95 / 95): 7 on the
  guard step, 3 on the extra, 6 on the census, 5 on the fresh node.
- **Pure core, managed**: `tools/selftest/multiwindow` 172 checks (was 152), 76 / 76 mutants (was 55): 21 on
  `MwArmCore` (the guard on each of the four sides, the strip-pending rule, a slot as its own neighbour, the
  half-open find, held, the names, the sidecar entry; a placed pair of slots passes `MwSidecarCore.Check` as a moved
  line). `tools/selftest/slidepark` 57 checks (was 54), 17 / 17 mutants (was 13).
- **Glue** (asi self-check, 11 new checks: 1141 to 1152): the step gate in three mask states; the extra of a
  rectangle and of the armed slot, with and without a table and a grid; the probe on the two-slot fake with a fake
  pool (pass with the pool's head and block bytes and every tree node as before; a node without a child and a wrong
  parent link fail it; a stale node and a release that gives nothing back fail it; an empty pool is not asked).
  Glue mutants by hand, one copy of `native/atlas` with four mutations, seven checks failed in each of the five
  runs: `MkStepGate` taking any armed mask for a part mask (1 check), the extra read always from the given
  rectangle and always on x (3), the probe not putting the block's bytes back (2), the probe passing a node without
  a child (1).
- **Not covered by a check**: the binders (`ArmSlot`, the driver's arm, `BusySlot`, `SavePost`, `WindowGate`: they
  read the game), the probe's outer half (`UhNodeProbe`, `MkProbe`: the site rows, the lock, the fault guard), and
  `Session`'s own refusal line (as §14.4 item 6).

### 17.5 Still open (the arm gate keeps `-95`)

1. **EA's two calls in a step** (§16.5 item 1). The probe (§17.3) runs them once in the game without a step: PASS
   in `atlas-mw2-1205n` (§52). The jobs of §16.7 still have to show a step with `nodes made` and one with nodes taken
   out.
2. Entries above the 256 m level (§16.5 item 2).
3. **Who empties the leaving cells** (§15.4 item 3). The hub pages out the lots and parks the Sims and loose objects
   of the slot's dropped column, as for the window. Whether a parked object's footprint leaves the world-lot tree is
   not read: if it stays, every such step is refused `mw-tree-leaving-occupied`. Settle with the first masked job.
4. **A save and a load with a moved slot**: refused at the save (§17.1). The load rule (MW-8) has to restore each
   slot's extra before that can go; `LoadParkedObjects` follows it (§17.2).
5. `Rebase.LivePoint` and `LongRoute.cs:76` (§17.2): fixed in the seventh step (§18.1). Left of that kind: `longroute.cpp:479`
   `GoalsFar` (§18.2).
6. Slots without the selected Sim are not driven; the tracker's locations are not slots until MW-7's cut arms them
   (a moved line with a location on its live rectangle is "missing" at load, by `MwSidecarCore.Check`).
7. A 512 m slot (2 cells) never triggers the driver: `SlideDriveCore.EdgeOf` caps the trigger at half the window
   less one cell, which is 0 [verified, read]. The cut must give a slot at least 3 cells, or the rule a new case. **Done (§60): the rule has a new case.**
8. `StripBackground` is still not read for the mask (§14.4 item 4). The script half only keeps the slot's mask
   armed and its window held while its strip pends. **Read (§61): sound while every mask change goes through `Rebase.ArmSlot`.**
9. Items 5 to 9 of §16.5, unchanged.

### 17.6 Gates of this step

Run on the working tree that became the three code commits, with `S3M_ROOT` = an s3 checkout at `afda8177`. The
game was not started. After the last commit both halves were built again and the asi self-checks run on that build;
read the commit field from the start line, do not copy it from here. The first two commits were built (native and
managed) and their own tests run; the full list below is of the last one.

| Gate | Result |
|---|---|
| native `native/atlas/build.cmd` (/W4 /WX), managed `node tools/build-mod.ts` | built |
| `tools/selftest/*` (25 with a `run.ts`, and `readable`) | all PASS (26 exit 0); mwmask 113 checks and 116 / 116 mutants, multiwindow 172 and 76 / 76, slidepark 57 and 17 / 17; the others as before |
| `native/atlas/test-*` (8) | PASS (mwmask 113, longroute 121; `S3M_ROOT` set) |
| asi rebase self-check | PASS 1152 (was 1141), five runs |
| asi meta scope | PASS, 15 self-checks, 1474 guarded globals (was 1473: `MaskProbe`), 0 leaks |
| asi multi-window | PASS 22 (was 18) + isolate 24 |
| `icall-guard-check`, `selfcheck-standdown-check` (11 sites), `swap-target-check` (1043 targets) | PASS |
| `shape-rows-check` on the installed Steam 1.67 image (read only) | PASS, 213 rows, 0 off (the three new rows among them) |
| `log-formats diff` against `3506a63` | +10 added, 0 removed, 0 changed: `RESULT REFUSED mask-step-over-guard`, six `UH-1 mask probe` lines, `atlas:mw mask probe on`, `drive: ` + the arm, `window save: refused: a slot stands moved alone` |
| queue rules | 2080 scanned, 0 break |

Not run: the terrainopt oracle (it needs a game copy in `S3M_ROOT`).

### 17.7 Game jobs

M1 to M5 of §10 stand; `atlas:mw native` reads 8. New, runnable now (no part of the grid is armed by it):

| Job | Setup | Expected lines | Pass |
|---|---|---|---|
| M6 node probe | job A's world, `[Rebase] WorldLotTree=1`, `[MultiWindow] Mask=1 MaskProbe=1`; `rebase mask probe`, then a route across the town and a save | `atlas:mw mask probe on (MaskProbe=1, TEST ONLY)`; `UH-1 mask probe (TEST ONLY, MaskProbe=1): PASS. World-lot trees N ..`; `hub: RESULT CHECKED rebase mask probe: pass` | PASS with N > 0; no `FAIL`; the route and the save as in M1; report `count not 1` |
| M6b off arm | as M6 with `MaskProbe=0` | `RESULT REFUSED rebase mask probe: [MultiWindow] MaskProbe=0 ..`; no `UH-1 mask probe` line | the refusal |

## 18. Seventh step (2026-12-05, late): the other readers of the window's frame; the probe's queue

One code commit on `5abe6fb`: `6e70ddb`, not pushed. Still build only; the game was not started. The arm gate is
unchanged (`-95`). §17.2 listed three places with the fault of the parked records; they are fixed the same way, and
every other reader of the window's frame was looked for once more.

**The rule**: a place stands in the frame of the slot whose cells hold it, the window shift plus that slot's extra.
Nothing changes without a slot that slid alone: the slot table is empty and every cell's extra is 0.

### 18.1 Fixed

| Reader | What it did with one slot armed or moved | Now | Check, mutants |
|---|---|---|---|
| `Rebase.LivePoint` (`FarDock.cs:236`, `:250`, `:281`, `:340`) | answered for the armed slot's box only: a point of another slot, or of the rest of the world, was "not live" | the whole window: `RebaseNative.Window(33..36)` (`MkAll`, `IcWindow`). An atlas.asi without it answers an empty box and the armed box is asked, as before | `MwArmCore.LiveBox`: 1 check, 3 mutants; `MkAll`: 1 asi check, hand mutant |
| `LongRoute.Window` at the plan's goal and for each trip of `DriveTick` | the set window was the terrain extents at minus the window shift, for every place | for a place in a slot: that slot's cells less its own frame (`Rebase.SlotWindow`, `MwArmCore.Frame`, `SetWindow`); the whole window where no slot stands | 2 checks, 5 mutants |
| `Rebase.LoadParkedObjects` | a tile-local record placed at the window shift | the record is a set position: the slot that shows it places it in its own frame and takes the record; a place the window's frame puts into cells that show another place stays parked (`MwArmCore.Shown`). **Inert until a load restores slots** (the table is empty at every load, and a save with a moved slot is refused) | 6 checks, 5 mutants |
| `pagedlots.cpp` `ShiftWrite`, `ShiftRead`, the page-in step (found by the sweep) | a lot's page was written, checked and shifted at page-in against the window shift (`AtlasRebaseShiftNow`, `AtlasRebasePageInBegin`): a lot paged out of a moved slot and back in would have had its objects off by the slot's extra | the lot's frame: `AtlasRebaseShiftAt` at the lot's origin (`LotFrame`); a lot whose origin cannot be read keeps the window shift | 2 asi checks, hand mutant |

### 18.2 The sweep: every other reader

Looked for: `g_shift`, `g_ttShift`, the routing origin `wm+0xB4`, every `AtlasRebase*` export, and in the script
half `RebaseNative.Window(`, `ShiftNow(`, `Box()` and any internal call named for a shift, an origin or a frame.
No helper of the `WinOrigin` kind exists in either half [verified, grep].

| Reader | Verdict | Reason |
|---|---|---|
| `IcWindow(4 / 5)` | safe | the window shift by design; the script half adds the slot's extra (`ShiftNow`, `SlotWindow`) |
| the R-1 line: `WrShiftOut`, the load check (`rebase-p3.inl:604`), the restore (`rebase-wr.inl:442`, `:707`) | safe | the line holds the window shift only (§5); a save with a moved slot is refused (§17.1), so no load meets an extra |
| `g_shift` logs and resets (`rebase.cpp:3159`, `:3551`, `rebase-p3.inl:431`) | safe | a log line or a reset, with `MkHReset` beside each reset |
| `MkShiftCommit`, `MkSlotShift`, `MkTtShift`, site H (`rebase-r7.inl:153`), `TtTables` (`rebase-tt.inl:140`, `:189`) | fixed before | steps one to three |
| `g_ttShift` in `StripPrebuild` (`rebase-strip-pre.inl:158` to `:267`) | safe | no strip is built ahead or taken while part of the grid is armed (§13.2) |
| `g_ttShift` gate snapshot, logs, reset (`rebase-tt.inl:367` to `:388`, `rebase.cpp:1116`, `:3504`) | safe | the slot's own start is `MkGateExtra` |
| routing origin: `Session`, `IcWindow` | fixed before | `MkWin`; under a part mask the origin must be 0 (-96) |
| routing origin: `rebase-wr.inl:475`, `rebase-sea.inl:59`, `rings.cpp:925` / `:940`, `world8192.cpp:89` | safe | the world's extent or a tile's place in it; no frame is taken from it (the sea step itself is masked, §13.2) |
| `MultiWindow.cs:408` `Window(31)` | safe | a switch read-back |
| `Rebase.WindowGate` `slid` | safe | the moved-slot refusal stands before it |
| `LongRoute.LegsProbe` | safe | a harness line: it takes set coordinates and names the whole window |
| the 13 callers of `Box()` | safe | §17.2: the box of the slide in hand |
| `longroute.cpp:479` `GoalsFar` | fixed in §20 | not a frame: it tested a goal against the whole routing window, so a goal in another slot counted as near. It takes the MW-10 same-slot test at the goal now (§20), not a shift |

### 18.3 Proof

- **No slot moved: as before.** `AtlasRebaseShiftAt` gives the window shift without a table (asi check);
  `SlotWindow`, `Shown` and `LiveBox` are reached only with a slot table or an armed part mask. The
  forced-rectangle run passes: asi rebase self-check 1155 of 1155 (was 1152), five runs.
- `tools/selftest/multiwindow` 181 checks (was 172), 89 / 89 mutants (was 76).
- Hand glue mutant, one copy of `native/atlas`: `MkAll` with half the height and `AtlasRebaseShiftAt` without the
  z extra failed three checks in each of the five runs.
- Not covered by a check: the binders (`LivePoint`, `SlotWindow`, `LongRoute.Window`, the loop of
  `LoadParkedObjects`) and `pagedlots.cpp` `LotFrame` (they read the game).

Gates at `6e70ddb`: native `build.cmd` (/W4 /WX) and managed build; multiwindow selftest; asi rebase 1155, multi-window
22 + isolate 24, meta scope PASS (15 self-checks, 1474 guarded globals, 0 leaks; the p1 self-check 36 among them); `icall-guard-check`, `selfcheck-standdown-check` (11 sites),
`swap-target-check`, `shape-rows-check` (213 rows, 0 off); `log-formats diff` against `5abe6fb`: 0 added, 0 removed,
0 changed; queue rules 0 break. The other selftests and `native/atlas/test-*` were run on `5abe6fb`; none of their
cores changed.

### 18.4 The probe's queue (job M6)

The probe needs no Atlas world: every EA world has a world lot with routing trees, and the command arms nothing.

- Build: detached worktree `atlas-mw2-build` at `6e70ddb`; staged as `game-copy/atlas-mw2-1205/` (atlas.asi sha256
  `0e1382dc`, atlas.package `4859e3b1`, pkg=`2e819cb0`, atlas-oop.dll the atlas-all-1204 file) with mod set
  `game-copy/mod-sets/atlas-mw2-1205`.
- s3 branch `test/atlas-all-1204`, commit `de599736` (not pushed): queue `atlas-mw2-1205-local.json`, one job of
  about 14 minutes, repro `atlas-mw2-mask-probe-sv`: a new game of Sunset Valley, three minutes of play, `rebase mask
  probe`, `rebase 0 0`, one minute, quit to the menu. Dry-run exit 0 (preflight ok, 35 rules ok, the start line not
  checkable); `fix-repro-check` ok. **Not run.**
- Pass: the probe line `PASS` with trees > 0, the three counts 0, `fresh`, `emptied`, `as before`; the identity
  rebase after it `PASS` with 0 mismatches. `NOT RUN (EA's pool has no free block)` fails the job: run it again.
- An EA world's tree may have no 256 m level with a node above it [not known]: the line then says `FAIL` with `no
  256 m level N`, and its second half still answers for EA's two calls.

## 19. First game run (2026-12-05): the probe found no tree, and why no game has one for the world lot

s3 queue `atlas-mw2-1205-local`, job M6: build `6e70ddb`, Sunset Valley. The probe answered `UH-1 mask probe: no world
lot entry with trees (planner 0x.., entry 0x00000000): not run`, code -3. It was asked three minutes after live mode
began, and the identity rebase two seconds later read the same (`UH-1 gate: world lot entry 0x00000000, trees 0`): not
too early **[verified, the repro's times]**. The game ran without a fault.

### 19.1 What was read

- **The world lot has no planner entry, in any game.** EA's lookup `0x628A90` answers no for the id of `[WM+0xB0]`
  before it looks, the entry maker `0x630CF0` returns for that id before it inserts, and the only tree builder
  `0x62F8A0` asks the lookup first **[verified: capstone on the installed Steam 1.67 image]**. Two jobs and a read
  of a third running game: the key was in no table **[verified]**.
- **Every tree is a lot entry's and stands in the lot's own frame**: box (-2, -2) to the lot's size + 2, root side 32,
  64 or 128 m; 330 trees on 82 lots, each with the tree vtable and the planner at `+0x20` **[verified, the game
  read]**. No tree spans the world, so none has a 256 m level.
- **`[entry+0x84]` is not the lot**: the entry's own object, lot id at `+0xC / +0x10` **[verified: capstone, 82 of
  82]**. UH-3 skipped every lot (`lot entries 0 (no entry 92)`).
- The node counts of §17.3 item 1, taken by a read of the running game with `mwm::TreeCount`'s rules: 79 226 internal
  nodes, 198 298 leaves, count not 1: 0, parent link not the node above: 0, without a child: 0, another vtable: 0
  **[verified, one game]**. This is the inferred row of §16.1 (count `+0x07` is 1), for lot entry trees.

### 19.2 What it means

- §15 to §17: the world-lot tree step has no tree to work on in a game. It stays as built and runs on fakes only. A
  lot entry tree needs no step: it does not hold world coordinates **[verified]**; the entry's matrices do (UH-3).
  Items of §16.5 and §17.5 that wait for the tree step in a game are moot unless another holder of world-space
  routing cells is found. Not looked for here: what holds the footprints of objects outside lots (27 to 32 entries of
  the footprint map `[P+0x24]` had no tree in the game read; the planner's second map `[P+0x3C]` is unread).
- §18.4 "every EA world has a world lot with routing trees" is wrong.

### 19.3 Changed (one code commit)

| Change | Check |
|---|---|
| UH-3: `UhEntryIsOf` (the lot id in the entry's own object) in place of `[entry+0x84] == lot` | the fake entry carries its own object; one new rebase check (another id, no object, the lot itself: not the lot's entry) |
| The probe counts the trees of every lot entry. `no 256 m level` is told and no longer fails it; the walk's cap is 4 000 000 nodes (277 524 in the game read; it was 200 000). -3 = no lot entry has a tree | one new rebase check (a tree on a lot's entry is counted; no tree: not run, EA's maker not asked) |
| The line reads `.. Lot entry trees N in M entries, the world lot has none (another shape a, no 256 m level b): ..`; the -3 line `no lot entry with a tree (planner 0x.., lot entries M): not run` | log formats: the two lines of the probe changed |

asi rebase self-check 1157 (was 1155). Rerun: s3 queue `atlas-mw2-1205b-local`. Pass: the probe line `PASS` with
trees > 0, the three counts 0 (parent link, child, vtable), `fresh`, `emptied`, `as before`; `UH-3 gate: lot entries N` with N > 0 and the
identity rebase `PASS`. What the rerun still answers: EA's maker and release in a game (§17.3 item 2), and that EA's
two builders give the stored matrices of a live entry (`uh3-matrix-stale` refuses the rebase if not).

## 20. The route guard asks the same-slot table (2026-12-05)

The last open reader of §18.2. `GoalsFar` (the LR-5 guard on `Route_PlanLocked`, `longroute.cpp`) asked only whether a
goal lies in the routing window. Under a moved mask the slots lie side by side in that window but are not neighbours in
the town, so an NPC's plan into another slot passed the guard and EA planned a walk across the seam.

| Change | Where |
|---|---|
| The native guard keeps a copy of the MW-10 table: the live rectangles of every location and pocket, x0, z0, x1, z1 in EA metres, half open. A goal that no start point of the plan shares a slot with is far, as a goal outside the window is. The rules are `MwSameSlotCore.InSameSlot`'s: fewer than two slots, a NaN, one slot holding both or neither in any slot keep the goal. A table older than 6 s counts as none. Counted as `lrOtherSlot` on the world-quit line. | `longroute.cpp` `AtlasLrSlotsSet`, `GoalsFar`, internal call `SlotsSet` (group 13, `g_verLr` 4) |
| The script half sends the table every sample while `[LongRoute] Guard=1`, and none while no masked slide has moved content or with fewer than two slots. A change of the count is logged: `atlas:mw sameslot guard table N slots`. | `MultiWindow.cs` `SlotsToGuard` |

Only plans that end with every goal far are refused, and only for a follower the script half named an NPC (household
rule F5 as before). The result is EA's own no-path result. Off unless both `[LongRoute] Guard=1` and
`[MultiWindow] SameSlot=1` are set (both default 0), and a no-op until a masked slide has moved a slot.

| Check | Result |
|---|---|
| `native/atlas/test-longroute` | PASS 137 (was 121): no table, another slot refused, not an NPC passes, same slot, mixed, start in no slot, neither in a slot, NaN start, two starts, no starts vector, a stale table, one slot, and `SlotsSet` refusing a short or bad array. World quit empties the table. |
| mutant: `OtherSlotHeld` never separates | 4 checks fail |
| asi rebase self-check | 1159 of 1159 |
| `tools/selftest/multiwindow`, `tools/selftest/longroute` | 181 checks, 89 / 89 mutants; 34 / 34 mutants |
| `tools/icall-guard-check.ts` | PASS |

Not run in a game. What a run answers: `atlas:mw sameslot guard table 2 slots` after a masked slide, and
`lrOtherSlot` above 0 with no refused household plan (`far goal refused` lines name NPC followers only).

## 21. MW-10 H1, first piece: the nearest and farthest lot keep to the slot (2026-12-05)

docs/049 §3.5 lists the LotManager picks as H1. The two with the most callers that leak to another slot are hooked:

| EA method (the body every shorter overload calls) | Callers | Leak |
|---|---|---|
| `LotManager.GetFarthestLot(Lot, Sim, bool)` | 22 (abduction, travel, boarding school, police drive-off) | almost always another slot |
| `LotManager.GetNearestLot(Vector3, List<Lot>, bool)` | 12 | when the slot has no lot closer in EA space |

`MwLotPicks.cs`: `[MultiWindow] SameSlot=1` (default 0) installs both swaps at app startup (`FreezeSwap`, the
ts3fixes mechanism). While `MultiWindowSlots` has no table, fewer than two slots, or no masked slide has moved
content, each hook calls EA's body unchanged, so a one-window town is unchanged. Otherwise:

- Candidates are EA's (`AllLotsWithoutCommonExceptions`, the same tests), restricted to lots whose centre is in the
  reference's slot by `MwSameSlotCore.InSameSlot` (the reference is the point, or the input lot's centre).
- The answer is EA's over those lots: the nearest that passes, or the farthest routable one, the first in EA's order
  on a tie. The expensive test runs from the best end (`MwSameSlotCore.Order`): street parking from the nearest out
  (as s3's `nearestlotlazy`), route plans from the farthest in (as s3's `farthestsorted`). EA's farthest loop only
  plans a lot farther than its best so far, so its answer is the farthest routable lot: the same result.
- With no lot in the slot, EA's pick is returned (another slot, as today). shortcut, noted in the file: those callers
  need the Atlas distance of docs/046 LR-4.
- Counted on the world-quit line: `atlas:mw sameslot quit .. lotPicks=N lotPicksNone=M (picks hooks nearest in,
  farthest in)`; `atlas:mw picks hooks ..` at boot names a refused swap.

**Chain with s3.** ts3fixes swaps both methods from its Instantiator constructor (`NearestLot.cs` nearestlotlazy,
default on, never calls EA's body; `CandidateLoops.cs` farthestsorted, default off). The last swap is the outer body.
With ts3fixes outside, nearestlotlazy answers and the slot filter is bypassed; so the H1 swaps go in at app startup
(`World.OnStartupApp`, `MwLotPicks.BootLate`), after every script-load swap. Atlas outside: ts3fixes' bodies answer
while no slot has moved (they are the hooks' Orig); once one has, the Atlas loop answers (distance first as well).
A method already compiled at app startup is refused and named on the boot line. Not read in a game yet.

| Check | Result |
|---|---|
| `tools/selftest/multiwindow` | 182 checks (was 181), 91 / 91 mutants (two new: farthest order, ties) |
| `tools/icall-guard-check.ts` | PASS |
| build | `atlas.package` pkg=848cb420 |

Not run in a game. A run answers: `atlas:mw picks hooks nearest in, farthest in` at boot, and `lotPicks` above 0
once a masked slide has moved a slot.

## 22. MW-7's seam rule: a stashed link goes back only inside one frame (2026-12-05)

docs/049 §3.2 (routing goal snapping row) asks for "seam links restore only to a tile live in the same slot (a change to
the P3 stash rule, which today restores when the target decodes live)". Built in `rebase-p3.inl`:

- `SeamSameFrame(x, z, tx, tz)`: the two chunks' 256 m cells hold equal extras in `g_mkH` (both axes). Equal extras
  mean one frame: an unmoved pair, or two cells that moved together, are neighbours in the town as well; a pair
  with different extras holds content of two places that only lie side by side in the window.
- `SeamRestore` takes this as one more condition per reference of a stashed record, after its own live test. A
  record kept out stays in the stash, as one whose target does not decode. The first three are logged:
  `seam stash: the link of chunk x,z to tx,tz stays out: the cells stand in different frames (MW-7)`.
- No extras table (one window, or no slot moved alone): every extra is 0, so every record is restored as before.

This is the frame form of "the same slot": it needs no slot ids in the native half, and it is exact for what a
link needs (both ends in one coordinate frame).

| Check | Result |
|---|---|
| asi rebase self-check | 1164 of 1164 (was 1162): west cell moved alone, east not, links inside a cell pass and across fail; no table, all pass |
| mutant: `SeamSameFrame` always true | 1 check fails |

Not run in a game: it acts only after a slot has moved alone and a one-way slide stashed links.

## 23. MW-10 H2, first piece: a leaving service NPC vanishes into a lot of its slot (2026-12-05)

docs/049 §3.5, services leaving: `Service.FindLotForServiceNPCToDisappearInto(Lot current)` (4 callers) takes a random
residential lot of the whole town (not the current one, not a neighbour of the player, not active, not a player home)
for the NPC to walk to and vanish. In a multi-window world that lot is almost always in another slot.

`MwLotPicks.cs` adds a third swap under the same switch and rules as §21 (`[MultiWindow] SameSlot=1`, app startup,
EA's body while no slot separates): with a live table and a known `current`, EA's tests run over the lots whose centre
is in `current`'s slot and one random draw picks among them, as EA's one draw does. No such lot: EA's body (counted in
`lotPicksNone`). The boot line names it: `atlas:mw picks hooks nearest in, farthest in, service leaving in`.

Left of H2: the virtual home swap in `CreateSim` (`FindSimForAssignment`) and `GetPositionInRandomLot(null)` (EA bug,
searches around 0, 0, 0). ts3fixes swaps none of the three.

build pkg=7539ef9c; icall-guard PASS. Not run in a game.

## 24. H1 sibling: the nearest lot with a position on it (2026-12-05)

Sweep of `LotManager` (decompile of the local copy) for pickers with a reference: `GetNearestLot(Vector3)` and
`(Vector3, List<Lot>)` call the 3-argument body, `GetFarthestLot(Lot)` calls the 3-argument body; both are hooked.
`GetNearestLot(Vector3, out Vector3, bool, bool, TerrainType, params sbyte[])` has a loop of its own (nearest lot whose
`GetRandomPosition` answers a valid point) and leaked. It is the fourth swap: EA's loop, in EA's order, over the lots
in the point's slot, so the random position draws are the ones EA's loop makes on that list. No lot: EA's body.
ts3fixes swaps only the 3-argument overload. Boot line now: `atlas:mw picks hooks nearest in, nearest with a position
in, farthest in, service leaving in`.

The other LotManager pickers take no reference (`FindLotOfType`, `FindAllLotsOfType`, `SelectRandomLot`,
`SelectRandomLotForNPCMoveIn`): their slot is the caller's, so they need per-caller hooks (docs/049 §3.5, H6 style).

build pkg=350361e5; icall-guard PASS. Not run in a game (queue atlas-mw2-1205d runs 2b12de4, without this one).

## 25. MW-10 H6, first piece: the career place nearest the home, in the home's slot (2026-12-05)

docs/049 §3.5, "Career, school place": `Career.FindClosestCareerLocation(SimDescription, OccupationNames)` (the body
the `Sim` overloads call; 25 callers: joining a job or school, the work trip) takes the location whose rabbit hole is
nearest the household's home lot over every location in town. With two slots, a location of another slot can be the
nearest in EA space when the home is near its slot's edge.

Fifth swap of `MwLotPicks` (same switch, app startup, EA's body while no slot separates): EA's distance
(`home.GetDistanceToObject(rabbit hole)`), strict compare and order, over the locations whose rabbit hole stands in
the home lot's slot. No home or no career: EA's body (its random pick, its null). No location in the slot: EA's body.
This one decides for household Sims, and the decision is kept (the job's place). It needs no exemption by the
docs/049 §3.5 rule: with one window, or before a masked slide moved a slot, EA's body runs. ts3fixes does not swap it.
Boot line: `.., service leaving in, career place in`. The pkg named in §24 was the build before its header comment;
the committed source of §24 builds as `cca491a2`.

build pkg=ecb6451e; icall-guard PASS. Not run in a game.

## 26. MW-10 H6: the party venue row needs no hook (2026-12-05)

docs/049 §3.5 lists `Party.ChoosePartyLocation` (random off-lot venue) as a leak for H6. It is not one:

- It returns the host's home lot on every path [verified, IL]: the rentable lot it draws (20 %,
  `kChanceOfHostingOffLot`) is booked with `RentScheduler.RentLot` (the fee is taken from the host) but never returned.
- Nothing in the game's script assemblies calls it [verified, s3 `tools/managed-callgraph.ts callers`, index of the
  local copy]. `RentScheduler.FreeLot` is called by `HouseParty.CleanUp` and the load fix-up only, so a booking made
  through it would stay; with no caller, none is made.

So the row is dead code: no slot leak, and no EA bug in play (a mod that calls it would book and pay for a venue the
party never uses). No swap. The census row should read "no caller; returns the home lot".

## 27. MW-10 H6: wild animals visit lots of their own slot (2026-12-05)

docs/049 §3.5, "Situations, events": `NPCAnimal.GetRandomLotToVisit` (private; `ChooseAndVisitNewRandomLot`, from
`SimulateRole`, a shoo and the role start) draws one lot over every lot, weight `ScoreLot` (protected virtual: gnomes,
shoo marks, residential and preferred commercial multipliers; `Raccoon` doubles lots with food out) [verified,
decompiled]. A raccoon or deer then walks to a lot of another slot.

Sixth swap of `MwLotPicks` (same switch, app startup). s3 ts3fixes `wildlotskip` (default off) swaps the same method
from its script-load boot (it re-draws a lot the animal could not reach), so the hook composes instead of replacing:

1. run the inner body (EA's, or ts3fixes' hook) and keep its lot when it stands in the slot of the animal's position;
2. else draw again over the slot's lots, weights from `ScoreLot` through reflection (virtual dispatch, so the role's
   override counts).

With W the total weight, W_in the slot's and W_out the rest, a slot lot x comes out with
w_x/W + (W_out/W) * (w_x/W_in) = w_x/W_in: EA's draw restricted to the slot, and EA's own random sequence whenever the
first pick is in the slot. No slot lot of weight > 0, no Sim, or no table that separates slots: the first pick stays.
With wildlotskip on, step 2 does not know its remembered lots (a second draw only; joint design with s3 if it matters).
`ScoreLot(Lot)` missing: the swap is not installed (`animal visit REFUSED no ScoreLot(Lot)`).

Boot line: `.., career place in, animal visit in`. Sibling: `WildHorses.FindGoodLot`, §28.

build pkg=cbad0ec8; icall-guard PASS. Not run in a game.

## 28. MW-10 H6: wild horses keep to their slot (2026-12-05)

Sibling of §27. `WildHorses.FindGoodLot(SimDescription)` (callers `WildHorsePool.HerdBehaviorCallback`, the lead horse's
next lot, and `SpawnWildHorse`) draws one lot over the town with weights computed inline (gnomes, Sims on the lot,
FriendOfTheHerd, residential and preferred commercial multipliers; uniform over all lots when every weight is 0)
[verified, decompiled; callers from the s3 managed call graph]. s3 ts3fixes swaps it too (`BEp4WhHook`: wildhorselot
recomputes the weights, wildlotskip re-draws a remembered lot).

Seventh swap of `MwLotPicks`. No scoring function to call, and copying the weights would copy EA logic, so the hook
draws the inner body again until the lot stands in the slot of the horse's position: independent draws make an
accepted lot come out with w_x/W_in, EA's (or ts3fixes') draw restricted to the slot, and the first draw is EA's own
whenever it is in the slot. Shortcut: after 8 draws outside the slot the first stays (counted in `lotPicksNone`).
No Sim (the spawn: the horse has no Sim yet) or no separating table: the first draw. With ts3fixes' hook inside, its
counters count each draw.

Boot line: `.., animal visit in, horse lot in`.

build pkg=ea17c9db; icall-guard PASS. Not run in a game.

## 29. MW-10 H6: the arrest station keeps to its slot; the singleton sites (2026-12-05)

**Survey.** docs/049 §3.5 lists "singleton objects" (`Queries.GetObjects<T>()` then the first or a random one) as about
10 H6 sites without naming them. A reflection scan of the IL (call and callvirt tokens that resolve to a
`Sims3.Gameplay.Queries` generic method, with the type argument and the overload's parameter count) found 620 call sites
in Sims3GameplaySystems and Sims3GameplayObjects (428 and 192). Most take a lot or a radius. The world forms on place
types are listed below. The scanner is local only (no EA content).

**Police (read, decompiled) [verified]:**

- `SimArrestSituation.CreateCopAndRoute.Init` draws `Station` uniformly over every `IPoliceStation` and does not read it
  again. `MakeArrest` later sends the arrested Sim there (`GetGoToJailDefinition`) and the cop with them. **Hooked.**
- `PoliceBreakTeenPartySituation.CreateCopAndRoute.Init` stores a random station in a field that nothing reads. No
  hook. `PoliceBreakJuiceKeggerPartySituation` makes the same call [inferred from the scan, not read].
- `BarBrawlSituation.CallPoliceAndJoinBrawl` draws a random station and drops the result. No hook.

**The hook.** Eighth swap of `MwLotPicks` (same switch, app startup). `CreateCopAndRoute` is a private nested class:
`GetNestedType("CreateCopAndRoute", NonPublic)`. `MwArrestHook.InitHook` runs the inner body first. When `Station` is
not in the slot of the arrest place (`SimsLocation`, the rabbit hole the Sim is in, else the Sim to arrest), it draws
again uniformly over the stations of that slot. So each slot station comes out with 1/N_in: EA's draw restricted to the
slot, and EA's own pick whenever it is in the slot. No station in the slot, or no table that separates slots: EA's pick
stays (counted in `lotPicksNone`). s3 ts3fixes does not swap this method.

Boot line: `.., horse lot in, arrest station in` (`REFUSED no CreateCopAndRoute` when the nested type is missing).

**Still open (scan only, not read):** graduation at city hall (`School.StartGraduationCallback`), the prom place
(`PromSituation.FindValidLocation`, schools), the convict escape (`DrillHole.TriggerConvictEscape`, hideout), graves in a
random mausoleum (`GrimReaperSituation.AddGraveToRandomMausoleum`, `KillSim`, `KillRoommate`,
`FutureDescendantHouseholdInfo.KillDescendant`), the protest (`ImprovedProtestSituation.ScheduleTodaysprotest`, city
hall), `Theatre.ForceShowAtRandomTheatre`, `Occupation.TryCreateJobCreationSpec` and `PrivateEye.EnsureLawEnforcementWorkers`.
Self-employed registration (city hall) and the subway destination lists are UI or travel and stay as they are.

H4 (meta autonomy) is not built here. s3 ts3fixes swaps `Autonomy.ScoreInteractionsForMetaObject` too (B14, AutLive
go-live, default on), and its body can run on the shadow worker, where an EA internal call that is not on the worker's
allow-list aborts the object (s3 docs/122 §3.2-3.3). A slot test there needs positions the worker can read: a joint
design with s3, as docs/049 §3.5 says.

build pkg=5ef6dd92; icall-guard PASS. Not run in a game.

## 30. MW-10 H6: graves and the daily protest keep to their slot; the rest of the singleton sites (2026-12-05)

The §29 list, read in the decompile of the local copy. Callers come from a token scan of the IL (call, callvirt and
ldftn) in Sims3GameplaySystems and Sims3GameplayObjects [verified].

**Graves (hooked).** `GrimReaperSituation.AddGraveToRandomMausoleum(Urnstone)` puts the grave into a mausoleum drawn
uniformly over the world. It has two callers:

- `ReapSoul.HandleNPCGrave`. `CleanupAndDestroyDeadSim` calls it only when the dead Sim was not in the active household
  and the reaper is not on the active household's home lot. It keeps the grave when the household cared about the Sim.
- `LastSimCleanup`: the household's own graves, travel worlds only.

`MwLotPicksHook.GraveHook` draws uniformly over the mausoleums in the slot of the grave's position (where the Sim died):
EA's draw restricted to the slot. EA's body runs as is in a travel world, for a grave that is not in the world, when every
mausoleum is in the slot (one window: same list, same draw) and when the slot has none (`lotPicksNone`). s3 ts3fixes
does not swap this method.

**Daily protest (hooked).** `ImprovedProtestSituation.ScheduleTodaysprotest` (private, from the `PostWorldLoad` alarm)
draws the lot over the big and small parks plus the first city hall. It then draws the organizer over every
instantiated, non-selectable adult who is not a service Sim. Both draws are world-wide, so the organizer can stand in
another slot. Two swaps (`MwProtestHook`): `ScheduleTodaysprotest` sets a flag around its body, and `Create` replaces
an organizer outside the lot's slot while the flag is set. The new organizer is drawn uniformly over the Sims of EA's
filter in that slot (1/N_in each). Megaphone and Podium `AnnounceProtest` (a protest the player starts) and the debug
trigger call `Create` directly and are untouched. Not read: how the situation recruits its attendees.

**Left as they are:**

| Site | Why |
|---|---|
| `KillSim.KillSimExecute`, `KillRoommate.KillSimExecute` (story progression) | the mausoleum pick is inline, and the Sim is often not in the world, so there is no position; it needs a body swap and a home-lot reference |
| `FutureDescendantHouseholdInfo.KillDescendant` | the future world (travel) |
| `DrillHole.TriggerConvictEscape` | its only caller is the debug interaction |
| `PrivateEye.EnsureLawEnforcementWorkers` | called by `SetAttributesForNewJob`: the active career of a household Sim |
| `Theatre.ForceShowAtRandomTheatre` | no call, callvirt or ldftn site in the two assemblies |
| prom (`PromSituation.FindValidLocation`, from `Create()`) | one prom per world for every teen, the household's teens included, on a school drawn over the world; nothing anchors it to a slot, so a per-slot prom is a design choice, not a pick filter |
| graduation (`School.StartGraduationCallback`, from `ShowGraduationMessageCallback`) | the household's graduation message; the city hall pick is inline |
| `Occupation.TryCreateJobCreationSpec` | `Medical.InitiateHouseCall` (a household Sim's active career) and `SpawnJob` (a test interaction): household-facing, with the opportunities in H5 |

Boot line: `.., arrest station in, grave mausoleum in, protest organizer in`. A missing method shows as
`REFUSED <reason>`. The protest is refused as a pair: `Create` is swapped first, and the flag swap only when that worked.

build pkg=c5dca9b3; not run in a game.

**ts3fixes also swaps `ImprovedProtestSituation.Create`** (`ComboProtestLotHook`, `comboprotestlot`, from
`ApplyComboRabbitHole`). It moves a protest set on the world lot (a City Hall placed as a world-lot piece) to the combo
City Hall's lot, then calls its orig. Atlas swaps at app startup, after the script-load swaps, so Atlas is the outer
body and ts3fixes runs inside `CreateOrig`. Whichever is outer, both call their orig, so both run.

**World-lot sibling sweep (follow-up commit).** The world lot spans every slot (§3.5), so its centre is no slot
reference. Two reference sites took it anyway:

- The protest hook took the lot's centre (the case above). It now keeps EA's organizer on the world lot.
- `DisappearHook` took the centre of the lot the service NPC leaves, which is the world lot for an NPC on the street.
  It now runs EA's body there, as `FarthestHook` already did.

The other references are a Sim, an object or the home lot. The candidate side is not changed: in the animal-visit and
horse hooks, a world lot that EA draws counts as in or out of the slot by its centre. Whether EA ever draws the world
lot there is not read. Follow-up build pkg=4f7da91a.

## 31. MW-10 H5: location opportunities and job house lots keep to the home slot (2026-12-05)

docs/049 §3.5 lists four H5 methods. Two are hooked here; the other two are swapped by s3 ts3fixes and wait.

**Location opportunities (hooked).** `LotManager.ChooseNewLocationBasedOpportunities` (its only caller) puts each day's
special opportunities on lots for the active household to pick up there. `OpportunityManager.GetLotTarget` draws each
lot uniformly over the world: community lots with an object type, of a venue type, or a rabbit hole's lot. It has no
effect but that draw. `MwLotPicksHook.OppLotHook` keeps EA's pick when it stands in the slot of the active household's
home. Otherwise it adds the pick to a copy of `alreadyChosenLots` and calls EA's body again. The first slot lot drawn
this way is uniform over EA's candidates in the slot, and the hook copies none of EA's filters. With one window the first
pick is in the slot, so the draw is EA's. No candidate in the slot (EA's body returns null), or 64 draws out of it:
EA's first pick stays (`lotPicksNone`).

**Job house lots (hooked).** `Occupation.TryGetCandidateResidentialLots(JobId, out List<Lot>)` lists the home lot of
every other household in the world that passes `AddLotIfValidForNewJob`. Its callers are Stylist and InteriorDesigner
`ChooseNewRandomJobToCreate` (through the one-argument overload) and `InitializeBaseJobCreationSpec`. ts3fixes swaps
that last caller (`ComboJobHook`), not this method. `MwJobLotsHook` keeps the lots in the slot of the career owner's
home. With none in the slot, EA's list stays.

Both serve household Sims. Per §3.5's household rule they need no exemption: with one window the list and the draw are
EA's for everyone.

**Scavenger items (hooked, follow-up commit).** `ScavengerOpportunity.OnAdded` places each missing metal, gem or insect
near a lot drawn uniformly from `LotManager.GetAllCommunityLots()`. `MwScavengerHook` sets the opportunity's `Actor`
around `OnAdded`. While it is set, `GetAllCommunityLots` keeps the community lots in the slot of that Sim's home (its
position when it has no home). Each item is then drawn over the slot: EA's draw restricted to it. With no community
lot in the slot, EA's list stays. Every other caller of `GetAllCommunityLots` gets EA's list. s3 ts3fixes swaps
`OnAdded` too (`BScHook`, scavengernolot: no community lot at all skips the placing). Both bodies call their orig, and
its count reads the same list, which is never empty when EA's is not.

**Not hooked: `OpportunityManager.FindValidTargets`.** ts3fixes swaps it (`ComboOppHook.FindHook`, which adds the combo
building, then calls its orig). EA's body draws its fallback lots inline (a loop over `LotManager.AllLots` with
`GetRandomObjectFromList`), then adds map tags and FX in the same body. No seam composes there: it needs a whole body.

Boot line: `.., protest organizer in, location opportunity in, job house lots in, scavenger lots in`.

build pkg=42f56df6; icall-guard, swap-target-check and selfcheck-standdown-check PASS; not run in a game.

## 32. MW-10 H3: road-search points keep to the search centre's slot (2026-12-05)

docs/049 §3.5 (V-049-10, the guard note in item 4): the native road search behind `World.FindPlaceOnRoadOffScreen`
takes streets whose projected point lies within sqrt(3) r. A footpath search with r = 200 m (`GetPositionInRandomLot`'s
second try) reaches 346 m, past a slot's guard. "H3 ships with the first multi-slot build."

**Hook.** `MwRoadHook` swaps the script wrapper `Sims3.SimIFace.World.FindPlaceOnRoadOffScreen` (static). Its results
for every option but `Road` keep the points in the slot of the search centre `pos`, in EA's order (off screen first).
When none is left, it returns false with empty arrays. s3 ts3fixes `jobyieldroad` swaps
`ScriptCore.World.FindPlaceOnRoadOffScreen`, the native-side method this wrapper calls, so the two compose.

**Callers** (IL scan, call / callvirt / ldftn) [verified, read]:

| Caller | Option | On false |
|---|---|---|
| `Service.GetPositionInRandomLot` (service and visitor spawns, two calls: 30 m, then 200 m) | FootpathOrSidewalk | the 200 m try, then `LotManager.FindPlaceOutsideLot(lot)` next to the lot, then the entry point |
| `UFOInvasionSituation.CheckOutUFO.Run` | FootpathOrSidewalk, 50 m | the interaction ends; after true it reads `[0]`, so an empty true result would throw: the hook never returns one |
| `LearnToDriveSkill.LearnToDrive.Plan` | FootpathOrSidewalk | no extra stop; the plan runs on, and a plan with no vehicle path exits RouteFailed as before |
| `IceCreamTruckManager.AddTruckIntoWorld`, `FoodTruckManager.AddTruckIntoWorld`, `CarNpcManager.FindOffScreenPlaceOnRoad`, `TrafficManager.UpdateTrafficTask.Simulate` | Road (ice cream read; the others per §3.5's cars and trucks row) | not filtered |

The Road option is left as it is because the native search route-checks each candidate, and a plan fails across the
guard (§3.5 row). Not changed: the ice-cream truck always starts at the first non-world lot in `LotManager.AllLots`, so
in a multi-window world it always spawns in that lot's slot.

Boot line: `.., scavenger lots in, road search in`.

build pkg=c9b73aa8; icall-guard, swap-target-check PASS; not run in a game.

## 33. MW-10 H2: a spawn with no lot draws its lot from the active home's slot (2026-12-05)

docs/049 §3.5 row "Services, null lot". EA's `Service.GetPositionInRandomLot(null)` draws a lot from
`LotManager.AllLots`, but the road search runs around (0, 0, 0): the drawn lot only feeds the `FindPlaceOutsideLot`
fallback (an EA bug). With H3 the search keeps to the slot that holds (0, 0, 0), or to no slot.

**Who passes null** [verified: IL scan with a new `ldnull` mark in gscan; read]. No caller of
`GetPositionInRandomLot` (12) or `InstantiateOffScreen` (24) passes a literal null. The lot is null when a caller's
own lot is null: a Sim with no home (`LotHome`), or `LotManager.GetFarthestLot` giving none (passport return, alien
abduction and visits; H1's farthest hook keeps that pick in the slot when it gives one). So this path is rare.

**Hook.** `MwRandomLotHook` swaps `Service.GetPositionInRandomLot(Lot)` (static; ts3fixes swaps `Service::CreateSim`,
not this method). With a null lot and a live table, EA's body runs with a lot drawn uniformly among the non-world lots
whose centre is in the active household home's slot. The road search then centres on that lot's entry, and EA's
fallbacks (200 m ring, `FindPlaceOutsideLot`, the entry point) all use that lot. No active household home, or no lot in
its slot: EA's body with null (`lotPicksNone`). A lot given, or one window: EA's body.

Left of H2: the virtual home swap in `CreateSim` (`FindSimForAssignment`).

Boot line: `.., road search in, null-lot spawn in`.

Also checked (§7 of g695-lots-1204, "PAGE_READWRITE uses not audited"): the three `VirtualProtect(..., PAGE_READWRITE)`
calls in `native/atlas` change only non-executable pages. `atlas.cpp` physics root `0xFEFBCC` and `born.inl`
`kBornSlot` `0x106528C` are in TS3W.exe `.rdata` (R--); `rebase-rddirty.inl` `IatSet` writes ts3native's IAT, which
is in its `.rdata` (R--). The other 17 lines allocate new memory. No change needed.

build pkg=8146ec63; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 34. MW-10 H2: a service job prefers pool Sims whose virtual home is in the job lot's slot (2026-12-05)

docs/049 §3.5 row "Services, virtual home", the last H2 item. `Service.CreateSim(lot, sd)` replaces the job lot with
`sd.VirtualLotHome` (not for `ResortWorker` and `ResortMaintenance`). It then starts the Sim at that lot's NPC door or
level-0 elevator, or at a road point around it (`GetNPCStartPosition`). Service Sims get virtual homes from
`Household.FindSuitableServiceAndTownieAccomodations` and `Lot.VirtualMoveIn` [verified: IL scan of the
`SetVirtualLot` callers]. With slots, a Sim whose virtual home is in another slot walks in from there.

**Why not at CreateSim.** `VirtualLotHome` has no setter. It reads `Household.mVirtualLotHome` or the description's
field, so a swap around EA's body would write household state. A copy of the body would skip ts3fixes'
`Service::CreateSim` hook. The pick is the place to act.

**Hook** (flag pair, as for the protest and scavenger hooks). `MwServiceSimHook` swaps three `Service` methods. The
two seams are swapped first and are inert without the flag:
- `FindSimForAssignment(Lot)`: the base body (GrimReaper, TimeTraveler and ResortMaintenance override it). With a live
  table, a job lot that is not the world lot, and a service that is not `ResortWorker`, the first call runs with the flag
  set. Pick found: it stays. None (`lotPicksNone`): EA's body runs again as it is.
- `IsSimAssignedTask(SimDescription)` (non-virtual, one body): under the flag, a pool Sim whose virtual home's centre is
  in another slot than the job lot's centre counts as busy. EA's other filters, `CanSimBeAssignedToLot` with its four
  overrides, the servobot rule and `CreatedSim == null`, run as they are.
- `CreateNewNPCForPool(Lot)`: under the flag it gives null, so the first call never adds a pool NPC. EA's second call
  makes one when EA would.

Effect on the preferred Sim (`AlwaysTryToSendSameSim` with a household): when no preferred Sim is recorded, the first
call records an in-slot Sim. When the recorded one lives in another slot, it is skipped, and each visit gets a random
in-slot Sim. The record is not changed.

ts3fixes swaps none of the three; its `CheckForAssignment` and `AddAssignment` hooks reach this one through EA's body.
The interpreter inlines only six trivial shapes (`FreezeSwap.InlinedShape`); `IsSimAssignedTask` has a local, so its
swap holds.

H2 is now complete. Boot line: `.., null-lot spawn in, service virtual home in`.

build pkg=0b95810a; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 35. G-578 Q6: the teen hangout is drawn in the active home's slot; the left-sites of H6 (2026-12-05)

docs/049 §3.5, quota group Q6 ("one per world"). `LotManager.ChooseNewTeenHangout` draws the teen hangout uniformly
from every commercial lot of the world, leaving out the old one. It runs at load when none is stored
(`InitTeenHangout`), then by a repeating alarm every `kNumDaysToChangeTeenHangout` days. Readers [verified: IL scan]:
the high-school event `EventLearnAboutTeenHangout` and `ShowTeenHangoutTNS` (a message to the household's teens), and
`ScoreTeenHangoutForLot` / `ScoreTeenHangoutForRabbitHole` (teen autonomy toward the lot). One hangout for all slots
is most often in another slot.

**Hook.** `MwHangoutHook` swaps the static body; it does not yield. With a live table and an active household home,
EA's pick stays when its centre is in the home's slot. Otherwise EA's body draws again while the pick is out of the
slot, up to 64 times. Each call leaves out the last pick, as EA leaves out the old hangout, so the old hangout comes
back only when it is the slot's one commercial lot. No commercial lot in the slot (EA's filter, `LotType.Commercial`):
EA's pick stays (`lotPicksNone`). No active home, or one window: EA's body. ts3fixes does not swap it.

Not taken from Q6: the base camp (travel worlds) and the city hall picks (not read yet). The other quota groups (Q1
to Q5) need the per-slot tables of G-578.

**Also left (H6):** `KillSim.KillSimExecute` and `KillRoommate.KillSimExecute` (story-progression deaths). Their
mausoleum draw is inline over `Queries.GetObjects<IMausoleum>()`, and the body calls `Simulator.Sleep(0)` before
`TryToAdd`. A swap of the body or its one-argument wrapper would hold a hook frame across that yield (FreezeSwap's
limit), and the generic finder and `RandomUtil` draw cannot be swapped. Left as §30 says.

Boot line: `.., service virtual home in, teen hangout in`.

build pkg=7dedd824; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 36. G-578 Q4': the subway's travel menus list the stations of the actor's slot (2026-12-05)

docs/049 §3.5, group Q4' (travel destinations): "a destination exists, then the Sim moves there; true from another slot
and a cross-slot jump"; handling (a) same slot only.

**Read** [verified, decompiled `Sims3GameplayObjects.dll`]. `Subway+TravelTo+Definition.AddInteractions` and
`Subway+TravelToWith+Definition.AddInteractions` add one item per subway of the world (`Queries.GetObjects<Subway>()`),
each an `ItemDefinition` whose public field `mDestination` is the station. The item's target is the station nearest
the actor (`GlobalFunctions.GetClosestObject`); "travel here" is that station. `TravelTo.Run` rides from the nearest
station to `mDestination` and sets the Sim at its exit slot (`SetPosition`): with slots, a jump into another slot.
`PlayForTips` lists only the nearest station. The route planner's subway portals (`EnableSubwayPlanning`) join a route's
own start and goal, which the route guard already keeps to one slot (§20).

**Hook.** `MwSubwayHook` swaps both `AddInteractions` overrides (private nested types, found by name). After EA's call
it drops the items it added (from the list's count before the call; the list is shared with the object's other
interactions) whose `mDestination` is not in the actor's slot (`InSameSlot` at the two positions). The field is read
by reflection once per item type (a field read, no `Invoke`). Counted in `lotPicks` per listed station. One window: EA's
menu. ts3fixes swaps neither.

Left of Q4': the teleporter, the routine machine, the tablet and the hover train (EP11 `HoverTrainStation`, a portal
like the subway's). Each needs its menu read.

Boot line: `.., teen hangout in, subway menus in`.

build pkg=0b838919; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 37. G-578 Q4': a teleport gone wrong lands in the actor's slot; the hover train (2026-12-05)

**Teleporter** [verified, decompiled]. `Teleporter.TeleportToRandomLot(Sim)` (private) draws a lot uniformly over
`LotManager.AllLots` (not a tutorial lot, not the Sim's home) and returns a random outside point of it, made good with
`FindGoodLocation`. It is the "gone wrong" teleport: with slots, a jump into another slot. It does not yield, and has
no effect but its draw and a location query.

**Hook.** `MwTeleportHook` swaps it. With a live table, EA's body draws again while its point is not in the actor's
slot (`InSameSlot` at the actor's position), up to 64 times. None: EA's first point (`lotPicksNone`). One window or an
invalid first point: EA's body. ts3fixes swaps `Teleporter+TeleportToCommunityLot+Definition::Test`, not this method.
The player's own teleport target (`TeleportInteractionBase.GetTargetLot`, a lot the player picks) is left as it is.

**Hover train** (EP11). `HoverTrainStation+TravelTo+Definition` and `+TravelToWith+Definition` have the subway's
shape (§36): one item per station, the field `mDestination`, the nearest station as the target. EA lists them only in
the future world (`GameUtils.IsFutureWorld()`, a travel world), so they are not hooked.

Left of Q4': the routine machine and the tablet (their menus not read). Both read in §46.

Boot line: `.., subway menus in, teleport mishap in`.

build pkg=120aa8e9; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 38. G-578 Q5: the ghost cap counts the ghosts of the urn's slot (2026-12-05)

docs/049 §3.5, group Q5 (object caps): "ghosts (15 in world)"; handling (a) count in the slot.

**Read** [verified, decompiled; callers by IL scan]. `Urnstone.GhostsInWorld(excludePlayableGhosts)` counts the ghosts
among `Sim.VisibleActors` (every instantiated Sim). Its one caller, the 5-argument `Urnstone.GhostSpawn`, makes no
ghost once the count reaches `kGhostMaxGhostsInWorld`. With slots, other slots' ghosts use up the town's cap. s3
ts3fixes `ghostspawnargs` swaps the 4-argument `GhostSpawn`, which forwards to the 5-argument one, so its spawns reach
this count too.

**Hook.** `MwGhostCapHook` swaps `GhostsInWorld` (it has locals, so it is not an inlined shape). With a live table and
an urn in the world, it runs EA's test per Sim and counts a ghost only when its position is in the urn's slot
(`InSameSlot`). Each slot thus keeps the cap of a vanilla town. An urn out of the world (the Ghost Hunter's angry-ghost
urns are created out of it): EA's count. One window: EA's body. Not counted in `lotPicks` (a count, not a pick).

Left of Q5: the marine life spawner (its world count against its cap).

Boot line: `.., teleport mishap in, ghost cap in`.

build pkg=158e85eb; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 39. G-578 Q5: the marine life cap counts the marine life of the spawner's slot (2026-12-05)

The rest of group Q5 (docs/049 §3.5: "marine life spawner (world count vs cap, only with a selectable Sim on the
lot)").

**Read** [verified, decompiled; callers by IL scan]. `MarineLifeSpawner.SpawnObject` spawns only on a diving lot with a
selectable Sim (`IsSelectableSimOnLot(lot)`). It then refuses once `Queries.CountObjects<MarineLifeBase>()`, an inline
generic count of the whole world, reaches `GetMarineLifeCapInWorld(level)`, and next applies a per-lot cap.
`IsSelectableSimOnLot` and `GetMarineLifeCapInWorld` are private statics, each called only from `SpawnObject`, back to
back with no yield between them. ts3fixes swaps no MarineLife method.

**Why not wrap SpawnObject.** ts3fixes `jobyieldspawn` may sleep at the start of `TryPlaceSpawnedObjectInWorld`, which
`SpawnObject` calls. A hook frame on the stack across that sleep breaks FreezeSwap's no-yield limit.

**Hook** (seam pair, `MwMarineCapHook`). `IsSelectableSimOnLot` keeps the spawner's lot when it answers true. The next
`GetMarineLifeCapInWorld` takes the kept lot (and clears it) and returns EA's cap plus the marine life outside the
lot's slot (`Queries.GetObjects<MarineLifeBase>()`, `InSameSlot` at the lot's centre). The world count then reaches the
cap exactly when the slot's count reaches EA's cap. The cap is swapped first: without the lot seam it answers EA's cap.
One window or no kept lot: EA's cap. Not counted in `lotPicks`. Q5 is complete.

Boot line: `.., ghost cap in, marine cap in`.

build pkg=bf2c3dbe; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 40. G-578 Q2: the service pool cap needs no hook; Q6's city hall (2026-12-05)

docs/049 §3.5, group Q2 ("other slots use up the pool; the household lot is served first but can wait"; handling (a)
a per-slot pool, or the cap times the requesting slots). Read [verified, decompiled; callers by IL scan]:

| Use of the cap | What it bounds | Slot effect |
|---|---|---|
| `Service.CheckIfSimShouldBeAddedToPool` (`mPool.Count < GetMaxNumNPCsInPool()`, then `CreateNewNPCForPool(null)`) | the pool's pre-fill | none on service: see the next row |
| `Service.FindSimForAssignment` | not bounded by the cap: when no pool Sim is free, it makes a new pool NPC (`CreateNewNPCForPool(lot)`, `AddSimToPool`) with no cap test | busy Sims in other slots never block a job |
| `Firefighter.NeedsAssignment` (`assigned <= GetMaxNumNPCsInPool()`) | the firefighters sent to one lot | per lot, not per world |

So no job waits on the cap, and Q2 needs no hook. The one cross-slot effect left is the pick itself, which §34 keeps to
the job lot's slot. §34's first call refuses a new pool NPC only so that an out-of-slot pick cannot hide one EA would
not make; EA's second call makes one whenever EA would.

Q6's city hall (docs/049 lists "city hall picks"): the `ICityHall` uses are the graduation and career events
(`School+GraduateInCityHall`, occupation rewards, celebrations). §25 (the career place nearest the home) and §30
(graduation is a household message) cover them. No other city hall pick was found by name.

Doc only; no build change.

## 41. G-578 Q1: each slot draws the day's hot spots and dead zones as a vanilla town would (2026-12-05)

docs/049 §3.5, group Q1 (venue crowds), the `DecideTodaysHotSpotsAndDeadZones` entry ("daily random N over all public
lots").

**Read** [verified, decompiled; callers by IL scan]. `MetaAutonomyManager.DecideTodaysHotSpotsAndDeadZones` (EP3; run by
`LotManager.CleanUpLotsAndInventories`) nulls `sHotSpots` and `sDeadZones`. It draws N from
`kDailyPotentialHotSpotsMinMax`, halved when the world has fewer than 2N candidates. Then `SelectHotSpots(candidates, N)`
and `SelectDeadZones(candidates, N)` run on the same list: each draws uniformly, removes its pick from the list, and stops
when its own list holds the target. Both are private statics called only from there. ts3fixes swaps
`MetaAutonomyManager::GetTuning` and `PruneLotsThatAreNotPlayerPreferred`, not these. With slots, the N are spread over
the slots, so each slot gets fewer than a vanilla town.

**Hook.** `MwHotSpotHook` swaps both. With a live table, it groups the candidates by the slot of the venue's position (a
lot's centre, else the object's position; venues in no slot form one more group, in list order). It runs EA's body once
per group with the target raised by N: the day's list was nulled by the caller, so before each call it holds exactly the
picks made so far. Each pick also leaves the caller's list, so the dead zones never take a hot spot. Every slot thus draws
N hot spots and N dead zones, as a vanilla town would. EA's halving still reads the world's count, and in a slot with
fewer than 2N venues the hot spots come first. One window: EA's body.

Left of Q1: `Autonomy.GetDesiredNumSimsForMetaObject` and `MetaAutonomyManager.CalculateTotalDesiredNumSims` (the
ratio of desired Sims, averaged over all slots).

Boot line: `.., marine cap in, hot spots in`.

build pkg=cb5b6e97; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 42. MW-10 line of sight: no object is seen from another slot (2026-12-05)

docs/049 §3.4 ray census, the `World_CanSeeObject 0x789DD0` row ("across slots the ray crosses the empty guard and reports
'can see'"; fix: answer false when the objects are in different slots), and the MW-10 plan item `CanSeeObject` (G-565).

**Read** [verified, decompiled; callers by IL scan]. `Sims3.SimIFace.World.CanSeeObject(Vector3 start, ObjectGuid target,
bool bIgnoreWindows)` is a one-call wrapper of `gWorld.CanSeeObject` (14 bytes of IL with a call: none of the six inlined
shapes). Script callers: `Sim.CanSeeObject` (vision cone first; a false tries the target's parent; used by reactions,
`ReactionBroadcaster.GetInRadiusSims`, paparazzi, animal watching, view and meditate routes), `Sim.CouldSeeObject`, and
`FirePit.ChairSlotCanSeeFirePit`. The other native site (route goal building, `0x75AC22`, s3 docs/105) does not go through
the script; a route stays in its slot. ts3fixes swaps neither this method nor `ScriptCore.World.CanSeeObject`.

**Hook.** `MwCanSeeHook` swaps the wrapper. With a live table it answers false when `start` and the target's position stand
in two different slots (`MwSameSlotCore.SlotOf`). Either end in no slot, a target in an inventory, or a guid with no object:
EA's answer. The start slot is tested first, so the object lookup runs only when the ray starts in a slot. One window: EA's
body. The ts3fixes shadow worker has no `CanSeeObject` on its allow-list, so a worker path here aborts on EA's call
already; the hook adds no new abort.

Counter: `MwLotPicks.sPicks` per forced false. Boot line: `.., hot spots in, line of sight in`.

build pkg=dc20165b; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 43. MW-10 ray clip: a segment ray ends at the edge of its start's slot (2026-12-05)

docs/049 §3.4 ray census (G-565): "one wrapper at the entry of `0x686FD0` that clips the segment (x and z) to the slot
rectangle holding its start covers all 28 sites; a ray inside one slot is unchanged, so it is exact". §42 did the
`CanSeeObject` half; this is the wrapper.

**Read** [verified, disassembly of TS3W.exe Steam 1.67]. `PhysicsWorld_RayCastSegment 0x686FD0` is thiscall with five
stack arguments (from*, to*, type, hit*, flag; `ret 0x14`); `from` and `to` are read with `movaps` (16-byte aligned).
It casts along the unit direction (`0x681E50`) and writes `hit+0` = the hit's distance over the segment's length. It
answers a hit only when that is below 1, and writes position (+0x10), normal (+0x20) and ids (+0x30..+0x38). So a
shorter segment keeps every hit nearer than its end, and the fraction is of the segment it was given. The entry is
`push ebp; mov ebp, esp; and esp, -16` (6 bytes); edx is set before it is read.

**Hook** (`native/atlas/multiwindow.cpp`, new switch `[MultiWindow] RayClip`, default 0, needs `SameSlot=1`). A
`jmp` at `0x686FD0` goes to a fastcall C hook (thiscall plus edx); EA's body runs through a stub with the displaced
prologue. The hook asks `AtlasLrSlotRect` (`longroute.cpp`: the same-slot table the route guard reads, shared lock,
fresh within 6 s, two slots or more) for the slot holding `from`. If `to` lies past that slot's edge, EA gets an
aligned copy of the segment cut at the edge (`MwRayCut`), and after a hit the fraction is scaled back by the cut
factor. A ray inside its slot, starting in no slot (the guard), or with no table goes to EA unchanged. Installed through
the patch registry after a self-check, a byte check of the entry and four EA shapes the stub relies on, Steam 1.67 only;
lines `atlas:mw rayclip ...`. Counters: `MultiWindowNative.IsoCount(7)` (rays clipped), `(8)` (installed), shown as
`rayClips=` on the `atlas:mw sameslot quit` line.

Self-check (`rundll32 atlas.asi,AtlasSelfCheckMultiWindow`): `atlas:mw rayclip self-check PASS (13 checks)`. It covers
the cut on each edge, the nearer of two edges, an end on the edge, a NaN, and the hook bytes with their roll-back. It
also runs the hook against a stand-in for EA with a two-slot table: an aligned copy ends on the edge, the other arguments
pass as given, the fraction is scaled and counted; a ray inside its slot, one starting in the guard, and no table are
unchanged. Rebase self-check PASS 1173, isolate 24, multiwindow 22.

Not run in a game; no queue sets `RayClip=1` yet. A queue that tests it needs `SameSlot=1`, `RayClip=1` and a moved
mask, and should read `atlas:mw rayclip installed` and `rayClips=` above 0 after camera moves near a slot's edge.

build pkg=de575fc9; icall-guard, swap-target-check, selfcheck-standdown-check PASS.

## 44. MW-10 world-lot review: no new hook (2026-12-05)

docs/049 §3.5, the "World lot" row (`GetWorldLot()` and "same lot" tests: one world lot spans every slot, so a lot
filter does not separate slots; marked inferred) and the MW-10 plan item "world-lot review".

**Census** [verified, IL scan of Sims3GameplaySystems and Sims3GameplayObjects]: 32 methods call
`LotManager.GetWorldLot`. Decompiled where the class was not plain from the name:

| Kind | Callers | Slot effect |
|---|---|---|
| a "not the world lot" guard | `SpawnJob.Definition.Test`, `Burglar.BurglarSpawnHelper.SpawnBurglar` (the household's own lot), `FieldTripSituation` constructor, `FieldTripSituation.RabbitHoleFieldTrip.Definition.Test`, `Phone.RandomInvitationCall.GetQueryResponse` and `OnAnswered` (the caller's home) | none |
| "no lot: the world lot" fallback | `GameObject.Dispose`, `GameObject.InternalOnSetLotCurrent`, `ReactionBroadcaster.Init` (the pulse is radius-limited; its sight test is §42), `DrillHole.EscapeFromDrillHole.Run` (after `GetFarthestLot`, hooked in §21), `Teleporter.TeleportInteractionBase.GetTargetLot` (§37), `InteriorDesigner.WatchRenovation.GetTargetLot` | covered or none |
| local by radius | `BusyCrowd.Create` (150 m around one fixed point); local autonomy on the world lot (`Autonomy.ScoreInteractionsForLocalAutonomy` takes `FindClosestLotForLocalAutonomy`: the nearest known lot under `kDistanceThresholdForClosestLot`, value not read) | none while that threshold stays under the 256 m guard [inferred] |
| travel, debug, UI | `TravelUtil` and `MovingWorldUtil` triggers (4), `Sim.DEBUG_GoTo*World` (2), the three map tags' `IsSimInContainer`, `Camera.GetClosestVisibleLot`, `Commands.OnLogObjectsOnLot`, `Bin.PlaceHousehold`, `TestSituation` | none |
| world-wide by design | `PondManager.OnPondStateChanged` (season pond state); `Autonomy.ScoreInteractionsForMetaAutonomy` | H4 (joint with s3) |
| not read | `MailCarrierSituation.RunFromDog.Run` (the decompiler failed), `SimRoutingComponent.CheckAndUpdateForHouseboats`, `FieldTripSituation.BringAdultToSchool` and `OnAdultArrived` | school and boat routes from the Sim's own place [inferred] |

The field trip's rabbit hole is set outside the school's alarm path (`School.BeginFieldTrip` only reads
`sFieldTripRabbitHole`); the rabbit-hole interaction that sets it is player-picked, not a random draw.

**Result.** No `GetWorldLot` caller draws from the world lot's objects across slots; the world-lot draws found in this
pass are hooked already (§21, §37) or radius-limited. "Same lot" tests between two world-lot objects stay unhooked:
both ends are on the world lot only when both stand outside every lot, and the reach checks that follow use EA
distances. The docs/049 row moves from inferred to read, with H4 and the not-read rows left.

Doc only; no build.

## 45. MW-2: the third caller of the node test skips internal nodes too (2026-12-05)

§16.5 item 9, first half (§16.1 table, the `+0x04` bits 3-23 row). [verified, disassembly of TS3W.exe Steam 1.67]

The third caller of `0x667960` sits in `0x66B6E0` (`ret 0x1C`). At `0x66B76E` it loads the node's `+0x04`, keeps the
kind (`and dl, 3`) and compares it with `bl` (`0x66B774`); equal jumps past the call to `0x66B787`. `ebx` is set to 1 at
`0x66B72E`, before the loop head `0x66B733`. The loop writes it once more: `lea ebx, [eax + 4]` at `0x66B85E`, stored
at `0x66B861`, then `mov ebx, 1` at `0x66B864`, three instructions later, with no jump landing between them. The back
edge is `0x66B8B9` (to `0x66B733`); `pop ebx` and `ret` follow the loop. Calls keep `ebx` (callee-saved). So `bl` is 1
at the compare on every pass, and kind 1 is the internal node the maker `0x628B70` makes.

All three callers of the node test (`0x66ACA1`, `0x669D59`, `0x66B76E`) skip an internal node, so the test never reads an
internal node's bits 3-23. The §16.1 row is now verified. The second half of item 9 (does every user of the node pool
hold the routing lock) stays inferred, for the first masked game job.

Doc only; no build.

## 46. G-578 Q4': the Routine Machine's random community lot keeps to the actor's slot (2026-12-05)

The two Q4' rows §37 left: the routine machine and the tablet. Both are Store objects in `Sims3StoreObjects.dll`, which
the earlier type search did not cover.

**Routine Machine** [verified, decompiled; callers by IL scan of all `Sims3*.dll`]. Its teleports are private sealed
classes under `RoutineMachine`, each choosing a destination in `PreTeleport(out IGameObject, out Lot)`:

| Class | Destination | Slot effect |
|---|---|---|
| `TeleportToShop` | `CarOwnable.ChooseStore` (the player's map-tag picker) | player pick: left |
| `TeleportToGym` | the one gym, else `CarOwnable.ChooseLot` | player pick: left |
| `TeleportToWorkOrSchool` | the Sim's own work or school | own place |
| `TeleportToCommunityLot` | autonomous: `RandomUtil.GetRandomObjectFromList` over `CarOwnable.GetValidCommunityLots(Actor)`; else `ChooseLot` | **autonomous draw crosses slots** |
| `TeleportToPointDestination` | the clicked point when the machine has `PerfectTeleportation` or the 85 % roll (`kChanceOfSuccessWhenTeleportAnywhereIncomplete`) holds; otherwise `locationSuccess` = false and a uniform draw over `GetValidCommunityLots(Actor)` | **the mishap crosses slots** |

`GetValidCommunityLots(Sim)` is every community lot with a venue type, not the actor's current lot and not a hidden
tomb, over `LotManager.AllLots`. Its other callers are the car's visit-community-lot menus and the reward Teleporter's
`TeleportToCommunityLot`; each passes the list to `ChooseLot`, a player picker, so the list itself is not filtered.

**Hook.** `MwRoutineHook` swaps both `PreTeleport` overrides (found by `GetNestedType`, non-public). Each runs EA's body
first. `CommHook` acts only when the interaction is autonomous; `PointHook` only when `locationSuccess` (a private
bool, read by `FieldInfo`) is false. With a live table, a picked lot outside the actor's slot (`Same` at the actor's
position against the lot's centre) is replaced by a uniform draw over the valid lots in the slot, and the target lot
is that lot's `LotCurrent`, as in EA's body. A pick inside the slot is kept, so over both draws each lot in the slot
has probability 1/k (k = valid lots in the slot), the same as a vanilla town of that slot. No valid lot in the slot:
EA's pick (`lotPicksNone`). One window: EA's body. Neither method yields; ts3fixes swaps neither (it lists
`TeleportBase::ConfigureInteraction` only in a shadow census).

**Tablet** [verified, decompiled]. `Sims3.Store.Objects.Tablet` has no lot draw: its only lot method is
`GetBooksOnMyLot` (the reading menu, the actor's own lot). The tablet's travel row in docs/049 has no EA code behind it
in this build.

Q4' is now fully read: subway (§36), teleporter (§37), hover train (§37, future world only), routine machine and
tablet (this section).

Boot line: `.., teleport mishap in, routine machine in, ghost cap in, ..`.

build pkg=ce478cba; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 47. MW-10 ray clip: the 28 calls, not the entry; ts3native's route gate owns the entry (2026-12-05)

**Fault** [verified, game log]. Run atlas-mw2-1205m (Atlas ac1c795, `RayClip=1`) was void after 1.4 min: ts3native's
self-check failed with `FAIL route gate closures: sites 0x1DFFFFF of 0x1FFFFFF, async ready 1; async START stays
refused`. The missing bit 0x200000 is the route gate's site 21, `PhysicsWorld_RayCastSegment` at 0x686FD0
(s3 `native/ts3native/rtsites.cpp`, `RT_QREAD`, 6 bytes `55 8B EC 83 E4 F0`): the entry §43 detoured. Atlas installed
first, so ts3native found a jmp instead of its prologue. Had ts3native gone first, Atlas would have logged
`shape-mismatch` and written nothing. §43 did not check the ts3native site tables: my miss.

**Fix.** The entry stays EA's (and ts3native's). `MwRayInstall` retargets the rel32 of every direct call instead: 28
`E8` sites (the list in `kMwRayCalls`; capstone xref of the Steam 1.67 copy; no other reference to 0x686FD0 in the
image). The hook has the entry's shape (fastcall = thiscall plus edx, `ret 0x14`), so a retargeted call calls it as it
called EA, and the hook calls EA through 0x686FD0, which keeps ts3native's detour in the chain. The naked trampoline
(the displaced prologue, then 0x686FD6) is gone. Install needs every site to be `E8` to 0x686FD0 and the four body
shapes (§43) to match, else it writes nothing; a failed write rolls back the sites written. The self-check's byte test
now retargets a call in a buffer and back (13 checks, 8 without the stand-in). Log line:
`atlas:mw rayclip installed: 28 segment ray calls of 0x686FD0, 4 shapes; ...`.

**Sweep** [verified, a script over both trees' patch tables]: each Atlas native site (address and length) against
each s3 native site. 18 overlaps. One is a write: this ray entry. The other 17 are Atlas read-only shape checks of an
entry ts3native may detour:
- `rebase.cpp`'s `kShape` accepts a ts3native detour (`SiteOk` == 2).
- `physrebuild.cpp`, `rebase-gaps.inl`, `rebase-strip.inl`, `rebase-uh.inl` and `rebase-wr.inl` compare exactly. A
  ts3native detour there makes that Atlas piece SKIP (no write, no fault). Their ts3native sites are the `[Verify]`
  probes (default off), `loadprof`, `routephases`, `routesnap`, `values` and the vcall sites. Which of these are on in
  the test profile was not read; no run so far logged a SKIP for them.
- `rebase-gaps.inl` 0x686FBB against `ts3bytes-retail167.h` 0x686FBA: a retail port table, not a Steam patch.

None of the 28 call sites overlaps an s3 native site.

asi built at 4383eb6+dirty (commit field: the next commit); `AtlasSelfCheckMultiWindow` rayclip PASS (13 checks), all
asi self-checks exit 0. Rerun queued as atlas-mw2-1205n.

## 48. G-578 Q4' sibling sweep of the Store objects: wormhole, hot springs, dragon summons, balloon (2026-12-05)

The Routine Machine (§46) sat in `Sims3StoreObjects.dll`, which no leakage census had scanned (docs/049 §3.5 and
§21-§45 read `Sims3GameplaySystems` and `Sims3GameplayObjects`). Sweep of that DLL [verified, IL scan; each hit
decompiled]: callers of `LotManager.AllLots`, `AllLotsWithoutCommonExceptions`, `GetAllCommunityLots`,
`CarOwnable.GetValidCommunityLots`, `Sim.VisibleActors` and the non-generic `Queries.GetObjects`.

| Hit | What it draws | Handling |
|---|---|---|
| `StasisChamber.GetRandomWormholeExit(actor, bJustParks, out pos, out fwd)` (the random wormhole) | a community lot or park, uniform over `GetEligibleWormholeLots` (`LotManager.GetAllCommunityLots`), redrawn without the lots that have no landing spot | **hooked** (`MwWormholeHook`) |
| `StasisChamber.WormholeSelf.ChooseLocation` | the player's map-tag picker over the same list | player pick: left |
| `WishingWell.ExploreUndergroundCaves.Run` | the hot spring the Sim comes out of, uniform over `GetHotSprings(well)` (every `hotSpringClassic` of every lot) | **hooked** (`MwHotSpringHook`) |
| `BabyDragon.Friend.InitialSetup`, `BabyDragon.SomeoneNew.InitialSetup` | the target Sim, uniform over the actors of every lot (friends, or not friends); `RunFromInventory` cancels the target's queue and routes it to the actor | **hooked** (`MwDragonPickHook`) |
| `HotairBalloon.FlyTo.Run`, autonomous | the landing lot, uniform over `GetValidFlyToLots(actor)` (every lot but the current one); not autonomous: `ChooseLot` | **hooked** (`MwBalloonHook`) |
| `BabyDragon.Haunting.GhostsInWorld` | the haunting's ghost cap (`kGhostMaxGhostsInWorld`) over `Sim.VisibleActors`, as `Urnstone.GhostsInWorld` (§38) | left: static, no position, and its callers (`Run`, `RunFromInventory`) yield; needs a flag on the haunting's own start |
| `BabyDragon.EnhanceParty.RunFromInventory` | adds party points to every party in town | world-wide by design: left |
| `SaunaClassic.GetSimsInFootprint` | the sauna's own footprint | local |

**Hooks** (all: one window = EA's body; no candidate in the slot = EA's list or pick, counted in `lotPicksNone`):

- `MwWormholeHook`, a flag pair. `ExitHook` (on `GetRandomWormholeExit`) sets the actor's position and a flag around
  EA's body; `ListHook` (on `GetEligibleWormholeLots`) keeps the lots in that slot only while the flag is up. EA's draw
  then runs over the slot, landing-spot test and all, with no extra jig (each try of EA's makes and destroys one). The
  player's picker and both menu tests read the whole list. The list hook is patched first, as for the protest (§30).
- `MwHotSpringHook` on `GetHotSprings(target)`: the hot springs in the well's slot. Its menu test reads the same list,
  so the menu shows where EA's would.
- `MwDragonPickHook` on both `InitialSetup` overrides: EA's body again while the target (`mTargetSim`; each class
  declares its own private one, §52) is outside the actor's slot, up to 64 times, as the teleport mishap (§37); then the first
  pick is put back. `InitialSetup` does not yield.
- `MwBalloonHook` on `GetValidFlyToLots(actor)`: the lots in the actor's slot while the actor's current interaction is
  an autonomous `FlyTo` (its `Run` yields, so the list is the seam). The player's flight and the menu test read the
  whole list.

ts3fixes swaps none of these methods (`docs/data/ts3fixes-swap-targets.txt`; its `BabyDragon` and `WishingWell`
entries are other methods).

**Limit of the sweep.** The scan lists direct calls only, and it misses generic instantiations:
`RoutineMachine.TeleportToShop`'s `Queries.GetObjects<ShoppingRabbitHole>()` did not show in the `GetObjects` list.
World-wide object queries by type in the Store DLL were swept in §49 instead. Seen while reading:
`RoutineMachine.TeleportToShop` (a player picker over every store, left).

Boot line: `.., teleport mishap in, routine machine in, wormhole in, hot spring exit in, dragon summons in, balloon
flight in, ghost cap in, ..`.

build pkg=1ef1366e; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 49. G-578 Q4' Store sweep, generic queries: the Spell Book's summons draw over the caster's slot (2026-12-05)

§48's limit closed: gscan's default mode lists the generic `Queries` finders with their type argument (`any` lists
only non-generic calls). The Store DLL has 23 such sites [verified, IL scan]; the ones with one argument (a lot) or two
(a point and a radius) are local. The six with none query the whole town:

| Site | Use | Handling |
|---|---|---|
| `SpellBook.CastSpell.SpellSummon` `GetObjects<Urnstone>()` | with the occult chance: a random urn whose ghost already exists; `GhostSpawn` puts that ghost at the caster | left: the urn list is inline; see below |
| `BabyDragon.Haunting.FindUrnstone` `GetObjects<Urnstone>()` | a random urn with no ghost out | no caller found (direct calls and `ldftn`) |
| `CrystalBall.GiveFreeStuff` `GetObjects<Urnstone>()` | ids of dead Sims for a mailbox gift | no position |
| `IndustrialOven.HireNewChef` `GetObjects<IndustrialOven>()` | the chefs other ovens already have, excluded from the hire | no position |
| `RoutineMachine.TeleportToShop` `GetObjects<ShoppingRabbitHole>()` | the player's store picker | player pick (§46) |
| `Tablet.ShopForBooksOnTablet` `GetObjects<Bookstore>()` | a bookstore's stock for the tablet's shop dialog | no travel |

**Spell Book summons** [verified, decompiled]. `CastSpell.SpellSummon` (without the occult branch) draws a random Sim
from `Household.AllSimsLivingInWorld()`, and `SpellSummonRelation` a random relative; each pushes `SpellTeleport` on
the drawn Sim, which puts it at the caster's jig: a jump from another slot. Both build their lists through the static
predicate `CastSpell.CanSummonSim(caster, candidate)`, its only two callers.

**Hook.** `MwSpellSummonHook` swaps `CanSummonSim`: EA's answer, and with a live table the candidate's Sim must also be
in the caster's slot (both have a `CreatedSim`; otherwise EA's answer). Each spell then draws over the slot. Unlike the
lot picks there is no fallback to EA's draw: a slot with no candidate fails the spell, as a town with none does (the
predicate cannot see the whole list). Each candidate refused for its slot counts in `lotPicks`.

**Left.** The occult branch of `SpellSummon` (a random existing ghost moved to the caster): its urn list is an inline
generic query in a body with side effects (`GhostSpawn`, `AddNext`), so neither a list seam nor a redraw composes.

Boot line: `.., balloon flight in, spell summons in, ghost cap in, ..`.

build pkg=af90cffe; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 50. G-578 Q5 (Store): the dragon haunting's ghost cap counts the asking Sim's slot (2026-12-05)

§48 left `BabyDragon.Haunting.GhostsInWorld(excludePlayableGhosts)`: the same count as `Urnstone.GhostsInWorld` (§38)
over `Sim.VisibleActors`, but static and with no position. Its callers `Haunting.Run`, `RunFromInventory` and
`Definition.Test` refuse the haunting at `kGhostMaxGhostsInWorld` [verified, decompiled].

**The asking Sim** [verified, decompiled]. A Sim's interactions and autonomy run on the Sim's own script task, and EA
reads that: `Sim.LoopIdle` throws when `Simulator.CurrentTask != ObjectId` (unless the caller is its sync partner).
So inside those callers `GameObject.GetObject<Sim>(Simulator.CurrentTask)` is the actor.

**Hook.** `MwDragonGhostHook` swaps `GhostsInWorld`: with a live table and a Sim on the running task, EA's test per
Sim, counting a ghost only in that Sim's slot, so each slot has the cap of a vanilla town. Another task (the pie menu
builds its tests on the UI task) or one window: EA's count. EA's count is never below the slot's, so the player's menu
can hide a haunting that the slot's count would allow, and only while other slots hold ghosts; the autonomous test and
`Run` use the slot's count. Not counted in `lotPicks` (a count).

The same reading of `Simulator.CurrentTask` would serve other static counts with no position; none is open in this
list.

Boot line: `.., spell summons in, dragon ghost cap in, ghost cap in, ..`.

build pkg=fa60b8a9; icall-guard, swap-target-check, selfcheck-standdown-check PASS; not run in a game.

## 51. G-578 Q1: the desired-Sims ratio stays EA's; three Atlas swaps sit on ts3fixes' autonomy worker list (2026-12-05)

§41 left the ratio half of Q1 [verified, decompiled]. `Autonomy.GetDesiredNumSimsForMetaObject(venue, tuning, hours24,
..)` returns the venue's desired Sims times `min(1, LotManager.Actors.Count / MetaAutonomyManager.GetTotalSimsRequired(
hours24))`. The denominator is `sTotalSimsRequired`, a 24-point `DesireCurve` that `CalculateTotalDesiredNumSims`
builds each hour from every public venue. With slots, both counts span all slots, so each venue gets the share
averaged over the slots. A per-slot share differs from it only when the slots differ in actors per desired Sim.

**Not built.** One curve cannot hold a share per slot, so the seam is `GetDesiredNumSimsForMetaObject` itself. Its
callers are the venue scores (`Lot`, `RabbitHole`, `GardeningMetaObject`, `WorldPondHelper` `HowMuchItWantsSimToCome`,
`GoHome` and `GoToVirtualHomeMeta` scores, the rabbit hole's followers), so it runs on every meta-autonomy search. Both
overloads are on the allow-list of s3 ts3fixes' autonomy worker (`AutShadowLists.cs`). A FreezeSwap there trips
AutShadow's L3 check (see the sweep below): the worker would be off for every load with multi-window on. The gain
(unequal slots only) does not pay for that.

**Sweep** [verified, names and declaring types]. Every method name Atlas swaps (`FreezeSwap.Patch` and the `Hook` /
`FarDesc.Site` wrappers in `mods/atlas/src`, 83 names) against the 511 names in `AutShadowLists.cs`: three Atlas
swaps are on the worker's list. `Household+Members.GetActorsOfType` (Freeze, `FzMembersHook`), `SimDescription.Find`
and `MiniSimDescription.Find` (FarDesc, `FdHooks`). The other shared names are other types (`Motive.get_Value`,
`BestScores.Add`). FreezeSwap copies the hook's header bytes 0 to 0x17 over the game method, `+0x08` (the class)
included, so AutShadow's L3 check (`MonoMethod+0x08` == the declaring class) and its IL-hash sweep (G-M6) see a
foreign swap and turn the worker off for that load: it fails safe, the hooks never run on the worker. AutShadow is
off by default (offline only), so this costs nothing today; with Freeze or FarDesc on, AutShadow cannot run beside
them. FreezeSwap's header now lists the three. A new Atlas swap on that list would do the same.

Left of Q1: this ratio. Nothing built; no boot line change.

## 52. Game run `atlas-mw2-1205n`: the mask probe passes; the dragon summons hook was refused (2026-12-05)

One job, `atlas-mw2-mask-probe-sv-local` (M6: `[Rebase] Enable=1 WorldLotTree=1 LotEntries=1 AutoSlide=0`,
`[MultiWindow] Mask=1 MaskProbe=1`), code `2e709ea`, package `fa60b8a9`, 10.3 min. Every step passed; the job failed
on one log rule only, the boot line of §48.

**The probe (§17.3) passed in the game.** `UH-1 mask probe (TEST ONLY, MaskProbe=1): PASS`. Lot entry trees 312 in 92
entries, the world lot has none; internal nodes 60844, leaves 148467; count not 1: 0, parent link not the node above:
0, without a child: 0, another vtable: 0. EA's maker `0x628B70` gave the pool's head node, fresh (kind 1, count 1, no
parent, no child); EA's release `0x664CE0` emptied the slot and the head was as before; 0 bytes of the block had to
be put back. No tree was written. The identity step after it: `RESULT PASS identity step (0, 0)`. What the tree step
takes for granted about EA's trees held on every tree of this save; §17.5 item 1 still wants a real step.

**The ray clip (§47) installed**: `28 segment ray calls of 0x686FD0, 4 shapes`, its self-check 8 of 8.

**The boot line**: 29 of 30 entries in; `dragon summons REFUSED no dragon summons`. Cause [verified, ILSpy on
`Sims3StoreObjects.dll`]: `BabyDragon.Friend` and `BabyDragon.SomeoneNew` each declare their own `private Sim
mTargetSim`; neither derives from the other. `Dragon()` looked for one field up `Friend`'s bases and asked that its
declaring type be a base of `SomeoneNew`, which fails. Fixed: one `FieldInfo` per class (`DragonTarget`, declared
only, type `Sim`), and the hook reads the field of the class it runs for. The sweep of the other reflected fields in
the MW hooks: `RoutineMachine.TeleportToPointDestination.locationSuccess` (declared there; `routine machine in` on
this boot line) and the subway menus' `mDestination` (looked up on each definition's own type): neither has this
fault.

build pkg=d9772f93; icall-guard, swap-target-check, selfcheck-standdown-check PASS; the fix not run in a game.

## 53. G-570: lot scoring keeps Max Active Lots in the camera slot (MW-6 site 5) (2026-12-05)

docs/049 §3.2 (lot scoring row) and fact 12: EA scores every lot by camera distance each update and keeps the best
`Max Active Lots` active (their objects in the scene). Lots of a neighbouring slot can take those places from far lots
of the camera slot. The rule there: lots outside the camera slot score as unreachable.

**EA's code, read in the Steam 1.67 image [verified, capstone]:**

- The scorer `0xC6C290` (main thread; ts3native's lotstream measures its entry) builds one record per lot `{lot,
  distSq, priority, score}`. Priority is 4 for the focus lot (`0xC60D30`), 3 for the lot under the camera point
  (`0xC7E1B0`), else `[lot+0xC4]` (`0xAB1870`). It partly sorts the records (`0xC64050`: the higher priority first, then the lower score), then walks the
  first `cap` of them: while fewer than the
  cap are active, a record with priority > 0, or with `distSq` under the Lot LOD distance squared, is activated
  (`0xAC20E0` 1); every other lot is deactivated (`0xAC20E0` 0).
- The distance `0xC62D80` (thiscall; point*, lot*, float* distSq; `ret 0xC`) writes the squared distance from the
  point to the lot's box and returns the score in st0: that distance, less a bonus `[this+0xE0]` when the lot is
  already active (`0xAB1860` = `[lot+0xC1]`, hysteresis). Its only caller is the scorer, at `0xC6C5D7` (a scan of
  every `call` / `jmp` rel32 in the image found no other).

**Built.** A sixth Isolate site (`native/atlas/multiwindow.cpp`): a `call` to `MwLotStub` in place of EA's `call
0xC62D80` at `0xC6C5D7`, as site 3 (on-screen plane test). When all four corners of the lot (`+0x134`, world x and z
pairs, the same fields the rebase shifts) lie beyond one edge of the camera rectangle, the stub writes `FLT_MAX` as
`distSq` and returns `FLT_MAX` as the score. The lot then sorts last and fails the LOD-distance test, so it goes
inactive unless its priority is above 0. Otherwise the stub jumps to EA's function with the arguments as they were.
A lot across an edge, touching it, turned past a corner without lying wholly beyond one edge, or with a NaN corner
keeps EA's score.

- The household: a lot of priority > 0 (the focus lot, the lot under the camera point, a lot whose script priority
  `[lot+0xC4]` is set) is activated whatever its distance, as EA does. A lot's active state adds its objects to the
  scene or takes them out (docs/049 §3.5: inactive is vanilla for a lot far from the camera); no sim state is written.
- Install: with the other five sites, all or none, under `[MultiWindow] Isolate=1` on Steam 1.67 after the self-check.
  Shapes: the call bytes, EA's entry `0xC62D80`, its `ret 0xC` at `0xC63034`, and the scorer's next instructions at
  `0xC6C5DC` (it reloads edx / ecx and pops the score, so the stub may use eax, edx and xmm).
- `IsoCount(6)` is the number of lots sent far; the script's isolate lines add `lotsFar=`. The install line now ends
  "fog markers, lot scoring)".
- ts3native: no table entry overlaps `0xC6C5D7` (overlap.py, ts3native and Atlas sources); its lotstream hook is the
  scorer's entry `0xC6C290`, 6 bytes, which this site does not touch.

**Checks.** The isolate self-check (now 27): nine lot cases (inside, wholly beyond each edge, across, touching, turned
past a corner, NaN) against the rule, and the stub on a fake lot: `FLT_MAX` as score and `distSq`, `ret 0xC`, the tally
restored. A mutant that drops the high z edge fails the lot case. The whole rebase self-check 1173 PASS, icall-guard,
swap-target-check, selfcheck-standdown-check PASS. Not run in a game: Isolate has not run yet (the T-MW3 job).

## 54. G-571: the camera stays in the camera slot (MW-6 camera clamp and cut) (2026-12-05)

docs/049 §3.2 (camera row), §6.6 and fact 11: EA clamps the camera target to the world box less 50 m. With several
slots in one world box the camera can pan from the camera slot into a neighbouring slot, where Isolate culls
everything. The rule there: clamp to the camera slot's live rectangle; selecting a Sim in another slot cuts the camera.

**EA's code, read in the Steam 1.67 image [verified, capstone; docs/021 §8]:** the main camera update `0x976FC0` loads
the world manager into edi (`mov edi, [0x11ECBC4]` at `0x978AF5`) and the inset 50.0 (`[0xFED328]`, read at
`0x978CA7`). It reads each bound once, with an 8-byte `movss xmm0, [edi+N]`: `0x978CD3` (+0xB8, z0), `0x978D08`
(+0xB4, x0), `0x978D53` (+0xC0, z1), `0x978DA7` (+0xBC, x1). It adds or subtracts the inset, and the compares that
follow clamp the target. The flags are dead after each read: the next flag reader comes after a `sar` / `and` that
sets them again. eax is live and is kept.

**Built** (`native/atlas/multiwindow.cpp`, `mods/atlas/src/MultiWindow.cs`):

- Four `jmp` hooks, one on each bound read. Each stub reads the camera rectangle's matching edge in place of EA's
  bound while the rectangle's new `clamp` flag is set, else EA's own load; then it jumps back to the next instruction.
  `MwRect` has EA's bound order, so a site reads `rect + N - 0xB4`. `clamp` is set by `MwIsoSet` when the rectangle is
  on and is wider and deeper than the two 50 m insets (100 m); a narrower rectangle keeps EA's world box. The
  rectangle is the double-buffered one Isolate already keeps, so the stub reads one pointer and never a torn rectangle.
- Install: `[MultiWindow] CameraClamp=1`, run at the end of a successful Isolate install (it reads Isolate's
  rectangle and is self-checked with it; no extra registry slot). All four or none, after shape checks: the four reads,
  the WM load, the inset load and value 50.0, and the four resume instructions. Off, or Isolate off: no byte written.
  `IsoCount(10)` = 1 when installed.
- The cut (docs/049 §6.6): when the camera rectangle is set and the camera target lies outside it (the player selected
  a Sim in another location), the script calls EA's `CameraController.SetPositionAndTarget` with the Sim (or its
  rabbit hole) as the target and the old view offset kept, before the rectangle goes to the native half. Without it
  the clamp would drop the target on the rectangle's nearest edge. A target already inside is left to the clamp.
  The isolate log lines add `cameraCuts=` (or `cameraClamp=off`).
- Left out of §6.6: the frame of black or fog over the cut and Apex's camera-cut notice (no Apex work), and zeroing
  the camera velocities (EA's setter is used as is; the slide's `CamVelZero` runs inside its gated pass only).
- The household: camera only. No sim, lot or object state is written; the clamp moves the view, the cut moves it once.
- ts3native: no table entry overlaps `0x978CD3`, `0x978D08`, `0x978D53` or `0x978DA7` (overlap.py, ts3native and
  Atlas sources).

**Checks.** The isolate self-check (now 29): the stub body on a fake WM returns each rectangle edge with eax kept for
a 200 m rectangle, and EA's box for a 100 m one and for a rectangle that is off; each camera hook is a `jmp rel32` to
its stub with three no-ops, and the roll-back restores EA's bytes. A mutant that tests `on` instead of `clamp` fails
the 100 m case. The rebase self-check 1173, icall-guard, swap-target-check and selfcheck-standdown-check PASS; the
package builds. Not run in a game: Isolate has not run yet (the T-MW3 job).

## 55. G-564: sound events outside the camera slot are dropped (MW-6 site 6) (2026-12-05)

docs/049 §3.2 (audio row): EA drops a new sound event whose emitter lies more than 200 m from the camera point. With
several slots in one world box, the camera eye at 350 m zoom can bring another slot's emitters inside 200 m. The rule
there: drop events and park emitters outside the camera slot.

**EA's code, read in the Steam 1.67 image [verified, capstone]:** the sound-event start `0x9442D0` (thiscall, `ret
0x10`) reads the emitter position into `[esp+0x30]` with the call at `0x944359` (`0x959640`), subtracts the camera
point `[edi+0x60]`, stores the squared distance over the position (`0x944385`) and compares it with `[0x1043644]` =
40000 (`0x944390`); `ja` goes to `0x94493B`, the function's `return 0` epilogue (`pop edi, esi, ebx`, `ret 0x10`),
which reads no flag, xmm register or stack slot. No branch lands inside `0x94435E..0x944366`.

**Built** (`native/atlas/multiwindow.cpp`): a seventh Isolate site, a 9-byte `jmp` to `MwAudioStub` in place of the two
`movaps` at `0x94435E`, where the position is still in `[esp+0x30]`. With the rectangle on, an emitter whose x or z
lies past one edge goes to EA's own `return 0` epilogue, as EA's 200 m drop does; inside, on an edge, a NaN coordinate
(EA's compare keeps those too) or the rectangle off run EA's two instructions and go on at `0x944367`. ecx is dead
there (clobbered by the call before it, next written after another call); eax is saved; xmm0 is loaded next by EA.

- Installed with the other six sites, all or none, under `[MultiWindow] Isolate=1` on Steam 1.67 after the
  self-check. Shapes: the position call, the resume instruction, the 200 m compare and the epilogue.
- `IsoCount(11)` counts the events dropped; the script's isolate lines add `soundsDropped=`.
- Left for later: the emitter position pass `0x9436A0` (emitters that started before the camera rectangle moved keep
  playing until they end).
- The household: sound only; no sim, lot or object state is written.
- ts3native: no table entry overlaps `0x94435E` (overlap.py, ts3native and Atlas sources).

**Checks.** The isolate self-check (now 30): the stub body on nine positions (inside, both corners, past each edge,
NaN in x and in z) and with the rectangle off. A mutant without the high z edge fails it. The rebase self-check 1173,
icall-guard, swap-target-check and selfcheck-standdown-check PASS; the package builds. Not run in a game.

## 56. The first game run of MW-6: a test entry for the camera clamp (2026-12-05)

MW-6 (seven Isolate sites and the four camera clamp hooks) has never run in a game. `Atlas.MultiWindowTask.IsoProbe`
(TEST ONLY, harness `reflect_call`): `state` returns the switches, the camera location's rectangle, the target, the
cut count and `IsoCount(0..11)`; `camera out` moves the camera (target and eye together, EA's setter) 300 m past one
edge of the rectangle inside the world, or answers `no room`; `camera check` says whether the target is back inside
the rectangle of the `camera out` step. No cut between the two (the same `cuts`) and inside = EA's clamp held the
target on our edge; one more cut = the 2 s cut moved it to the selected Sim. Changes the camera only. The isolate quit
line now also has `soundsDropped=` and `cameraCuts=`.

## 57. MW-10: an interaction step's drawn targets keep to the actor's home slot (2026-12-05)

[verified, decompiled] `OpportunityManager.FindValidTargets` (private static, one caller in the step set-up for
`kInteractionSuccess`) fills a step's targets: "repair N objects", the Investigator's snoop and others. Without
`mAnyTargetValid` it searches in this order:

1. The opportunity's own target.
2. The objects on its lot, when the target is a lot.
3. The target Sim's household home and `LotHome`.
4. A rabbit hole's lot.
5. While still short, lots drawn uniformly over `LotManager.AllLots`, or objects on them. The draw skips tutorial lots,
   both homes, and residential lots for the snoop.

In the same call EA adds a map tag for each lot and an effect for each object. A filter after the call comes too late.

**Built** (`MwOppTargetsHook`, `[MultiWindow] SameSlot=1`). Only inside that call,
`InteractionCompleteEventInfo.IsObjectOfTypeForInteraction(Type, GameObject)` answers false for:
- a lot whose centre is outside the actor's home slot;
- an object whose position is outside that slot.

The actor's position stands in for the home when the actor is homeless. Exempt: the target itself, and anything on the
target's lots of steps 1-4, except the world lot. An out-of-slot lot is drawn, yields nothing and leaves EA's list. So
each lot of the slot keeps EA's chance, and every EA filter runs unchanged.

Rejected seam: swapping `get_AllLots` during the call is shorter, but it is on ts3fixes' AutShadow allow-list (§51).
It would turn the worker off for every load with SameSlot on.

Neither swapped method is on that list. ts3fixes `comboopp` swaps `FindValidTargets` too (`ComboOppHook`, from its
Instantiator). Atlas swaps at startup, after it, so Atlas is the outer body and runs ts3fixes' hook inside the flag.
That hook tests only the target's building and its pieces, which stand on the target's lot (exempt).

`lotPicks` counts each call with a live table. `lotPicksNone` counts a call where the filter refused one or more
targets and the step stayed short (a slot with too few targets; EA would fill it from another slot). The boot line
adds `opportunity targets in`.

- shortcut: a short step is left short. If a run shows `lotPicksNone`, fall back to EA's draw.
- The household: an active Sim's opportunity is the point of the change. The step's targets move into the Sim's town;
  nothing else of the opportunity changes. With one window the table is not live, and EA runs as before.

**Checks.** The package builds (pkg `bac1abea`). Not run in a game; no test entry yet.

## 58. A test entry for the picks hooks: `MwLotPicks.PickProbe` (2026-12-05)

The slot table goes live only once a masked slide has moved content (`Mask(-3) == 1`). No game run has done that yet,
so none of the `MwLotPicks` hooks has picked under a live table in a game. Their boot line only says the swaps went in.

`Atlas.MwLotPicks.PickProbe()` is TEST ONLY (harness `reflect_call`). For the length of the call it puts in a stand-in
table, then puts the real one back before it returns:
- two slots, split at the median lot centre (x);
- `Moved` set, as after a masked slide.

It takes up to 16 lots, each with another lot in its half, and asks through EA's own entry points:
- `LotManager.GetFarthestLot(lot)`: must be a lot of the same half, and the half's farthest (`farthestBest`).
- `LotManager.GetNearestLot(centre)`: must be a lot of the same half.
- `Service.FindLotForServiceNPCToDisappearInto(lot)`: a lot of the same half. It may fall back to EA's draw when the
  half has no eligible residential lot; those count in `none`.

EA's own bodies (the Orig stubs) answer the same questions, to show the leak the hooks close. The line
`atlas:mw pickprobe split x=.., lots N, asked A: farthest ../A in the half, .. the half's farthest (EA's body ..), ..; ok
True|False` and the returned fields give the counts. No game state changes: the three picks only read.

Not covered: the other picks (they need a Sim, an opportunity or an alarm to call them), and the native Isolate sites
(they use their own rectangle).

**Checks.** The package builds (pkg `0a8b4bfa`). Not run in a game.

## 59. MW-11 first piece: the pager plans the sim-only reach for locations without the selected Sim (2026-12-05)

docs/049 §2.5: only the camera window gets full detail. Every other household location keeps what the simulation reads:
- the lots its Sims are on and EA's local autonomy reach;
- the 128 m corridor of a planned trip;
- one 64 m square of hysteresis.

The pager (MW-4, logging only) planned every location at its tier radius (256-1024 m).

**Built** (`[MultiWindow] SimOnly=1`, default 0, needs `Pager=1`; native switch name `SimOnly`):
- A location whose `Camera` flag is false (the tracker sets it on the location of the selected Sim) plans
  `R = kNearM` (128 m: 20 m reach + lot and square half-diagonals) around its household Sims. Its rectangle stays
  the tier's.
- `MwPageCore.Want.SimOnly`: a planned route's corridor (64 m each side, clipped to the live rectangle) now adds its
  squares (class 1, in route order) instead of only reordering squares already wanted. They stay kept while the
  route lasts. A full-tier want is unchanged: its corridor only reorders its discs.
- The pager's quit line adds `simOnlyPlans=` when the switch is on. The native boot adds `atlas:mw sim-only on (..)`
  only when it is on, so the existing switches line keeps its format.
- shortcut: no upgrade ahead of the camera (the controller's queue, docs/050). A location takes its full tier on
  the first plan after the selected Sim is in it.

Not built (MW-11 proper, native): the scene setup skip and replay (`0x949EA0`), terrain mesh drop, the effect keep
rule, `R_live` per slot for far machines. G-581 (memory a dropped scene model frees) and G-582 are open.

The household: logging only. The pager pages nothing; the plan around household Sims keeps every square the
simulation reads by §2.5's kept list (their lots and reach).

**Checks.** The multiwindow selftest (187 checks, 3 new): the sim-only corridor past R in route order, kept while
the route lasts, dropped to R + 64 m after, clipped to the rectangle; a full tier's corridor adds nothing. Mutations:
94/94 caught (3 new). Native multiwindow self-check PASS (23, one new: the switch name). icall-guard,
swap-target-check, selfcheck-standdown-check PASS. The package and asi build. Not run in a game.

## 60. A two-cell slot triggers the slide driver at a quarter cell (2026-12-05)

§17.5 item 7. `SlideDriveCore.EdgeOf` caps the trigger at half the window less one cell, so a window never slides
back after a step. For a 512 m slot (two cells) that cap is 0: the driver never slid it. The exact bound for no
step back is `e < (W - cell) / 2`, 128 m here, which would leave 2 m of margin; a viewer moving a few metres would
flip the window each time, one strip build per flip.

**Built:** a window of exactly two cells gets `e = cell / 4` (64 m), or the asked edge when smaller. A step at the
trigger puts the viewer 192 m from the far edge, 128 m past the trigger there. Windows of three cells or more keep
the old cap; one cell still never slides.

The household: the driver's household rules are unchanged (a household Sim in the dropped column holds the
window). This only lets a 512 m slot be driven at all.

**Checks.** slidedrive self-check PASS (61): the two-cell edge, a boundary check (step at 64 m, none at 65 m, none
back from 320 m), and the sweep over 512 m and 768 m windows too (cells, inside, toward the centre, no step back).
Mutants run by hand: without the case, and with a half-cell trigger, both fail. Package builds. Not run in a game.

## 61. The background strip under a slot's mask: read (2026-12-05)

§17.5 item 8. `rebase-strip-bg.inl` read against the mask [verified, read]:

- **Same code as the gate.** The background slices run `R9BuildSome` over `g_r9`, then `R9Finish`, the function the
  gate's own strip step (`R9Step`) calls. `g_r9` comes from `R9Plan`, which takes the armed rectangle's strip
  (`MkTab`, `mwm::StripPlan`). `R9Check` (`InLeaving`) and `SeaStep` read the mask when they run, not at the commit.
- **So the mask must not change while the strip pends.** Native `AtlasRebaseMask` has no guard of its own: slot 0
  or another slot would be taken at once, and the later slices would check and rebuild the sea for the wrong rectangle.
- **The script half holds it.** Every mask change goes through `Rebase.ArmSlot` (`MwArmCore.Refusal` with `StripSlot`)
  or `rebase mask off`; both refuse while `StripSlot` is not 0. `StripSlot` is `sStripSlot` (set right after a slot's
  native PASS) while `RebaseNative.Window(17)` = `g_sbTileN` (cells not terrain-ready) is above 0. A failed strip leaves
  its tiles pending, so the mask stays armed in a damaged session (saves are blocked there anyway). World quit clears
  both sides (`StripBgQuit` sets `g_sbTileN` 0, `ForgetTypes` sets `sStripSlot` 0).
- **The scratch height records** cover the TD slots of `g_r9`'s cells, so only the slot's own entered cells.
- **Costs, not errors.** `AtlasRebaseStripWait` holds every P1 page-in, the next slide, the window save and
  striphash until the strip is built, whichever slot asks. A slot's 2048 m fog tile (`StripFogMark`) can cover other
  slots' cells, so the crossing gate there waits for the strip too.
- **Shortcut kept.** No native guard was added. MW-7's cut, the one new caller planned, arms through `ArmSlot`. A
  caller that bypasses it would need a native refusal that keeps the armed mask, not the usual "refusal leaves
  nothing armed".

Docs only. Not run in a game: the arm gate still keeps `-95`.

## 62. IsoProbe shrink: the camera probes get room on Sunset Valley (2026-12-05)

`atlas-mw2-1205p` (7faca4c) FAILED at the IsoProbe camera check [verified, its logs]. The camera-out step answered
`no room: the rectangle covers the world`: on SV the camera location is tier 2048, and its live rectangle
(-57, -304)-(1994, 1751) leaves under 300 m to every world edge. The step returned before it stored its rectangle, so
every camera check compared the target with (0, 0)-(0, 0) and logged OUTSIDE. A test design bug, not a clamp bug: the
clamp had nothing to do while the rectangle was the world. `TestTier` cannot help, since it is honoured only on
`Atlas...` worlds and none is installed here.

**Built (TEST ONLY):** `IsoProbe("shrink:<m>")` bounds the camera rectangle to a square of half-side m round the
selected Sim (its rabbit hole when it is in one). `IsolateSet` (the native rectangle, the camera cut) and the probe's own
rectangle both go through `TestShrink`, so they agree. Accepted values: 0 (off) or 64 to 4096 m. World quit clears it.
Nothing else reads it; the pager and the slot table keep the tier's rectangle.

build pkg=b9e055cb; icall-guard PASS. Not run in a game: the rerun is queued (1205s).

## 63. PickProbe in the game: the picks hooks keep to the half (2026-12-05)

`atlas-mw2-1205q` PASS, 8.9 min (Atlas 2bdd8bb, pkg 0a8b4bfa; Sunset Valley, a new game; Track=1 SameSlot=1 RayClip=1,
Isolate and CameraClamp off) [verified, its atlas.log]. The first game run in which the MW-10 picks hooks picked.

| Probe (twice: after load, after a minute of play) | Hooked pick in the half | EA's body in the half |
|---|---|---|
| `GetFarthestLot`: in the half, and the half's farthest | 16 / 16, 16 / 16 | 6 / 16 |
| `GetNearestLot` | 16 / 16 | 16 / 16 |
| `FindLotForServiceNPCToDisappearInto` | 16 / 16 | 7 / 16, then 8 / 16 |

Split at x = 1048 over the 92 lots, 16 lots asked per probe; picks +48 and none +0 each time. The boot line lists
`opportunity targets in` (§57). With the real table (one slot, nothing moved) no hook picked outside the probes:
the sameslot quit line says `lotPicks=96 lotPicksNone=0` = two probes of 48. The identity rebase after them passed
with every hook in: `RESULT PASS identity step (0, 0) slots 147884`, verify mismatches 0, physics drops 0. Tracker
quit: updates 65, faults 0.

Not shown: a pick under a live table (a masked slide that moved content, the arm gate's `-95`), the opportunity
targets hook (no opportunity step ran), and the nearest pick differing from EA's (the nearest lot is in the half
anyway).

## 64. The pager's first game run (1205r); sim-only follows the camera, not only the selected Sim (2026-12-06)

`atlas-mw2-1205r` PASS, 27.9 min (Atlas 0cd356e, pkg a05e91a9; Sunset Valley, a new game, 20 min at fast speed;
Track=1 Pager=1 SimOnly=1 Budget=1 SameSlot=1 RayClip=1) [verified, its atlas.log]. The first game run of the
MW-4 pager, the MW-5 budget controller and the MW-11 sim-only reach, all logging only:

- Pager map: 92 lots and 7 world-lot objects in 70 squares (15 ms). 82 plan lines; quit `loads=1947 drops=1910
  lots=188 lotsDropped=166 worldObjs=3 loaded=37 queue=0 simOnlyPlans=119`. First plan: 810 squares wanted (the
  1024 m disc), 7 loaded per step.
- Budget: grows 0, shrinks 0, limited 0, high water 154 MB; the last plan line says PRESSURE with headroom 60 MB.
- Tracker: updates 635, faults 0, tier steps 3, world-switch plans 6. Identity rebase PASS (149810 slots).

**Found: sim-only keyed on the selected Sim, not on the camera.** Late in the run the selected Sim went into a rabbit
hole (a pocket): no location held it, so L1 (the other two household Sims) went sim-only and its plan fell from 810
squares to 15, while the camera stayed home [inferred: the pager lines do not log the camera target; the identity
rebase at the end shifted `Camera.mPreviousTarget` from (930.5, 707.5), inside L1, and the harness does not move the
camera]. docs/049 §2.5 says the full tier is for "the window the camera is on".
Once the pager acts, that would page out the area the player is looking at whenever the selected Sim is in a rabbit
hole. The plan lines show two such flips (840 -> 26 and 882 -> 37 loaded squares): about 1660 of the 1910 drops, and
about 860 of the 1947 loads (re-loading what the first flip dropped; the first fill is another 840).

**Fixed:** `MwPageCore.CameraOn(selectedHere, live, camX, camZ)`: a location keeps its tier when it holds the
selected Sim or its live rectangle holds the camera target, and then also gets the camera disc. multiwindow
self-check PASS 188, mutants 96 / 96 (two new: the target ignored, the selected Sim's location going sim-only).

**The same assumption elsewhere** [verified, read]: the tracker's `Location.Camera` (MwTrackCore:121) is "holds
the selected Sim". Its tier rule (line 123) steps a location down to the secondary tier (1024) when the selected Sim
leaves it, so L1 went 2048 -> 1024 here too (`tierSteps=3`); logging only, MW-3's call, left as it is. `IsolateSet`
turns isolation off when no location holds the selected Sim (everything drawn: safe). Still open: a camera target
in no location at all (looking at the rabbit hole far from home) gets no disc; nothing in §4.4 covers it.

## 65. The tracker's camera location follows the camera target while the selected Sim is in a pocket (2026-12-06)

§64's sibling, fixed at the root. `MwTrackCore.Location.Camera` was "holds the selected Sim"; with the selected Sim
in a rabbit hole (a pocket, no location) no location was the camera's. Four readers took that as "the player looks
nowhere": the tier rule (the home location stepped 2048 -> 1024 after the dwell, 1205r `tierSteps=3`, which halves
the pager's radius even with §64's fix), the budget's camera window (`kCameraTier` normal tier), the sidecar's `cam`
flag, and the log's `*`.

**Fix:** `Tracker.Update(..., camX, camZ)` (the old signature passes NaN = unknown, as before). The camera location
is the selected Sim's; when the selected Sim is in no location, it is the location whose Sims' extent, grown by
1024 m (half the camera tier), holds the camera target, the nearest if several (square distance). A target farther
from every location, or unknown, gives none, as before. The selected Sim in a location always wins, wherever the
target is, so the camera clamp (MW-6) keeps its anchor. `MultiWindow` passes `CameraController.GetTarget()`.

Checks: multiwindow self-check PASS 193 (five new: target's location keeps 2048 while the other is 1024; the target
moves and the camera moves with it; target beyond 1024 m: none; unknown: none; the selected Sim back in a location
wins), mutants 99 / 99 (three new). Not changed: `IsolateSet` and `IsoProbe` still look for the selected Sim's
location and turn isolation off without one (everything drawn: safe).

## 66. 1205s passed hollow: the camera never moved; IsoProbe now frees the camera and checks the move (2026-12-06)

`atlas-mw2-1205s` PASS, 10 min (Atlas 9fbc3e6; isolate, CameraClamp=1, IsoProbe shrink:512) [verified, its
atlas.log]. Isolation ran (114 sets; quadtree 364688, camera-visible 80840 and on-screen 1202 answers skipped, 88170
lots kept far; identity rebase PASS, 147858 slots). But the camera part proved nothing: `camera out` set the target
from (931, 708) to (1780, 708), 300 m past the shrunk rectangle (456, 213)-(1480, 1237), and both checks read the
target back at exactly (931, 708). EA's clamp (docs/021 §8) moves a target onto the bound less the 50 m inset, so a
clamped target would sit near x = 1430; (931, 708) is where it started. Every check of 1205p (no `camera out` there)
read (931, 708) too. The set did not hold.

**Likely cause** [inferred]: the camera was following or tethered. The agent's working camera moves (`camera_line`,
`camera_sweep`) call `CameraController.DisableObjectFollow()` and `Untether()` before `SetPositionAndTarget`;
IsoProbe did not.

**Changed (test only):** `camera out` logs the follow id, frees the camera as the agent does, and logs the target
right after the set. `camera check` adds `moved True/False` (target more than 1 m from where `camera out` found it);
queues require `moved True`, so a camera that never moved is a failure, not a pass. `CameraCut` (G-571) uses the
same setter without freeing the camera; it runs after the player selected a Sim elsewhere, when EA's own focus
moves the camera to that Sim anyway. Not tested in a game.

## 67. 1205t: the pager keeps the home location while a Sim is in the rabbit hole (2026-12-06)

`atlas-mw2-1205t` PASS, 27.8 min (Atlas bdf14f6, pkg e719895c; the 1205r repro and rules) [verified, its atlas.log].
The household sent a Sim into the same rabbit-hole lot as in 1205r (pocket `6C11001DA75281F0`, 4 locations lines with
a pocket). This time L1 stayed the camera location (`L1*`, tier 2048) throughout:

| | 1205r (0cd356e) | 1205t (bdf14f6) |
|---|---|---|
| lowest `pager wanted` | 15 squares | 811 squares |
| pager loads / drops | 1947 / 1910 | 1553 / 685 |
| `simOnlyPlans` | 119 | 0 |
| tracker `tierSteps` | 3 | 0 |

Identity rebase PASS (149930 slots), tracker faults 0, budget grows / shrinks 0. [inferred] that the pocketed Sim was
the selected one, as in 1205r: same household, same lot, same composition (2 in L1, 1 in the pocket); the log does
not name the selected Sim. The few plans above 900 squares are the camera disc plus Sims spread out (span 334 m).
