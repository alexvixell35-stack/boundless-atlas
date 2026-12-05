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
| 4 | **Loaded ordinary lots in the leaving strip.** P1 holds one page and it is session data; re-cloud (merged, §6.1) is one lot at a time over that page. The driver now holds the window for any loaded lot; a test command pages one out and refuses two [verified] | built now (safe hold); the real fix unbuilt | P1 page state per lot and pages kept as save data, §6.1; G-696 |
| 5 | Born-paged lots still empty in the leaving strip were taken for ordinary lots by the script half | built now | §2.4 |
| 6 | **Save after a slide, then load:** window sidecar and window restore (design A) | built | `[Rebase] WindowRestore`, default 0; live compare never passed (G-606) |
| 7 | Window restore refused a world with bridges (`wr-bridges`, G-623); PR #85 keeps bridge chains in the set | built now | H2 recomputes each bridge from its object, §6.4 |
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
| 22 | A held route's tile ids (`Fog.Held`) across a slide | built now | the hold keeps its blocked point and the window shift it was read at (`RebaseNative.Window` 4 / 5); each wait round moves the point by the shift since (`FogCore.Follow`, a slide adds its step to every position and to the shift) and takes its tile again (fog self-check 60) |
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
| J14 restore-bridges | 7 | a set built with PR #85 (bridge chains kept): slide, save, reload | `window restore H2: bridges recomputed from their objects N of N`, N > 0; no `wr-bridges`; a Sim walks over a bridge after the load |
| J15 drive-loaded-lot | 4 | `AutoSlide=1`; one loaded ordinary lot in the leaving strip | `hub: R-9 leaving strip: ordinary lots 1`; `drive: not asked, the hub would refuse: leaving-strip-loaded-lot`; no `hub: parked`, no `p1 out`; a save passes |
| J16 slide-drop-save | 4 | `rebase slide` by hand over one loaded lot (P1 out + drop), then save | `p1: save-refused kind=save`; the notice; slide back, `p1 in`, save passes (records why the driver holds) |
| CAW `gate-snap-2048`, then `slide-set --run-caw` | 29 | docs/067 §1 | 1 gate with links; the set checks ok |

Before each queue: `node tools/holder-coverage.ts <queue.json>` and the s3 preflight on this build's `log-formats.json`.

## 4. Top risks for the 12-10 release

1. Items 2 and 3: an entered column has no lots and no routing. The release slides over land a Sim cannot use.
2. Item 4: in any neighbourhood the household has visited, one loaded lot in the leaving strip holds the window
   (driver) until lot pages are save data (§6.1). This is now the first thing to build.
3. Item 6: the reload of a slid save has never passed live (bridges no longer refuse it, offline only).
4. Nothing of the slide's 50 switches has run together in a game; the Rd walk time per slide is unmeasured, and the
   driver slides every 256 m of travel.
5. Item 17: a household spread wider than the window holds it; multi-window comes after the release.

## 5. Next, in order

1. Item 4 (re-cloud the leaving strip's loaded lots; docs/071 says the save data-loss fix comes first).
2. Items 2 and 3 together (lot shells and routing of an entered column): static read first, then build.
3. Item 7 (bridges at H2), then J5 and J14.
4. Queue J1-J8 once a game slot is free; J9-J11 record today's limits.

## 6. Second pass (2026-12-04, later, same branch)

### 6.1 G-696: merge of the streaming lane, and what it does not solve
Merged `feature/stream-next-1204` at `21ecb1c` (merge `79e4e6b`, clean; that lane goes on adding commits). Read there:
`RecloudCore.cs`, `Recloud.cs`, the gate `p1-dropped` in `PagedLots.cs`.
- Re-cloud is **one lot at a time**: it runs P1's own `out` and `drop`, and P1 keeps one page (`Recloud.cs` header,
  "shortcut: one lot at a time") [verified].
- The page is **session data**: gate `p1-dropped` refuses every save while a lot is dropped, and re-cloud pages its lot
  in again after a refused save [verified]. A lot the window has slid away from cannot be paged in for the save.
- So before the merge a slide that dropped a loaded lot, then a save, wrote that lot empty; after it, such a slide blocks
  saving until the window is back [inferred from the gate's own reason; job J16].

Wired (`b20f161`): every refusing lot is logged (`hub: R-9 leaving lot refuses: lot 0x.. '..': <why>`, first 8; the
result names the first and the count); `SlideParkCore.LeavingPlan`: the driver holds the window for any loaded ordinary
lot (`leaving-strip-loaded-lot`), a test command pages one out and refuses two, as before; the driver runs the hub's
rules as a dry look before it asks (no NPC parked, nothing paged for a refusal); a refused drop calls
`PagedLots.AbandonWritten`. slidepark 44.

**Exact blocker, in build order:** (1) P1 page state per lot (today one `sLot` / `sStage` and one page file); (2) the
page of a dropped lot kept as save data: copied or committed beside each save in the SaveBracket, like the born
manifest; (3) the load makes that lot an empty shell whose page is that file (the born-paged path with a page source
other than the world file, born.inl "foreign"); (4) gate `p1-dropped` then passes for lots that have such a page.
After that the hub pages out every loaded ordinary lot of the leaving strip, one per tick, and `LeavingPlan` loses its
`Hold` and `OverPager` answers.

### 6.2 G-695, lots of an entered column: not buildable from what is known
Born paging needs a lot shell in the loaded world: the shell (lot record, id, bounds, list entry `WM+0x9C`, renderer)
is made by `Lot_Load 0xACF520`, reached only through lot vtable `+0x18` `0xACF9D0`, from `LoadLots 0xC678D0`, whose one
caller is the world load (`0xC6D264`) [verified, docs/036 V-036-1]. A region other than the loaded world has no shell,
so there is nothing for P1 or born to page into. **Blocker:** a static read of `LoadLots` (allocation, constructor,
the stream context it hands to `+0x18`, `Lot_FinishLoad`, the list and hash-grid insert), to call it for one lot record
of a region package at the window's shift. No game copy was reachable from this checkout (`shape-rows-check` SKIPs), so
no address could be checked the docs/034 way: nothing built. Then: shell per entered cell at R-9, born list entry with
the region file as page source, page-in as for every other born lot.

### 6.3 G-695, routing of an entered column: buildable, not CAW-only
- What the per-region routing job gives: each region file carries its own routing resource R (CAW
  `RebuildRoutingData`, 2048 m, 4,096 chunks, region-local) [verified docs/047 §3.3, docs/067 §1 steps 5-6]. At run
  time only the loaded world's R is read, at world load. Nothing reads a neighbour's R: the strip pack holds terrain
  cells only and the grid half comes from the region file into a scratch `TerrainData` [verified, `strip-pack.ts`].
- CAW is needed once per region (done by the set build), not per slide. The entered column's routing can come from the
  neighbour region file: R's records are chunk-relative, so a tile moves by re-keying its offset-table entries
  (docs/022 §8.9.1 "Re-key on enter"). Built already, offline: `tools/lr-cut.ts` (region graphs and seam windows to
  512 m tiles), the host tile store (protocol 6, `LrGet` op 33), `[LongRoute] Pack` for a leaving tile.
- **Not built: LR-3 enter** (docs/046 §4.8 "Design check of the waiting packages"). Its open static checks, both on the
  exe: room in R's record area for the entering records ((a) slack reserved through EA's reallocating rebuild
  `0x810720`, or (b) our own area with `R+0xC` / `R+0x10` swapped under the routing lock, every reader of `R+0xC`
  checked for a cached pointer); the lot portal references and the world-lot tree re-keyed with the tile. EA's builder
  is not local (G-505), so tiles must come from `lr-cut`'s seam windows, not from a plain cut of the region's R.
- Not built here: it writes EA's routing table and the two checks need the exe.

### 6.4 G-623 bridges (`6abba16`)
A bridge element stores no position (`Slots`: `H_BRIDGE`); the live slide derives it again with EA's element recompute
(vtable `+0x44`, `g_elemFix`) after pass O. The restore now does the same at H2, after the object load:
`WrBridgesFix`, line `window restore H2: bridges recomputed from their objects N of N (G-623)`; a differing count or a
fault marks the session damaged. No new address. Rebase self-check 1045 (3 new). [inferred: safe in H2's context]

### 6.5 swap-target-check (`9c5a052`)
`RebaseWalk.Refill`'s `Add` / `Clear` lookups run only for `HashSet<T>`; both lines carry `not-swapped:` now. PASS.

### 6.6 Gates after the second pass
Native build 0 warnings; managed build; rebase self-check PASS 1045 x 4; meta scope PASS (15 self-checks, 0 leaks);
`tools/selftest/*` all PASS, with recloud, tilepage and pageset from the merge; icall-guard, standdown-check,
swap-target-check PASS; log-formats diff against main: added only, 0 removed, 0 changed.

## 7. Third pass (2026-12-04, with the game image and the decompile at hand)

### 7.1 G-695 lots: the static read is done, the build is not
Read on a scratch copy of Steam 1.67 `TS3W.exe` (stamp and size checked), written up in docs/036 §13. Nothing wired.
- `LoadLots 0xC678D0` makes no lot [verified]. Top nodes come from the list reader `0xC66310`, a layer's lots from the
  layer header reader `0xAAA190`; both make a node with the factory `0xC64420(WM, kind, name, id)` (lot: `0x4C0` bytes,
  constructor `0xAC19F0`). §6.2's "allocation, constructor, list insert" is answered there.
- The load context that vtable `+0x18` takes is six fields (`0xC6DF00`): package, two caller arguments, the package's
  `+0x28` answer, the per-lot-file byte, the I/O set. P1's page-in already builds the package, set and reader.
- `Lot_Load 0xACF520(lot, ctx, id, 0)` reads record type `0xD063545B` with the lot id as instance. A layer loads its
  children through `0xC71BB0`.
- EA makes lots at run time only empty (`0xACEB20`: houseboat `0x792CA0`, a tool at `0xD419AD`). No code calls `+0x18`
  after a world load.

**Not built. Exact blockers (docs/036 §13 B1-B5):** B1 the record is in the region's own frame and `Lot_Load` builds
the shell there at once (`0xAABCA0`, renderer `0xAB4A20`, events at `0xACF78B`); B2 `BornThunk` skips only while a
world load runs (`WM+0x41` 0), so a late `+0x18` would load every object at once (`0x0106528C` -> `0xC70320`); B3 object
ids of two region files are not known to be disjoint (`0xC64230` registers world-wide); B4 the steps after the load
(`0xC63180`, `0xC5FB80`, `0xC6AEB0`; run-time create: `0x835110`, `0xAB22B0`, `0xC645F0`) are unread; B5 the factory and
`+0x18` have never run after a world load. A wrong guess in B1 or B2 puts a lot on top of loaded land or loads a
second region's objects under live ids, so no call was wired, not even behind a switch.

**Next:** B1 (a shifted record in a temporary package, or a one-lot form of the rebase lot pass), B2 (shell-create
flag in the thunk, born entry with the region file and its shift as page source), then a probe behind a default-off
switch on a one-lot region file (J11). Item 2 of §1 stays "unbuilt"; §6.2 is superseded by this.

## 8. Fourth pass (2026-12-04, integration): re-born wired into the leaving strip

Offline only, no game run. Item 4 of §1 (G-696) is now **built for clean born-marked lots**, behind `[Stream] ReBorn`
(default 0); a dirty lot holds the window as before. §4 risk 2 stays for every lot the household has visited.

### 8.1 Merge
`feature/stream-next-1204` merged again at `0823b8d` (merge `ed58b91`, clean; the first merge was at `21ecb1c`). It
brings P1 page state per lot (P1 version 4: `PagedLots.IsDropped`, `OutDropPark`), the save gate that hands clean
dropped lots to born, and re-born (P1 version 5, `ReBorn.cs`, `ReBornCore.cs`). Start line of this branch:
`p1=5 ... rebase=30 ... fd=2 lr=1` [verified, read from the built atlas.asi].

### 8.2 The three call sites (`Rebase.LeavingLots`; rules in `SlideParkCore`)
As docs/handoff/stream-next-1204.md "Slide wiring" gives them, one commit each.

| # | Commit | Site | Before | Now |
|---|---|---|---|---|
| 1 | `50abfcd` | the leaving-strip loop | `PagedLots.DroppedLot() == lot.LotId` (P1's current cycle only) | `PagedLots.IsDropped(lot.LotId)` (also a parked cycle) |
| 2 | `81e5c27` | two or more loaded lots | refused, `leaving-strip-lots-over-pager` | each lot: `PagedLots.OutDropPark(id)`, on `p1: RESULT PASS` `ReBorn.Do(id, "slide")` |
| 3 | `3f82df9` | the hold | the driver held the window for any loaded lot | hold = `PagedLots.IsDropped(id)` after the offer to born; `SlideParkCore.Holds` |

What each caller gets [verified in code and by the self-check; not run in a game]:

| Caller | Leaving strip | Result |
|---|---|---|
| driver, `ReBorn=0` | any loaded ordinary lot | held on the dry look, nothing paged: as before (J15) |
| driver, `ReBorn=1` or `2` | only clean born-marked lots | each paged out and re-born (`atlas:reborn done .. for=slide`), the slide goes on, a later save passes |
| driver, `ReBorn=1` or `2` | one dirty lot among them | held on the dry look, **nothing** paged, not even the clean lots |
| driver, any | a lot P1 dropped earlier (test command, re-cloud) | held. New and stricter: it was a shell that left with the step |
| test command | loaded lots | every lot paged out (P1 version 4) and offered to born when the switch is on; never held, as before |
| any, atlas.asi older than P1 version 4 | two loaded lots | `leaving-strip-lots-over-pager`, nothing paged: as before |

Today's rule is kept: a dirty dropped lot holds the window. The driver asks `ReBorn.May` for each loaded lot before it
pages anything, so it still never drops a lot that would stay P1's.

Where this differs from the text of the streaming handoff, on purpose:
1. `ReBorn.Do` is called only when `ReBorn.On()`. Asked with the switch off, `Do` writes `atlas:reborn refused ..
   switch-off` and counts `reBornRefusedOther` [verified in `ReBorn.cs`]; that handoff says "nothing changes". Its two
   other callers (the save gate, the probe command) ask `On()` first too.
2. One refusal prefix for a refused step, `leaving-strip-page-out: lot 0x..: <P1's result line>`; `leaving-strip-drop`
   is gone (`OutDropPark` does not say which step refused; the result line does).
3. The hold's text after its prefix: `leaving-strip-loaded-lot: N lots hold the window (first 0x.. 'name': <why>)`,
   why = `dirty`, `switch-off`, `not-born-marked`, `history-unknown` or `dropped`.

Known limits [inferred, not run]:
- A lot `ReBorn.May` allows and born then refuses at the commit (`born refused the lot (-6)`: objects still on the lot
  after the drop) stays dropped inside the window. It holds the driver and refuses saves until `p1 in`; nothing pages
  it in again. Job J19.
- A clean lot that re-cloud or a test command dropped earlier holds the driver's window until a save hands it to born
  or it is paged in. The hub offers to born only the lots it paged itself.
- `PageInEntered` still reads `PagedLots.DroppedLot()` (one lot, a log line only).
- docs/022 §8.8.16, docs/030 G-696 and PLAN.md still describe the one-page rule; they are not edited here.
- **Section number used twice:** main took docs/022 §8.8.54 for the Rd walk (#89, in the log line `Rd gc ...;
  §8.8.54`) after this branch took it for the slide driver. This branch is one commit behind main. Before its pull
  request the driver's section and its references are renumbered: `PLAN.md` (2), `docs/022`, `docs/030`, this file,
  `Rebase.cs` (2), `SlideDriveCore.cs`, `atlas.ini`, `rebase.cpp` (4), `tools/selftest/slidedrive/run.ts`.

### 8.3 Checks and gates (head `3f82df9`, 47 gates, 0 failed)
- slidepark: 54 checks (cases "clean -> re-born" and "dirty -> hold"), 13/13 mutants caught; the plan had no mutation
  runs before.
- `native\atlas\build.cmd` (/W4 /WX) and `node tools/build-mod.ts`: built.
- `tools/selftest/*`: all PASS (reborn 35/35, recloud 53/53, tilepage 46/46, pagesave 36/36, houseboat 36/36, predict
  20/20, pageset 6/6 mutants). `native/atlas/test-*`: all 7 PASS. terrainopt: driver built, oracle not run (needs the
  game image).
- asi exports: rebase self-check PASS 1045; meta scope PASS (15 self-checks, 1120 guarded globals, 0 leaks);
  `AtlasSelfCheck` 36, born 35, rings 49, loader A 22, multi-window 7: PASS.
- `icall-guard`: PASS. `selfcheck-standdown-check`: PASS (10 sites). `swap-target-check`: PASS.
- `log-formats diff`: against the merge base `c282d1a` +55 added, 0 removed, 0 changed; against origin/main `b7cbf13`
  1 removed, the `Rd gc` line of #89 that this branch does not have yet; against the last head `3e1b279` +18 added,
  10 changed, all from the streaming lane (`PagedLots.cs`, `Recloud.cs`, `TilePage.cs`, `predict.inl`), none in
  `Rebase.cs`. 2080 queue rules scanned, 0 break.

### 8.4 Jobs to add (none written, none run)
All on `AtlasSlide4096` with the release switches, `[PagedLots] Probe=1 BornPaged=1`, a new game from the world file
(born needs its skip list).

| Job | Setup | Require |
|---|---|---|
| J17 strip-reborn-drive | `AutoSlide=1`, `WindowRestore=1`, `[Stream] ReBorn=1`; one clean born-marked loaded lot in the leaving strip | `p1: cycle of lot .. parked`; `atlas:reborn done lot=.. for=slide`; `RESULT PASS rebase slide`; `drive: slid`; a save passes; back at the lot `atlas:born pagein .. census=equal` |
| J18 strip-dirty-drive | as J17, a household Sim visits the lot first | `drive: not asked, the hub would refuse: leaving-strip-loaded-lot: 1 lots hold the window (first 0x.. '..': dirty)`; no `p1 out`; a save passes |
| J19 strip-reborn-refused | as J17, a lot whose drop leaves objects (if one exists) | `atlas:reborn refused .. for=slide: born refused the lot`; `RESULT REFUSED .. leaving-strip-loaded-lot: 1 lots hold the window (.. dropped, not re-born)`; `p1 in`, then a save passes |
| J20 strip-two-lots (stream job 14) | test command, `ReBorn=0`, two loaded lots | no `leaving-strip-lots-over-pager`; two `paged out (P1 out + drop)` lines; the next ask `paged shells 2` |
| J21 strip-mixed (stream job 22) | test command, `ReBorn=1`, one clean and one visited lot | `atlas:reborn done .. for=slide` for the clean lot, `atlas:reborn refused .. dirty` for the visited one, the slide runs; with the driver instead: J18's line, nothing paged |

J9 (leaving-two-loaded) now expects J20's lines. J15 keeps its prefix `leaving-strip-loaded-lot`; the text after it
changed (§8.2).

### 8.5 Found by the integration build: the G-623 check read past its fake bridge (fixed)
`rebase-wr-check.inl` (commit `6abba16`, §6.4) built its fake bridge with 0x40 bytes and ran `WrBridgesFix` on it with
`FakeElemFix`, which reads the element's object pointer at `+0x1B8`: 0x178 bytes past the block [verified: cdb on the
merged asi, `cmp dword ptr [ecx+1B8h],0`, access violation `0xC0000005` in `rundll32 atlas.asi,AtlasRebaseSelfCheck`].
- On this branch alone and on the Sims branch alone the self-check passed: the word after the block happened to be
  readable and 0. With the Sims lane merged the heap lay otherwise and the read hit an unmapped page.
- The rebase self-check also runs in the game at start when `[Rebase] Enable=1` (`rebase.cpp`, "SKIP self-check
  failed"). So every build with `6abba16` could crash at start, or take a wild pointer for the bridge's object, with
  the rebase on [inferred; never seen in a game]. Builds that carry it: this branch from `6abba16` on (also on the
  remote), `feature/atlas-all-1204`. Not main, stream, Sims or multi-window.
- Fix: the fake bridge is a whole element (0x1C0 bytes). Rebase self-check PASS 1045 in all four ini states here and
  on the merged tree that crashed.
- Same pattern looked for [verified by reading]: every other block handed to `FakeElemFix` is 0x1C0 or 0x200 bytes
  (`rebase.cpp` `els`, this file's `e1`, `e2`, `rd`). Other fakes were not audited; a page-heap run of the self-check
  exports would find the rest.
