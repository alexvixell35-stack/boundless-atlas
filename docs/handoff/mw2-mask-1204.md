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
| 2 | a rectangle on every slide pass | **settled and gated**: one armed mask that the passes read. The item passes need no change; the table passes do not read it yet, so only the whole grid can be armed | `mwmaskcore.h` `ArmVerdict`, `rebase-mask.inl`, `[MultiWindow] Mask` |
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

No other key. `atlas:mw native` is 7 (was 6), 10 internal calls (was 9). The start line is unchanged (`rebase=30`).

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
| total | 44 gates, 0 failed |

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

In order; each step can ship behind `Mask` and lifts `-95` only when all are in.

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
