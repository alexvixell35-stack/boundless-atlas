# Handoff: multi-window MW-4, MW-5, MW-8, MW-6, MW-10 (2026-12-04)

Branch `feature/mw-next-1204` from main `c282d1a`. Design: docs/049 (§11 package table); MW-1 and MW-3: docs/069.
**Offline only: no game run, no CAW run.** Every switch is default off and needs `[MultiWindow] Track=1`; with the
switches off the single window is unchanged. One commit per package.

Tags: **[verified]** = read in code, in the Steam 1.67 image or counted by a self-test; **[inferred]** = reasoned, with
the check that settles it.

## 1. Status per package

| Package | Status | Files | Switch | Offline checks |
|---|---|---|---|---|
| MW-4 content pager per 64 m square | built, logging only | `mods/atlas/src/MwPageCore.cs` (pure), `MultiWindow.cs` (`Page`, `BuildMap`, `AddRoute`), `multiwindow.cpp` | `[MultiWindow] Pager=0` | `tools/selftest/multiwindow` (`MwPageTest.cs`), 10 mutants |
| MW-5 budget controller | built, logging only | `mods/atlas/src/MwBudgetCore.cs` (pure), `MultiWindow.cs` (`Budget`), `multiwindow.cpp` (icall `CommitMB`) | `[MultiWindow] Budget=0` | `MwBudgetTest.cs` (28 checks), 15 mutants; native self-check 9 checks |
| MW-8 sidecar `slots` | built: write after a save, read and verdict at load, logged only | `mods/atlas/src/MwSidecarCore.cs` (pure), `MultiWindow.cs` (`SidecarLoad`, `SidecarRebuild`, `SavePost`), `multiwindow.cpp` (icalls `SlotsLen` / `SlotsChar` / `SlotsWrite`), `SaveBracket.cs` (order note) | `[MultiWindow] Sidecar=0` | `MwSidecarTest.cs` (18 checks), 14 mutants; native self-check 14 checks |
| MW-6 render isolation | built in part, default off, **never run in the game**: the five cull and on-screen hooks. Not built: audio drop, ray clip, lot scoring, camera clamp and cut, node reject | `native/atlas/multiwindow.cpp` (stubs, shapes, install through the patch registry), `MultiWindow.cs` (`IsolateSet`, `IsolateOff`), `sites-ea169.json` / `.h` (9 rows), `tools/selfcheck-standdown-check.ts` | `[MultiWindow] Isolate=0` | native `MwIsoSelfCheck` 24 checks (stub test against the C rule on 20000 spheres, edge cases, hook bytes and roll-back); it also runs at install and stands the hooks down on a fail |
| MW-10 leakage fixes | first piece only: the `InSameSlot` predicate and the slot table. No hook (H1-H6), no quota work | `mods/atlas/src/MwSameSlotCore.cs` (pure), `MultiWindow.cs` (`MultiWindowSlots.InSameSlot`, `Table`) | `[MultiWindow] SameSlot=0` | `MwSameSlotTest.cs` (8 checks), 7 mutants |

## 2. MW-4: content pager per 64 m square (G-569 narrowed)

- **Square map** [verified, self-test]: a lot belongs to the square of its centre (docs/049 §4.3); a world-lot object
  to the square of its position. Sparse map keyed by signed square index, so no world size appears. The live half
  scans once at start: `LotManager.AllLots` (world lot skipped) and the world lot's `GameObject`s (Sims left out: the
  tracker owns them). This is the G-569 list: which objects page with a square although no lot page holds them.
- **Wanted set** [verified, self-test]: union over locations of the discs of radius R (tier / 2) around every
  household-scope Sim and, in the camera location, the camera target; clipped to the location's live rectangle (today
  its members' extent grown by R; the slot once MW-2 moves content). The circle counts equal docs/049 §4.1: 52 / 208
  / 448 / 812 / 3228 squares for 512 / 1024 / 1536 / 2048 / 4096 m. A pocket (R = 0) wants the one square of its lot.
- **Hysteresis**: load within R, drop past R + 64 m. A Sim pacing 40 m loads nothing and drops nothing.
- **Order**: class 0 the squares within 128 m of a household Sim (20 m local autonomy reach + 45 m lot half-diagonal +
  45 m square half-diagonal = 110 m); class 1 the squares within 64 m of a planned route (the 128 m corridor of §2.5),
  in route order; class 2 the rest, nearest first. Drops go farthest first, so no inner square is dropped while an
  outer one stays (§4.2).
- **Budget**: per step at most N lots in and N lots out, N = 1.3 lots/s x budget / 2 ms x step (docs/049 fact 19, low
  end; 3 lots per 2 s sample at the 3 ms sim budget of docs/050 §1.4). A square is whole, so the first one always goes.
- **Not built**: the pager pages nothing. `Loaded` is its own book. Acting on it needs (a) the P1 page-in / page-out
  entry per lot list (docs/020, re-cloud on demand of docs/071), (b) the street cloud for world-lot objects (docs/071
  layer 3; the map gives it the id list per square), (c) a cost for world-lot objects (they are counted, not costed),
  (d) a refresh of the map when objects are made or moved on the world lot (one scan at start today).
- **Owner question**: the class 0 radius (128 m) and the corridor half width (64 m) are derived, not measured.

## 3. MW-5: budget controller (G-572 modelled)

- **B** [verified, self-test]: min(largest free block - 800, 700 - commit growth since the first sample) - 100 MB,
  minus the content still queued for page-in (3.03 MB per queued lot at the high rate: D3 rate over lot density). An
  unknown input drops its term; all unknown = unknown B: normal tiers, no optional step.
- **Cost model**: content rate x area per window with the docs/049 fact 20 rates. `CostMB` reproduces every row of
  the §9 table within 1.5 MB (camera 2048 = 172-440, camera 4096 = 230-480, secondary 2048 / 1024 / 512 = 132-332 /
  36-89 / 12-29, pocket 1-5) [verified, self-test]. The rates themselves stay inferred (G-560, G-572).
- **High-water model (G-572)**: `HighWaterMB` only rises. A grow is charged against B only for its part above the
  mark. A shrink changes neither B nor the mark; it adds headroom (mark - live) that later growth reuses for free,
  and it stops once B + headroom >= 0. So the controller never expects a shrink to raise the largest free block.
- **Order**: required tiers always (the tier the members' extent needs, at once, whatever B; `Pressure` tells the
  caller to ask the §6.5 policy: the required tiers do not fit Q, B does not cover their growth, or B stays short
  with nothing optional left to shrink); a new window starts at its normal tier (camera 2048, others 1024) when that fits;
  then per update the render radius back, the camera window (up to the whole Q when alone), the secondaries smallest
  first, one step each on the ladder 512 / 1024 / 1536 / 2048. Shrink in reverse: the largest optional secondary tier,
  the camera window down to 2048, then the render radius in 256 m steps down to 768 m.
- **Limits**: a grow must leave B above +100 MB; a shrink waits for 10 s below zero; one tier step per window per
  20 s; `TryCut` allows one strip or tile cut per slot per 5 s; nothing optional while `Busy`. The packer has a veto
  (`Fits`: the tiers must fit Q without a merge), so 2048 + 2048 is never picked (V-069-1).
- **Fog and ring follow**: fog start R - 128 m, end R + 256 m, stand-in ring at R, R the camera window's render
  radius; `D1` only for a camera window above 2048 m.
- **Not built**: nothing is resized. The picked tiers are not fed back into the tracker, the fog distances are not
  sent to rings. Inputs not wired: Boehm heap size and free share, EA main-heap high-water, lot pool use (s3
  counters: no Atlas reader yet), Apex bridge memory (G-567, Apex owns it). `Busy` is always false in the live half
  because the sampler already skips CAS, build mode, pause and a running slide.
- **Owner questions**: (1) default content rate: the controller uses the high end (`Rate` = 1) until the G-572 job
  measures; at the high end a 2048 camera window leaves no room for a 1024 secondary (B is at most 600 MB), as §9
  says. Middle instead? (2) the render floor of 768 m (the 1536 m camera window of §9) is a choice.

## 4. MW-8: sidecar `slots`, load rebuild, damaged-session rule (G-574 built offline)

- **File** [verified, self-test]: `<Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<key>.slots.jsonl`, key =
  `ParkCore.PlaceKey` (game guid + hash of the save id), written through a temp file and a rename by the SaveBracket
  Post handler `multiwindow` (order 32) only when EA's save result is 0. Never in the `.sims3`. One line:
  `{"v":1,"key":"..","ticks":N,"moved":0,"slots":[{"id":1,"cam":1,"pocket":0,"tier":2048,"rect":[x0,z0,x1,z1],"off":[ax,az],"sims":["<16 hex>",..]}]}`.
  `rect` is the slot's live rectangle in EA metres (floats written round-trip exact), `off` the EA -> Atlas offset in
  whole 256 m cells, `sims` the SimDescription ids of the household-scope Sims in it.
- **Why its own file, not the `slots` array of `<key>.rebase.jsonl` (docs/049 §7)**: the R-1 line is written by
  `rebase-p3.inl`, which `feature/slide-next-1204` is changing. Same folder, same key, same clock rule, so folding
  the array into the R-1 line later is a move of one string. **Owner question.**
- **Geometry check**: not moved (today, `moved` 0): every offset must be 0, rectangles may overlap (one real world).
  Moved (MW-2): every rectangle on the cell grid inside Q of the loaded world (read from the extents), any two a
  256 m guard apart, at most 8 locations.
- **Load rule (docs/049 §7)**: the line is read at the load step with the save's clock; the verdict is made at the
  first sample on the loaded positions.
  - *missing*: no file, a cut or foreign line, another save's key, another clock (a later save without the mod),
    bad geometry. The tracker clusters the household Sims in EA coordinates as without a sidecar; the line says
    `mwSidecarMissing=1`.
  - *DAMAGED*: a line of this very save lists a Sim that now stands outside its slot's rectangle. Only a listed Sim
    can prove damage: a listed Sim that is gone or has no position proves nothing; an unlisted household-scope Sim
    joins the slot it stands in (a location before a pocket) or is a stray with its own EA-coordinate location.
  - *ok*: each slot's members are known.
- **Not built**: nothing acts on the verdict. A DAMAGED session does not refuse saves yet (the R-1 `WindowCheck` rule):
  with `moved` always 0 a false verdict would cost the player a save for nothing, so the gate comes with MW-2. On *ok*
  the tracker is not seeded with the saved ids and slots (it re-clusters; with offsets 0 the result is the same). The
  no-sidecar collapse mode for block worlds (§7) is not built.
- **Known limit** [inferred]: the clock is read when `MultiWindowTask.Start` runs. On the fallback start
  (`ReadyCore.kFallback`) that can be later than the load step, and the line is then *missing (stale)*. Check: the
  job below on a normal load, plus one forced-fallback load.

## 5. MW-6: render isolation (G-561 / G-575 / G-577 built as hooks, not run)

One rectangle, the camera location's live rectangle in EA metres, set by the script half at every sample
(`MultiWindowNative.Isolate`). Five hooks take EA's own "not this one" path for whatever lies wholly outside it.
Sites re-read today in the Steam 1.67 image (link stamp `0x52DEC247`, size `0xE5A000`) with capstone [verified]:

| # | Site | EA code there | Tested | Outside -> |
|---|---|---|---|---|
| 0 | quadtree cull loop `0x6E4F90`, object fetch `0x6E513D` (10 bytes: load the model, load edx) | loop head `0x6E5130`; the frustum box reject jumps to `0x6E582C` | bound sphere `model+0x70` = (x, y, z, r); the layout is the argument of the plane test `0x68D130` (x, y, z times the plane lanes, plus w) | `0x6E582C`, next object (reloads all it needs from the stack) |
| 1 | linear cull loop `0x6E5880`, its layer-mask reject `jne 0x6E6295` at `0x6E5A07` (6 bytes) | the model is in ecx and stored at `[esp+0x98]` just before | the same sphere | `0x6E6295`: the very jump EA's own reject takes, from the same state |
| 2 | camera visibility helper `0x980D50` entry (6 bytes), cdecl (camera, sphere*) -> al | feeds the agent on-screen byte (s3 docs/143) | its sphere argument | `al = 0`, EA's "not visible" return (`0x980D8C`) |
| 3 | `IC_World_IsObjectOnScreenImpl` `0x78AAB0`, the call of `0x68D130` at `0x78ABD3` | thiscall (frustum, sphere*), `ret 4` | its sphere argument | 0 = off screen |
| 4 | fog compute `0x6FE890`, marker loop, radius read at `0x6FE978` (5 bytes) | marker position at `+0x10`, radius at `+0x38`, next marker `0x6FEB74` | the marker's point | `0x6FEB74`, next marker |

- **Rule** [verified, self-check]: skipped only when the sphere lies wholly outside (touching stays). A radius <= 0 or
  any NaN keeps EA's path: an unset bound is never culled (sky, ocean and owner-less effects must stay, docs/049
  §3.4). Every reject test is an "a > b" compare, false on NaN. The two loop stubs save and restore xmm0 / xmm1; the
  flags are dead at each site (the next flag user is a `call`, a `test` or an `add`). No jump in the image targets
  the inside of a hooked byte range (whole-image scan of rel8 / rel32 branches).
- **Install**: `AtlasPatchRegister("multiwindow-isolate")`, the 15th of 16 registry slots. Steam 1.67 only. In order:
  switch, link stamp, `MwIsoSelfCheck` (FAIL = `atlas:mw isolate SKIP self-check failed (first: ...)`, nothing
  written), byte check of the 5 hook sites and 11 read-only shapes (any mismatch = SKIP, e.g. another module's patch
  on a site), then all five writes with a roll-back if one fails. With the rectangle off (the start state, CAS,
  outside live play, no camera location, world quit) each stub costs one load and one compare.
- **Household rule**: render and on-screen answers only; no sim state is written. A household Sim outside the camera
  rectangle is off screen, a vanilla state that depends only on the camera (docs/049 §3.4).
- **EA 1.69** [docs/034 method, s3 pair table]: `0x68D130` -> `0x68E720` (pair row), `0x78ABD3` -> `0x78BD53`
  (neighbours agree, +0x1180); the cull, camera-visibility and fog sites are **not found** (neighbour deltas differ).
  The hooks stand down on any other build, as every Atlas feature does today.
- **Open, before the first game run** [inferred, each needs a read or the T-MW3 job]:
  1. **Other scenes.** Both loops run with `this` = the Scene (its object vector at `+4` / `+8`). docs/049 §3.4 lists
     thumbnails among their callers. A thumbnail or CAS scene whose objects sit outside the rectangle would lose them
     (blank portraits). The script half turns the rectangle off in CAS; thumbnails are untested. Fix if seen: compare
     the loop's Scene pointer (quadtree: `[esp+0x9C]` at the hook, from the store at `0x6E4FC3`; linear: `[esp+0x94]`, from `0x6E58A9`; both offsets to be confirmed) with the world scene.
  2. **CAS while the simulator is held.** The off-switch runs in the tracker task; if the task does not tick on the
     way into CAS, the rectangle stays on for that time.
  3. **Install time.** With `[PagedLots] Oop=1` the registry releases on the sim thread while the main thread may be
     drawing; the five writes are not atomic. Same exposure as the other registry hooks; no frame runs these loops
     under a loading screen [inferred].
  4. **s3's unseen test.** ts3native's `unseen.cpp` calls EA's plane test `0x68D130` directly (its pair table has the
     row), so its far-Sim "seen" answer for a Sim of another slot stays frustum-only until s3 asks the rectangle too
     (docs/049 §3.4: both must call the slot-aware test). Apex owns the renderer: if it patches a hooked site, the
     byte check stands MW-6 down with a `shape-mismatch` line.
  5. **Pause and build mode.** No sample runs there; the tracker task then only re-points the rectangle at the
     selected Sim's location every 2 s (if the task ticks while paused: unchecked).
  6. **Before MW-2** nothing is moved into slots, so the rectangle sits at the location's real place: with one
     location and `TestTier=512` everything beyond 256 m of the household's extent is not drawn. That is the test,
     not a play mode.
- **Not built (docs/049 §11 MW-6 remainder)**: audio drop at `0x9442D0` / `0x9436A0` (G-564), the ray clip wrapper at
  `0x686FD0` (G-565), the lot scoring I-patch `0xC62D80` (G-570), the camera clamp per slot `0x978CA7` and the camera
  cut (G-571), the optional quadtree node reject at `0x705FA4`, the imposter veto per slot. None was re-read today.

## 6. MW-10: the `InSameSlot` predicate and the slot table (first piece)

- **Table**: one immutable snapshot per sample of the live rectangles of every location and pocket (EA metres), so a
  hook on any thread (s3's autonomy shadow worker, docs/049 H4) reads it without a lock.
- **`MultiWindowSlots.InSameSlot(Vector3 a, Vector3 b)`** [verified, self-test]: true (do not filter) with no table,
  with fewer than two slots (a single window is the vanilla town), for a position that is not a number, when one slot
  holds both points, and when neither point is in any slot. False when one point is in a slot and the other is not in
  that slot. No household exemption, as docs/049 §3.5 decides.
- **Nothing calls it.** H1-H6 are swaps of EA methods (`FreezeSwap.Patch` is the mechanism in this repo); each needs
  the EA method read first and, for picks that return one result (`GetFarthestLot`, `GetNearestLot`), a filtered
  re-run rather than a post-filter. Order left, as docs/049 §11: H1 LotManager (9 helper bodies), H2 + H3 (services,
  the `World.FindPlaceOnRoadOffScreen` wrapper: H3 must ship with the first multi-slot build, the footpath ring
  reaches 346 m), H4 meta autonomy (+ the s3 shadow worker), H5 + H6, the world-lot review, `CanSeeObject`, then the
  quota and existence work with the Atlas content index (G-578).
- **Owner question**: before MW-2 the rectangles sit in one real world and may overlap, and lots between two
  locations are in no slot. With `SameSlot=1` and two locations a hook would hide those lots from both. Is that the
  wanted test behaviour, or should the predicate answer true for everything until content is really moved?

## 7. What the packages not built still need

| Package | Needs | From whom |
|---|---|---|
| **MW-2 masked slide** | (1) R-9, the one-way strip builder, in its final shape: every resize, slide and cut depends on it (HS-MW-2). (2) A rectangle argument on every pass of the slide (objects and Sims, scene models, physics re-insert, routing chunk rotation inside the slot's chunk rectangle, portals, routes and steering paths, lot fields and EA's lot-moved call, roads, ponds, the managed typed walk, the task-stack veto limited to the slot's Sims): today each pass takes the whole world and one global shift. (3) Terrain tables rotated inside a cell sub-grid, and site H as a per-cell lookup instead of one global terrain shift. (4) The world-lot tree step at depth levels - 9 (docs/049 §6.1) with the `mwTreeHighEntries` count. (5) The slide's stable entry point and its `Busy` flag per slot, so MW-5 can hold resizes of one slot only. (6) The R-1 sidecar line's final format, to take the `slots` array. Ready on this side: slot plan (MW-1), live rectangles, `TryCut` rate limit, the `moved` flag and geometry check of the sidecar, the render rectangle. | the slide agent's `feature/slide-next-1204`; nothing of it was read or touched here |
| **MW-7 split cut and merge** | MW-2; the leg driver (docs/046 LR-3/6/7); the P3 seam-stash rule changed to "restore only to a tile live in the same slot"; the cut trigger (travellers at least 2 x guard from the stayers' content) replacing the tracker's R + 512 m link rule; the camera cut (G-571) | slide agent, long-route work |
| **MW-9 policy and counters** | the policy itself is in the packer (merge-else-world-switch, cap 8). Left: the world switch call for the selected Sim's group (docs/022 switch mode), the leg driver asking the policy before the first leg, and the counters `mwCutVetoed`, `mwGrowWaitMs`, `mw6thSwitch` (`mwSplits` / `mwMerges` exist as `splits` / `merges` in the tracker lines) | MW-7 |
| **MW-11 sim-only tier** | the pager acting (MW-4 with P1 page-out and the street cloud); a `CorridorWanted` flag in `MwPageCore.Want` (corridor squares wanted outside the discs, §2.5); scene setup skip and replay (`0x949EA0`), terrain mesh drop, `R_live` per slot in s3's far-Sim model; the static reads G-582 and G-583; the camera-jump stages on the docs/050 queue | s3 far-Sim work, this repo |
| **MW-6 remainder** | audio drop, ray clip, lot scoring, camera clamp and cut (see §5) | this repo |
| **MW-4 / MW-5 acting** | P1 page-in and page-out per lot list from a square, world-lot object paging (docs/071 street cloud), then the controller's tiers fed to the tracker and its fog distances to rings | this repo, after the 12-10 release |

## 8. Open owner questions

1. **G-573 / the 6th-split policy** is closed as merge-else-world-switch at the 9th location (cap 8, G-584). Still open
   inside it: the merge-fit rule uses the members' extent plus one lot disc each side (docs/069 §5); MW-9 may want the
   routing-tile rule of docs/049 §3.1. And who shows the loading screen: the switch mode of docs/022 is not wired.
2. MW-5: content rates at the high end by default (a 2048 camera then leaves no room for a 1024 secondary), or the
   middle? The 768 m render floor?
3. MW-8: `slots` in its own file `<key>.slots.jsonl` until the R-1 line settles, or wait and write it there only?
4. MW-10: the predicate before content is moved (see §6).
5. MW-6: is the T-MW3 job wanted before the scene-pointer test for thumbnails is built, or after?
6. MW-4: the class 0 radius (128 m) and corridor half width (64 m).
7. The patch registry holds 16 installs; `multiwindow-isolate` is the 15th. If the slide branch adds one too, the next
   one after that is dropped with a log line: raise the limit when both merge.

## 9. Game jobs (none run)

All on Apex + bridge (Bin state `apex`), s3 current builds, world `AtlasCawStitchedWN_4096.world`, the docs/069 §3
steps (two household Sims, `place_sim` b far away, then back), ini `[MultiWindow] Track=1 TestTier=512` plus the
package's switch.

| Package | Job | Expected lines | Pass |
|---|---|---|---|
| MW-4 | `Pager=1`, docs/069 steps A-D, then a walk of a across 3 squares | `atlas:mw pager on core 1: map of N lots and M world-lot objects in S squares of 64 m (T ms); logging only`; `atlas:mw pager wanted W squares, loaded L, queue Q, drop queue D \| step +a -b \| lots in X out Y, world-lot objects Z`; `atlas:mw pager quit ...` | N = the world's lot count (461 named lots, docs/063); W near 52 per 512 m location (52 on a grid corner, self-test; the camera target adds its clipped disc), about double at step B; queue reaches 0; at step D drops follow; T under one frame budget is not expected (one scan, report it); `scriptErrorsMax: 0`; no page-in or slide line caused by the pager |
| MW-5 | `Budget=1` (with `Pager=1` for the queue input), same steps; second arm on an EA world without TestTier (one location) for 20 min of play | `atlas:mw budget B <n> MB pending <n> live <n> high-water <n> headroom <n>; L1* <tier> (required <tier>); ...; fog a..b ring r d1 0 \| free F MB growth G MB queue Q lots; logged, not applied`; `atlas:mw budget quit ...` | growth G rises with play and never below 0; B = min(F - 800, 700 - G) - 100 - pending by hand from the line; no tier below its required tier; with TestTier every tier = 512; the G-572 stress job proper (grow / shrink cycles against the free block) needs the pager to act, so it waits for MW-2 |
| MW-8 (T-MW5 small) | `Sidecar=1`, steps A-B (two locations), save, quit to menu, load the save, wait 15 s; arms: load an older save of the same game; delete the file and load; edit one `rect` in the file and load | `atlas:mw sidecar write save key=K slots=2 sims=2 ticks=T rc=0`; after the load `atlas:mw sidecar load key=K status=ok slots=2 listed=2 joined=0 strays=0 gone=0 sims=2; logged only`; arms: `status=missing (stale ...)`, `status=missing (no sidecar)`, `status=DAMAGED (Sim .. of slot .. is outside it ...)` | the four verdicts as listed; the file sits beside the other sidecars and the `.sims3` folder holds no file of ours; `sim_at` of both Sims unchanged by the load; `scriptErrorsMax: 0`; the save dialog shows no error (the gate returns 0) |
| MW-6 (T-MW3 small), job 1: install and off-state | `Isolate=1`, Track=1, no TestTier, an EA world, 10 min of play, CAS once, a save | `patches: multiwindow-isolate installed (...)`; `atlas:mw isolate self-check PASS (24 checks, 0 failed)`; `atlas:mw isolate installed: 5 hooks ..., 11 shapes`; `atlas:mw isolate on L1 tier 2048 rect (...)`; `atlas:mw isolate off: not live play ...` on CAS; quit line with the five tallies | no crash, no `shape-mismatch`; frame time within noise of an `Isolate=0` run of the same queue (compare inside the run); portraits, thumbnails, CAS and the map view look as without it inside the rectangle; `scriptErrorsMax: 0` |
| MW-6 (T-MW3 small), job 2: two locations | `Isolate=1 TestTier=512` on `AtlasCawStitchedWN_4096`, docs/069 steps A-D, screenshots at A and B, select b at B | `atlas:mw isolate on L1 ...` then `on L2 ...` after selecting b; tallies rising | at B nothing of a's location is drawn from b's (screenshot), shadows and fog of the other location absent; `IsObjectOnScreen` false for a Sim of the other location (harness probe); household `sim_at` unchanged; a control arm `Isolate=0` draws both |
| MW-10 first piece | `SameSlot=1`, docs/069 steps A-D | `atlas:mw sameslot table 1 slots (fewer than two: InSameSlot answers true); asked 0, no 0; no hook asks yet`, `table 2 slots` at B, `table 1 slots` at D; `atlas:mw sameslot quit asked=0 no=0 ...` | the table follows the tracker; asked stays 0 until a hook exists; behaviour identical to `SameSlot=0` |
