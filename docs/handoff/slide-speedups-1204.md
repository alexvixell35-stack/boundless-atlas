# Handoff: slide speedups (2026-12-04)

Design: docs/022 §8.8.29 (items 1-5, progressive fog in item 5). Earlier handoff of the same lane:
docs/handoffs/lazy-slide-fog-1204.md. The previous agent stopped at its context limit.

## Merged on main
- PR #21 (`feature/lazy-slide-fog-1204`, merge affa93e): step 2 registry built. `[Rebase] RdRegistry` (0 off, 1 registry
  walk, 2 registry + full walk compared, `Rd registry check: equal|DIFF`); background census (4 ms slices, every 300 s,
  ends when a command is queued); `RebaseWalk.HitRoots / HitDepth / RootTypes / RegistryRoots / RegistryStatics / Diff`;
  `Rebase.RdWalk`. Also `[Rebase] BlackLayerSkipMs` (default 0) and the `Rd cost:` line (in-window ms, black-layer ms,
  registry size, census age, `pending at commit 0`). Native: ini reads, `IcWindow(10)` / `(11)` read-back, startup line
  `RdRegistry=%d BlackLayerSkipMs=%d`. Self-check rebasewalk 40 PASS (registry equals full walk, new root type, +d/-d).
- PR #22 (merge b3b79f7): progressive-fog design text (docs/022 §8.8.29 item 5, handoff step 3).

## Builds
`C:\Users\rodne\IdeaProjects\boundless-atlas\game-copy\lazyslide-1204\` (PR #21 code): atlas.asi
`528a895b527986be49c374342683fcd047c5cf96625c5eeca17478a5fab8af06`, atlas.package
`0c41a90531b59a1acc55188f21b6cc7b4332302a97a5de183c73b14d6d25c655`, atlas.ini. Build: `node tools/build-mod.ts`, then
`ATLAS_OUT=<folder> native\atlas\build.cmd`; new folder per build under the main checkout's game-copy.

## s3 queue
A Sonnet agent was writing `atlas-lazyslide-pond-1204` on s3 branch `bugfix/atlas-lazyslide-queue-1204` (worktree
`.claude/worktrees/atlas-lazyslide-1204`) for PR #21 only (RdRegistry=2, BlackLayerSkipMs=33). Check its commit; extend
or replace it with the all-ON queue below once the steps land.

## Open, in order (Rodney 12-04: build all; every switch default OFF, ON in tests)
1. **Done (branch `feature/tile-local-storage-1204`, build `game-copy\tilelocal-1204`): Tile-local storage at rest:** tile id + local position; origin applied at load / page-in; P1 `<page>.shift` ->
   tile id + local (read old files too); entities get tile id at store-write time. Self-check: tile-local + origin round
   trip bit-exact.
   Built: `[PagedLots] TileLocal` (default 0; startup line `paged lots: TileLocal=%d`), page-out line `p1 out: tile-local
   sidecar: tile (tx, tz), origin (ox, oz), lot local (lx, lz), window (sx, sz)`, page-in line `p1 in: tile-local sidecar:
   ... lot origin ok|MOVED|unreadable`. Inventory in docs/022 §8.8.29: only P1 pages needed it. Self-check
   native/atlas/test-tilelocal 12/12 PASS (180 write/read shift pairs, 900 objects bit-exact, old files).
2. **Registry: done** (`feature/registry-gap-noblack-1204`): the census gap is closed by type metadata (docs/022 §8.8.29
   item 1: proof, limits). RdRegistry=1 is the test setting; RdRegistry=2 = both walks compared (`Rd registry check:
   equal|DIFF`). Background line `Rd registry: type index N types in M ms`; `Rd cost:` carries `registry R of N roots, S
   of T static types, O objects`.
3. **No black layer on the normal path: done** (same branch): `[Rebase] NoBlackLayer` (default 0); normal path =
   SplitRender=1 and HoldMain=0, black only on the HoldMain path. Finding: the split path draws at least one frame with
   the camera slid and the scene models not (native `Rd view: N in-view models not moved in the commit frame ...`,
   expected N > 0); fix candidates in docs/022 §8.8.29 item 5.
   **Mixed frame fixed** (branch `feature/no-mixed-frame-1204`, docs/022 §8.8.29 item 5 "Step 3"; offline, no game run):
   with NoBlackLayer=1 the R-set starts in the main S job right after pass L (camera): effects, fog and every in-view
   model are written before that frame's Renderer_BeginFrame; the rest follow in the frame-begin chunks. Live check:
   `Rd view: 0 in-view models ...; commit frame: models M (T ms), effects + fog yes; late kinds: none`. Queue check to
   add: that line on every one-way split slide with NoBlackLayer=1, and the frame numbers equal (`camera in the S job of
   frame F, first R chunk at frame F`).
   **Double shift closed** (branch `bugfix/slide-double-shift-1204`, docs/022 §8.8.29 step 3 "Double shift closed"):
   models listed after the commit frame (park restore, page-in, EA; not the strip's cell models, which are not in the
   scene object manager's list) were appended and shifted a second time; now kept as born, never written, rolled back by
   the step. Queue check: `split R: models born since the commit frame N (placed in the new frame, never shifted)` on every
   one-way split slide with NoBlackLayer=1. Late path **closed** (branch `bugfix/slide-view-late-1204`, docs/022 §8.8.29
   "Late path: born kept apart", V-022-161): gate list at the end of the main S job; queue check `split R: late start:
   born since the S commit: models N, effects E, fog records F` on one-way split slides with NoBlackLayer=0.
   **No stale model at draw** (same branch, "No stale model at draw", V-022-160 / I-022-147): fast camera turn after a
   slide; queue check: every `split R view: frame F drawn with 0 in-view models unmoved` and `at draw: in-view unmoved 0`
   on the `Rd view` line. **Exact since branch `bugfix/slide-fast-turn-1204`** (docs/022 "Fast turn: exact view",
   V-022-162, closes I-022-147): the catch-up runs right before every Renderer_BeginFrame call with the frustum EA's cull
   builds (0x68D9E0 from [[0x11D1860]+0x24]), and the detector reads the main cull's own frustum at 0x6F1B1B; startup line
   `SplitRender view: pre-draw sites 4/4, cull detector on, exact catch-up on`; any turn size. Still open [inferred, I-022-148]: a model built by EA's frame update from an already shifted
   object during sim passes O / Rt / M is shifted twice (needs a per-model owner check).
   **Shadow, reflection and mirror culls: done** (branch `bugfix/slide-shadow-reflect-1204`, docs/022 "Shadow,
   reflection and mirror culls", V-022-168): the mirror pre-pass (0x6DF907), shadow (0x6EBEBE), reflection (0x6EA2FB) and
   shadow2 (0x6EC023) culls each catch up the unmoved models in their own frustum before they cull; while the R-set is
   unfinished the frame runs EA's inline culls (Renderer+0x28F cleared after 0x6EBA90). Also fixes the PR #52 cull stub
   (jmp entry; it faulted at the first main cull). Queue checks: startup `SplitRender passes: cull sites 4/4 (mirror,
   shadow, reflection, shadow2), job choice hook on, pass catch-up on`; every `split R passes: frame F culls saw 0 unmoved
   models`; `Rd passes: unmoved models in mirror / shadow / reflection culls 0` (regexes in docs/022). Needs a game run
   with shadows on (`culls seen` > 0).
4. **done** (branch `feature/progressive-fog-gate-1204`, docs/022 §8.8.29 item 5 "Built": `[Rings] FogStages`, self-check `tools/selftest/fog`). **Progressive fog per tile:** general fog -> terrain ready (ground clears, per-lot clouds) -> lot ready (imposter
   under haze before). Reuse `Rings.CloudsUpdate` (mods/atlas/src/Rings.cs ~373, EdgeClouds) and Dalexlol's PR #5
   pixels / progressive fill (`Rings.PxAsk`, `FillLots`, `kWorkFill`). Self-check: stage per tile correct.
5. **done** (same branch: `[Rings] CrossGate`, DoRoute swaps, `Edge hold` lines). **Crossing gate per stage:** terrain/roads walkable once terrain routing is ready; entering a lot waits for that lot;
   household > 10 s = that lot top priority + log; household Sims never moved. Self-check: clouded content unreachable.
   Read how P1 keeps paged lots from autonomy / routing / travel (PagedLots.cs `Refusal`, `BuildScope`) and reuse it.
   **Chain with ts3fixes BlockedUse: done** (branch `bugfix/gate-chain-order-1204`, docs/022 §8.8.29 "Swap chain", V-022-157):
   both swap orders chain; the read-back reads MonoMethod identities, never says UNKNOWN, and repeats on change. Queue
   check (CrossGate=1, ts3fixes loaded): `atlas:fog gate chain: chained: (ours -> BlockedUse|BlockedUse -> ours) -> EA;`
   FAIL on `NOT CHAINED|FAULT`. Build `game-copy\gatechain-1204`.
6. **done** (same branch: `[Rings] Prefetch`, `AtlasFogNextTerrain`, P1DecodeAhead wired). **Prefetch:** camera / household distance to the edge; terrain first, then nearest lots; prefetch hits on `cost:`.
7. **Lot load:** a and b **done** (branch `feature/lot-load-speedups-1204`, docs/022 §8.8.29 item 6: `[PagedLots] CloudedBudgetMs`, `[PagedLots] DecodeAhead`, entry point `Native.P1DecodeAhead(lotId)`, seam `PagedLots.LotClouded` for lane C's fog query; offline only). a) `[P1] CloudedBudgetMs` (default 0 = off; 6-8 ms per tick for loadA only while the lot is clouded and
   no Sim on it; 3 ms stays for visible lots; loader A in native/atlas/loadera.inl); b) decode ahead on a worker (page
   read, decode, record validation; object creation and scripts stay on the sim thread, sliced); self-check decode-ahead
   == inline decode; c) **done** (same branch: Born's queue jump + hurry) the lot a Sim waits to enter jumps the queue.
8. **R-9 strip build** of the entered column in the background under a cloud (rebase-strip*.inl), timed: terrain cells,
   meshes, kd-trees, keys apart from lots.
   **Done 2026-12-04** (docs/022 §8.8.38, branch `feature/strip-background-1204`): `[Rebase] StripBackground=0`; gate only
   detaches the wrapped shapes, frame-begin hook builds in SliceMs slices, fog tiles marked via `AtlasFogMarkTile`,
   readers held (next slide, every lot load, window save, striphash); `Strip cost:` line; self-check 824 PASS. Queue: set
   StripBackground=1 with StripBuild=1 on the strip set and match the `Strip cost: ... (background 1, N cells, ok)` line.
   **Height queries at pending cells: done** (branch `bugfix/strip-height-queries-1204`, docs/022 §8.8.38 "Height queries
   at pending cells", I-022-143 closed for them, V-022-162..164): EA's `0xC2A570` / `0xC2A6D0` and the segment tests'
   `0xC2A470` (17 call sites) answer a pending cell from a scratch record built by EA's `0xC2A840` with the finished
   inputs, any thread, independent of `[Rings] CrossGate`; idle cost one compare; self-check 862 PASS (11 new); build `game-copystripheight-1204`. Queue: the
   `Strip cost:` line now carries `height queries answered while pending N` before `(background 1, ...)`; startup must
   show `StripBackground: 17 of 17 EA height-query call sites hooked`. Open [inferred]: bit-equality of EA's real ray on
   the scratch vs the finished record (sample heights at strip points pending vs built on a live slide).
   **Prebuild 2026-12-04** (docs/022 §8.8.41, `[Rebase] StripPrebuild=0`, StripPrebuildMax=2, StripFrameMs=2): next slide's strip built ahead from camera / household edge distance, install in units under 2 ms per frame; `Strip cost:` appends `strip prebuilt hit N miss M, frame ms max X, build total ms T, prebuilt K (B bytes)`; offline only.

9. **Parking cases 1 and 6: done** (branch `bugfix/park-save-tilelocal-1204`, docs/022 §8.8.29 item 1 "Parked objects in
   saves" / "Models and shapes at the out-of-world move"; native rebase 15; offline only). Case 1: with
   `[Rebase] ParkTileLocal=1` the window sidecar's parked line carries each object's tile-local record (`id/tx,tz,lx,lz`,
   double bits); the load restores it at the load's shift (`MoveToRecord` + AddToWorld, or parked with the record); old
   sidecars read as before. Case 6: shapes never follow EA's `SetPosition` [verified]; `MoveToRecord` writes them, models
   follow by EA's posted move (counted pending). Queue checks to add (ParkTileLocal=1): park an object, slide, save,
   reload, slide back: `window check: ... tile-local records 1 of 1` and `hub: parked object <id> moved by ... models and
   shapes ... 0 models pending` a frame later in the object's place; native `park follow:` line.

`cost:` additions still to add: terrain ms, routing ms, per-lot ms (worker decode vs sim create), clouded vs visible
budget, prefetch hits, edge holds (count, ms, household max), black-layer ms.

Queue (s3, AtlasPondSet, all ON, dry-run 0 WARN, not started): slide with no black layer; three fog stages seen; a Sim
walking on cleared terrain while a lot is clouded; a Sim held at the edge then released; lot load ms clouded vs
visible; decode on the worker.

Owned by other lanes, stay out: parking, grid keys, routing rebuild, R-7, HoldFallback, the pond lookup holder.
- Rd bounded slide tick (docs/022 §8.8.39, `[Rebase] RdDelta`): census before the tick with adaptive slack, the tick re-checks only what changed; `Rd tick` on the `Rd cost:` line.
