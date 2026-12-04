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
| MW-5 budget controller | built, logging only | `mods/atlas/src/MwBudgetCore.cs` (pure), `MultiWindow.cs` (`Budget`), `multiwindow.cpp` (icall `CommitMB`) | `[MultiWindow] Budget=0` | `MwBudgetTest.cs` (28 checks), 13 mutants; native self-check 9 checks |
| MW-8 sidecar `slots` | built: write after a save, read and verdict at load, logged only | `mods/atlas/src/MwSidecarCore.cs` (pure), `MultiWindow.cs` (`SidecarLoad`, `SidecarRebuild`, `SavePost`), `multiwindow.cpp` (icalls `SlotsLen` / `SlotsChar` / `SlotsWrite`), `SaveBracket.cs` (order note) | `[MultiWindow] Sidecar=0` | `MwSidecarTest.cs` (18 checks), 14 mutants; native self-check 14 checks |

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
  caller to ask the §6.5 policy); a new window starts at its normal tier (camera 2048, others 1024) when that fits;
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

## 5. Game jobs (none run)

All on Apex + bridge (Bin state `apex`), s3 current builds, world `AtlasCawStitchedWN_4096.world`, the docs/069 §3
steps (two household Sims, `place_sim` b far away, then back), ini `[MultiWindow] Track=1 TestTier=512` plus the
package's switch.

| Package | Job | Expected lines | Pass |
|---|---|---|---|
| MW-4 | `Pager=1`, docs/069 steps A-D, then a walk of a across 3 squares | `atlas:mw pager on core 1: map of N lots and M world-lot objects in S squares of 64 m (T ms); logging only`; `atlas:mw pager wanted W squares, loaded L, queue Q, drop queue D \| step +a -b \| lots in X out Y, world-lot objects Z`; `atlas:mw pager quit ...` | N = the world's lot count (461 named lots, docs/063); W near 52 per 512 m location (52 on a grid corner, self-test; the camera target adds its clipped disc), about double at step B; queue reaches 0; at step D drops follow; T under one frame budget is not expected (one scan, report it); `scriptErrorsMax: 0`; no page-in or slide line caused by the pager |
| MW-5 | `Budget=1` (with `Pager=1` for the queue input), same steps; second arm on an EA world without TestTier (one location) for 20 min of play | `atlas:mw budget B <n> MB pending <n> live <n> high-water <n> headroom <n>; L1* <tier> (required <tier>); ...; fog a..b ring r d1 0 \| free F MB growth G MB queue Q lots; logged, not applied`; `atlas:mw budget quit ...` | growth G rises with play and never below 0; B = min(F - 800, 700 - G) - 100 - pending by hand from the line; no tier below its required tier; with TestTier every tier = 512; the G-572 stress job proper (grow / shrink cycles against the free block) needs the pager to act, so it waits for MW-2 |
| MW-8 (T-MW5 small) | `Sidecar=1`, steps A-B (two locations), save, quit to menu, load the save, wait 15 s; arms: load an older save of the same game; delete the file and load; edit one `rect` in the file and load | `atlas:mw sidecar write save key=K slots=2 sims=2 ticks=T rc=0`; after the load `atlas:mw sidecar load key=K status=ok slots=2 listed=2 joined=0 strays=0 gone=0 sims=2; logged only`; arms: `status=missing (stale ...)`, `status=missing (no sidecar)`, `status=DAMAGED (Sim .. of slot .. is outside it ...)` | the four verdicts as listed; the file sits beside the other sidecars and the `.sims3` folder holds no file of ours; `sim_at` of both Sims unchanged by the load; `scriptErrorsMax: 0`; the save dialog shows no error (the gate returns 0) |
