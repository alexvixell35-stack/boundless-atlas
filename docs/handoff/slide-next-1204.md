# Handoff: what the slide still lacks, and what was built (2026-12-04)

Branch `feature/slide-next-1204` off main `c282d1a`. Offline only: no game run, no CAW run. Read for this pass: docs/022
§6, §7, §8 (§8.1-§8.6, §8.8.27-§8.8.53 by heading and the parts named below), docs/067, docs/070, docs/071, the five
slide handoffs of 12-04, PLAN.md "Release: sliding 4096", docs/030 SHIP rows tagged rebase, and the code
(`Rebase.cs`, `SlideParkCore.cs`, `rebase.cpp`, `rebase-strip*.inl`). Tags: **[verified]** = read in the code or run
here; **[inferred]** = reasoned, not run.

## 1. What a complete, safe slide in a real game still lacks

Status: **built now** (this branch), **built** (on main, offline, live proof open), **PR** (open), **unbuilt**.

| # | Item | Status | Note |
|---|---|---|---|
| 1 | **The window follows the selected Sim.** A slide ran only from the `rebase slide` command [verified] | built now | `[Rebase] AutoSlide`, §2.2 |
| 2 | **Lots of an entered column.** No code makes a lot shell for a region other than the loaded world: `PageInEntered` only logs, the strip pack holds no lots, nothing calls `Lot_Load 0xACF520` [verified]. A slide into region (1,0) shows terrain, roads, ponds and sea, no lots | unbuilt | designed as stage S3 in docs/050 (G-647); G-695 |
| 3 | **Routing in an entered column** is count 0 after pass Rt until EA's whole-graph rebuild runs (PLAN `routing-rebuild-pending`, unowned). §8.8.33 runs the rebuild only when EA already flagged it, before the slide | unbuilt | needs RE of what fills the entered chunks (region routing R, docs/046 tiles) |
| 4 | **Leaving strip with two or more loaded ordinary lots** refuses (`leaving-strip-lots-over-pager`: P1 holds one page) [verified] | unbuilt | re-cloud on demand, docs/071 order item 2; G-696 |
| 5 | Born-paged lots still empty in the leaving strip were taken for ordinary lots by the script half | built now | §2.4 |
| 6 | **Save after a slide, then load:** window sidecar and window restore (design A) | built | `[Rebase] WindowRestore`, default 0; live compare never passed (G-606) |
| 7 | Window restore refuses a world with bridges (`wr-bridges`, G-623); PR #85 keeps bridge chains in the set | unbuilt | move bridges after the object load (H2) |
| 8 | **Save during a slide.** The native gate holds the sim thread, so EA's save cannot run inside the native passes; a save in one of the hub's yields sees a whole old-frame world (parked ids in the sidecar, rings refuses while a page-out is open, pending lazy holders flushed at the gate) [inferred] | built | job J5; the driver never asks during a save (built now) |
| 9 | A save made after a slide, loaded **without the mod**, shows the main world with shifted contents (Q-A, G-190, G-193) | unbuilt | Rodney's call: "this save needs the mod", or slide home before the save |
| 10 | **Position holders** (docs/070): 46 of 51 kinds covered, proof lines live-unproven | built | `tools/holder-coverage.ts` per queue |
| 11 | Holders reachable only from yielded task locals (a `List<Vector3>` local), struct fields of generic instances (§8.5) | unbuilt | walk from typed task slots into the heap |
| 12 | A scene model EA builds from an already shifted object during sim passes is shifted twice (I-022-148) | unbuilt | per-model owner check |
| 13 | A rollback on the sim fallback leaves effects shifted (G-611) | unbuilt | inverse walk as a main-thread job |
| 14 | Raw-memory vacated-range scan and a new native writer census (§8.3, Q-070-1) | unbuilt | low value on this release: the window is [0, 2048), so the value test matches screen sizes and counters [inferred] |
| 15 | UH-5 / UH-6 classification, camera proxy `+0x650`, model-hash writer `0x863580` | built | "S, unproven" in PLAN |
| 16 | **Frozen left-behind Sim** (§6): switch mode has FZ-1, frozen park and placement built; the rest (RG-3) waits for the region switch | built / not the slide's | - |
| 17 | The same in **window mode** (G-207): no per-region `.nhd`, so no store for a household Sim outside the window | built now (interim) | the window holds, nobody is left behind (§2.2); the real answer is a second window (docs/049, the multi-window lane) |
| 18 | **Crossing without a loading screen:** crossing gate, fog stages, prefetch, strip in the background and ahead, no black layer | built | all default 0, offline |
| 19 | HoldMain as SplitRender's fallback | PR #64 | - |
| 20 | **Fog and rings follow:** fog centres and effects shift (UH-5, UH-6), fog tiles are re-marked by the strip build, viewer points are read each update; `Fog.cs` rebuilds its lot centres and areas each update [verified by code read]; ring records keyed by lot id [inferred, docs/070] | built | live: job J12 |
| 21 | Pixel table and fog fill across a window shift | PR #86 | - |
| 22 | A held route's tile ids (`Fog.Held`) across a slide | unbuilt | minor: the hold ends at its ceiling |
| 23 | **Known-case leftovers:** kc3 / kc4 self-check restores | PR #60, #61, #62 | - |
| 24 | Sims parked for a slide that was then refused stayed out of the world | built now | §2.1 |
| 25 | A hub command waits without limit for a household Sim to leave the column (`Busy` stays up, page-ins stop) | built now for the driver | manual commands wait as before (tests rely on it) |
| 26 | EA's NPC task reset for a task-local hit in an unknown layout (§8.5) | unbuilt | such a hit waits, then vetoes |
| 27 | Unproven live: I-022-113 / 114 (parked Sim save), I-022-128 (EA saves an out-of-world object), I-022-107 (page shift) | built | jobs exist in the release gate |
| 28 | EA 1.69: every slide site is Steam 1.67 | PR #7 | nothing here adds a site |
| 29 | Set: one land crossing (the road gate); walk corridors link no dry land (docs/067 §1.1) | built / CAW | `gate-snap-2048`, then `slide-set --run-caw` |
| 30 | `SelfCheckScope` held 256 globals, rebase lists 257: the meta check failed on main [verified] | built now | §2.3 |

## 2. Built on this branch

One commit per item. No push, no PR.

### 2.1 Parked Sims come back after a slide that did not run (`b325770`)
`Rebase.RunQueued` restores parked Sims after every command, as it did for parked objects. Files: `Rebase.cs`,
`tools/selftest/slidepark`. No switch (inside `rebase slide` only).

### 2.2 The slide driver (`f9a146d`)
`[Rebase] AutoSlide=0`, `AutoSlideEdgeM=384`; design and lines in docs/022 §8.8.54. Files:
`mods/atlas/src/SlideDriveCore.cs` (pure), `Rebase.cs` (`DriveTick`, two bail-outs in the hub for driver commands),
`rebase.cpp` (ini, `Window` 29..32, `RB_VERSION` 30), `rebase-strip.inl` (`g_r9NoWorld`), `atlas.ini`,
`tools/selftest/slidedrive` (new). No hook and no address added, so nothing for docs/034.
- One 256 m cell per slide, toward the centre: the step StripPrebuild builds ahead.
- Household, selected and unknown-scope Sims hold the window; a notice after 10 s.
- Low set edge from the shift; high set edge from the native dry run before anything is parked or paged.
- Never asks with `WindowRestore` off, during a save or trip, in Edit Town, damaged, or while a strip builds.

### 2.3 Self-check scope table (`954f85f`)
`selfscope.h` `kMax` 256 -> 512. Meta check `rundll32 atlas.asi,AtlasSelfCheckScope` passes again.

### 2.4 Born-paged shells in the leaving strip (`7a61a50`)
`Rebase.LeavingLots` decides through `SlideParkCore.LeavingLot` (pure): P1's dropped lot and born-empty lots are shells,
as in the native gate (`EaR9Shell`). Before, one born-empty lot was paged out empty through P1 and two refused the slide.
Files: `Rebase.cs`, `SlideParkCore.cs`, `tools/selftest/slidepark`. No switch.

### Gates (2026-12-04, this branch)
- `native\atlas\build.cmd` (/W4 /WX): built, 0 warnings. `node tools/build-mod.ts`: built.
- Rebase self-check: PASS 1042 checks, four ini states. Meta scope: PASS, 15 self-checks, 0 leaks.
- `tools/selftest/*`: slidedrive 60, slidepark 39, rebasewalk 147, fog 59, multiwindow 65, freeze 206, park 65, predict
  57, ready 115, routeaware 55, savebracket 24, pageset 39, lotseam 31, decodeahead 32, fardesc 142, guard 12, seedbind
  10, seedsims 54572, houseboat 36 / 36 mutations, readable 9: all PASS.
- `native/atlas/test-*`: heights 96, longroute 102 (needs `S3M_ROOT`), paint 24, pixels 60, predict 26, tilelocal 12,
  tiles 24: all PASS.
- `icall-guard-check`: PASS. `selfcheck-standdown-check`: PASS (10 sites). `log-formats diff ref:origin/main root:.`:
  +10 added, 0 removed, 0 changed; 0 queue rules break.
- Not clean, and not from this branch: `swap-target-check` FAILs on main too (`RebaseWalk.cs:971-972`, the G-689 re-key's
  `Add` / `Clear` lookups carry no `swap-safe:` / `not-swapped:` note; file untouched here). `shape-rows-check` SKIPs
  (no game copy beside this checkout); this branch adds no shape row.

### Overlap with open PRs
- #60, #61, #62, #64 edit `rebase.cpp` (and #62 `Rebase.cs`): expect text conflicts on the `RB_VERSION` line, the ini
  reads, `IcWindow` and the `RbScopeKeep` list. No logic overlap: nothing here touches SplitRender or HoldFallback.
- #86 edits `atlas.ini` (another section), `Fog.cs`, `Rings.cs`: no overlap. #85: none.

## 3. Game and CAW jobs to queue

s3 harness, set `AtlasSlide4096`, the release switches of PLAN.md plus the ones named. Every job: FAIL on
`RESULT FAIL`, `damaged`, `MISMATCH`. None is written or queued yet.

| Job | Tests item | Setup | Require |
|---|---|---|---|
| J1 drive-walk-east | 1 | `AutoSlide=1`, `WindowRestore=1`, `StripBackground=1`, `StripPrebuild=1`; move the selected Sim east in 100 m steps | `drive: AutoSlide on, .* window restore in`; `drive: the selected Sim at .* asks 'rebase slide -256 0'`; `RESULT PASS rebase slide -256 0`; `drive: slid; window shift \(-256, 0\)`; later `strip prebuilt hit [1-9]` |
| J2 drive-set-edge | 1 | at shift (-2048, 0), go on east | `drive: set edge: no world to enter` once; no `hub: parked` and no black layer before it; no `asks` after it |
| J3 drive-low-edge | 1 | at shift 0, walk to the west edge | no `drive: .* asks` |
| J4 drive-household-hold | 17 | a second household Sim 100 m from the west edge, the selected Sim walks east | `drive: held by the household:`; 10 s later `the player is told`; the second Sim's place unchanged; after it joins: `asks` |
| J5 drive-save-reload | 6, 8 | two driver slides, save, reload; and a save started while `Rd prep` runs | `window: saved key`; after the load the window restore's lines and `drive: AutoSlide on`; household places equal; the mid-slide save loads clean |
| J6 drive-restore-off | 6 | `AutoSlide=1`, `WindowRestore=0` | `drive: not asking: window restore is off`; no slide |
| J7 refused-slide-npc | 24 | an NPC in the column, `rebase slide` toward the set edge (refused after the park step) | `hub: parked 1 non-household Sims`; `RESULT REFUSED`; `hub: after 'rebase slide .*': parked Sims: restored 1` |
| J8 born-shell-leaving | 5 | `BornPaged=1`, two lots still clouded in the leaving strip | `hub: R-9 leaving strip: ordinary lots 0, paged shells 2`; native `R-9 plan: .* \(paged shells 2\): ready`; no `p1 out` for them; back and near: both page in, census equal |
| J9 leaving-two-loaded | 4 | two loaded ordinary lots in the leaving strip | today `leaving-strip-lots-over-pager` (records the blocker); PASS once re-cloud lands |
| J10 entered-routing | 3 | after a slide, route the selected Sim 50 m into the entered strip | today: route fails; with the fix: arrives |
| J11 entered-lots | 2 | slide until region (1,0) is in the window; `lot-census` of the entered strip against the region file | today: 0 lots; with the fix: the region's lots as shells |
| J12 fog-rings-follow | 20, 21 | `FogStages=1`, `CrossGate=1`, `Prefetch=1` (PR #86 for pixels) | per slide `Fog tile` general, terrain, lot-ready on the entered tile; no cloud left on a ready tile; rings viewer line at the new place |
| J13 drive-soak | all | 30 min, the selected Sim driven around the gate road and back | every `asks` followed by `slid` or a refusal that names its cause; `Rd cost:` per slide; no growth of parked Sims |
| J14 restore-bridges | 7 | a set built with PR #85 (bridge chains kept): slide, save, reload | today `wr-bridges` (records the blocker) |
| CAW `gate-snap-2048`, then `slide-set --run-caw` | 29 | docs/067 §1 | 1 gate with links; the set checks ok |

Before each queue: `node tools/holder-coverage.ts <queue.json>` and the s3 preflight on this build's `log-formats.json`.

## 4. Top risks for the 12-10 release

1. Items 2 and 3: an entered column has no lots and no routing. The release slides over land a Sim cannot use.
2. Item 4: in any neighbourhood the household has visited, two loaded lots in the leaving strip stop every slide.
3. Items 6 and 7: the reload of a slid save has never passed live, and bridges refuse it.
4. Nothing of the slide's 50 switches has run together in a game; the Rd walk time per slide is unmeasured, and the
   driver slides every 256 m of travel.
5. Item 17: a household spread wider than the window holds it; multi-window comes after the release.

## 5. Next, in order

1. Item 4 (re-cloud the leaving strip's loaded lots; docs/071 says the save data-loss fix comes first).
2. Items 2 and 3 together (lot shells and routing of an entered column): static read first, then build.
3. Item 7 (bridges at H2), then J5 and J14.
4. Queue J1-J8 once a game slot is free; J9-J11 record today's limits.
