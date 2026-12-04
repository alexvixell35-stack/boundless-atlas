# Handoff: streaming lane (2026-12-04)

Branch `feature/stream-next-1204` on main `c282d1a`. Area: docs/071 layered tile page-out, docs/050 predictive staged
streaming, loader A and born-paged leftovers. Built offline only: **no game run, no CAW run**. Every new switch is off by
default. No native address was added or changed (ini reads and one switch read-back only), so docs/034 needs no new row.

## Built

| # | Commit | What | Switch | Offline check |
|---|---|---|---|---|
| 1 | `d1ff9f0` | Save gate `p1-dropped` (SaveBracket order 8): a save or trip start is refused while a P1 lot is dropped and loader A is not in flight. Before, EA wrote the lot empty and the page (session data, the only copy) was lost on reload. Rule `PageSetCore.SaveRefused`; `PagedLots.DropGate` | none (only registered with `[PagedLots] Probe=1`) | `node tools/selftest/pageset/run.ts`: 45 checks, 4/4 mutants |
| 2 | `66ea57d` | `RecloudCore.cs`: docs/071 layer 2 rules (never-list, triggers test / memory / far, order, page-in rule with hysteresis, P1 result classes, session latch). `tools/selftest/mutate.ts` shared mutation runner | - (pure) | `node tools/selftest/recloud/run.ts`: 67 checks, 44/44 mutants |
| 3 | `f423599` | `TilePageCore.cs`: docs/071 layer 3 rules (tile key by floor division, census, activity with the interim rule, step order out and in, idle timer) | - (pure) | `node tools/selftest/tilepage/run.ts`: 77 checks, 42/42 mutants |
| 4 | `abd3264` | `Recloud.cs`: re-cloud on demand over P1's own `out` / `drop` / `loadA` / `in` / `verify`, one lot at a time; probe commands `recloud <lot\|auto\|in\|status>`; `PagedLots.AbandonWritten`. Native: `[Stream]` keys read in `predict.inl`, `IcStreamCfg` 10..14, line `atlas:stream layers` | `[Stream] Recloud=0`, `RecloudFarM=0` | builds, icall-guard |
| 5 | `a6ff57e` | `TilePage.cs`: tile census every 5 s, log only (`atlas:tile census`, `plan`); nothing paged | `[Stream] TilePageOut=0`, `TileM=512` | builds, icall-guard |
| 6 | `ef1563f` | `Predict.SampleTick`: one sim tick timed per poll loop feeds `PredictCore.Budget`; no speculative page-in while the average is above the gate | `[Stream] TickGateMs=0` (needs `Predict=1`) | predict self-check 57 (budget gate) |

How re-cloud works (commit 4): a trigger picks one loaded lot the never-list allows; P1 pages it out, so every P1 refusal
applies (P1 is the authority for objects in use and open interactions). While it is out, once a second: a household,
selected or unknown-scope Sim or the camera inside `FarM`, a Sim on the lot, the lot becoming active or a household lot,
an unread fact, or a refused save brings it back (`loadA`; EA's `in` when loader A refuses by its household rule), then
`verify` compares the census. A failed step or a census difference damages the P1 session (save guard) and turns
re-cloud off for the session. Page-out distance is `FarM x 1.5`, page-in distance `FarM`.

Known limits (each has a `shortcut:` comment in the source):
- One lot at a time: P1 holds one page (`sStage`, `sBefore`, `sKept` are single). Many lots need P1 state per lot.
- The page is not yet save data. Interim: the save is refused once, the lot pages in, the next save passes. docs/071
  wants the page kept as save data (manifest like born lots); not built.
- Lot size is its object count; every lot starts with idle time 0.
- `TilePageCore.Entering` takes a route as a straight line (sampled).
- The tile census holds only tiles with a Sim or a lot; empty terrain tiles join when layer 3 has actuators.
- Inferred, for the game jobs to prove: the P1 poll task also runs while the game is paused (the page-in after a
  refused save depends on it); a new `out` right after `AbandonWritten` is accepted by the native half.

## Round 2 (same day, same branch)

| # | Commit | What | Switch | Offline check |
|---|---|---|---|---|
| 8 | `bf01e58` | docs/071 claim 1 checked against docs/070: `docs/data/tile-pageout-layers.json` (one row per holder kind), `tools/tile-layers-check.ts`. Result: 26 kinds go with a layer, 18 hold no tile content, **7 gaps** (sea, ponds, pond nodes, water grid keys; road elements / bridges / stickers / rail; rail bodies; lots across a tile edge) | - | `node tools/tile-layers-check.ts`: PASS (51 rows, 0 errors, 7 gaps); `--self-check` 10 |
| 9 | `5d6bad0` | Street cloud census (docs/071 claim 2): off-lot objects per tile every 5 min, line `atlas:tile street` | `[Stream] TilePageOut=0` (same switch) | tilepage 81 checks, 46/46 mutants |

### The save gate `p1-dropped` and who can meet it

- **No-op unless `[PagedLots] Probe=1`** [verified in source]: with `Probe` not 1 `pagedlots.cpp` returns before it
  registers any internal call ("Off: one log line, nothing registered, nothing called"), so `AtlasNative.Has(kP1)` is
  false, `PollTask.Start` returns before `PagedLots.HookSave`, and the gate is never registered. The SaveBracket swap is
  not made for it either.
- **12-10 release flow:** `docs/release/atlas-4096-rc1.md` runs "every other switch 0", so `Probe=0`: not affected. No
  queue named release, slide or 4096 in the scanned s3 checkout sets `PagedLots.Probe=1`.
- **s3 queue scan** (s3 checkout at `afda8177`, `tools/harness/repros.json`, 1238 repros, 15 with P1 commands; a save,
  travel step between `drop` and the next `in` / `loadA` / `run` counts): **one repro meets the gate,
  `atlas-rings-fog-sv`**, used by queues `atlas-rings-fog-1126` and `atlas-rings-fog-1126-m1126c`:
  - step 23 `save_game Repro-atlas-rings-paged-1126` expects "save with a paged lot and no block: allowed
    (`atlas:saveguard allow ... paged=1`)". It is now refused by `p1-dropped` (order 8, before rings' order 10), and its
    `until save_in_progress=false` waits on EA's dialog. That saved file held the lot empty.
  - step 25 `save_game Repro-atlas-rings-refused-1126` expects the refusal from `harness-test`; `p1-dropped` refuses
    first, so the refusing gate in the log differs.
  - Fix on the s3 side (not done here): page the lot in before step 23 and test the paged-lot save guard on a born
    lot, or expect `p1: save-refused kind=save` at step 23. Worktree queues newer than that checkout were not scanned.

## Open items

Size: S under 2 h, M 2-8 h, L more. "job" = needs a game run.

### docs/071 layered tile page-out

| Id | What | Size | Status |
|---|---|---|---|
| 071-1 | Save data-loss fix (order of work 1) | S | **built** (#1); job 1. Owner question 1 |
| 071-2a | Re-cloud rules | S | **built** (#2) |
| 071-2b | Re-cloud hook, round trip | M | **built** (#4), one lot at a time; jobs 2-7 |
| 071-2c | P1 page state per lot, so several lots can be out | M | open |
| 071-2d | Re-clouded page as save data (manifest, retention, missing page), save without page-in | M-L | open; owner question 2 |
| 071-3 | Far-Sim layer (Sims to far-Sim state) | - | not this lane (sims3-modernization FX). The core takes `farSim`; game half passes false (interim rule) |
| 071-4a | Tile rules | S | **built** (#3) |
| 071-4b | Tile census hook | S | **built** (#5); job 8 |
| 071-4c | Layer 3 actuators: fog cover, effects, street cloud, route graph (docs/064), lot shells, terrain tables (docs/044) | L each | open. `TilePage.kActuators = 0`, so every tile reports `blocked` after its lots |
| 071-4d | Street cloud census: off-lot world objects per tile, counted and measured | S + job | open (docs/071 claim 2) |
| 071-4e | Check the three layers against docs/070, kind by kind | S | open (docs/071 claim 1) |
| 071-4f | Tile-driven re-cloud (an inactive tile's `lots-to-cloud` step feeds Recloud) | S | open, waits for 071-2c |

### docs/050 predictive staged streaming

| Id | What | Size | Status |
|---|---|---|---|
| G-640 | Predictor hit rate in real play | M + 6 jobs | open. No track recorder exists (needs a file-writing internal call); M-1 ran on synthetic tracks only |
| G-641 | `AsyncLoader` request from a non-sim thread | S | open, NICE; not needed by the build (docs/050 §12.1) |
| G-642 | Queued interaction targets readable | - | closed by PS-0 (docs/050 §12.1); register row marked |
| G-643 | Byte-parse share of the script stream read | job | open (M-2) |
| G-644 | Per-object init cost tail | job | open (M-2) |
| G-645 | R-9 strip build cost per strip | S + job | open; R-9 is live in the slide lane now (M-4) |
| G-646 | LR-3 routing tile enter cost | S + job | open (M-4) |
| G-647 | Region lot shell `Lot_Load` cost | S | open (PS-0 static read, M-4) |
| G-648 | Slot parenting | - | closed for the design (docs/050 §12.1); open only for "decor later" |
| 050-a | Tick sampling for the frame-target gate (§12.4) | S | **built** (#6); job 9 |
| 050-b | Demotion actuator for the retention policy (§12.4, §13.5) | M | **built** as re-cloud's memory trigger (#4); job 6 |
| 050-c | Atomic steps through `Budget.TryAtomic` (R-9 strip, LR-3 enter) | S | open; the callers are in the slide and long-route lanes. Owner question 5 |
| 050-d | LR-4 hops for out-of-window goals in the ETA feed (PS-2) | S-M | open; long-route lane |
| 050-e | PS-7 native pre-decode W2a | M | parked until M-2 |

### Loader A

Nothing built here. Open as in docs/030: game jobs G-038, G-040, G-041, G-042, G-044, G-156, G-157, G-158, G-161, G-166;
static reads G-039, G-043, G-045, G-167, G-335..G-338, G-341, G-342, G-345..G-350 (30-60 min each); builds G-159 (own
create loop A1 / A2, M), G-168 (store `Prepare` / `Fetch`, S), G-334 (W1 buffer feed, S), G-344; build B only G-162..G-164.

### Born-paged

| Id | What | Size | Status |
|---|---|---|---|
| G-631 | Manifest for a save with 0 empty born lots | job | fixed offline 11-27; game proof open |
| G-634 | Travel save gates | S + job | trips gated 11-27. Open: forced return trips and Edit Town's other-town switch. Owner question 3 |
| G-638 | World quit during `PageAll` | job | fixed offline 11-27, no self-check (game types only); game job open |

## Game jobs (not run; baseline: s3 current build + Apex bridge, Bin state `apex`)

All need `[PagedLots] Probe=1` and mods/atlas. Pass lines are atlas.log formats in this build's `log-formats.json`.

| Job | Arms | Steps | Pass |
|---|---|---|---|
| 1 `p1-dropped-save` | Probe=1 | `out auto`, `drop`, save, `loadA`, save, reload | `p1: save gate p1-dropped registered`; first save `p1: save-refused kind=save`, save file time unchanged; second save passes; lot census equal after reload |
| 2 `recloud-roundtrip` | Recloud=1 | `recloud auto`, wait for `atlas:recloud out`, `recloud in` | `atlas:recloud roundtrip lot=0x.. PASS why=test`; `recloud status` roundtrips=1, failed=0 |
| 3 `recloud-approach` | Recloud=1 | `recloud <far lot>`; camera to the lot; again, then a household Sim sent to it | `roundtrip .. PASS why=camera-approach`, then `why=household-approach` before the Sim is inside FarM of the lot; the Sim's route and queue unchanged |
| 4 `recloud-save` | Recloud=1 | lot out, save (also once while paused), wait, save, reload | one `save-refused`, notice shown, `roundtrip .. PASS why=save-wanted` within seconds, second save passes, census equal after reload |
| 5 `recloud-far` | Recloud=1 RecloudFarM=600 | 10 min play with a household trip across town | outs >= 1, every out followed by a roundtrip PASS, no `off for the session`, no `gave-up` |
| 6 `recloud-memory` | Recloud=1 Retain=1 TriggerMB=3000 ResumeMB=3500 | load, wait | `atlas:recloud memory pressure`, then `atlas:recloud out .. why=memory` |
| 7 `recloud-drop-refused` | Recloud=1 | a Sim sent onto the lot between `out` and `drop` (harness timing) | `p1: written page of lot .. abandoned`, a later `recloud auto` passes |
| 8 `tile-census` | TilePageOut=1 on AtlasSlide4096 (docs/067) | load, 2 min play, one slide | `atlas:tile script on`, `atlas:tile census tiles=N` with household-in >= 1 and unknown-scope 0; `plan .. next=lots-to-cloud` only for tiles with no Sim; counts match `tools/lot-census.ts` per tile |
| 9 `tick-gate` | Predict=1 BornPaged=1, TickGateMs=0 vs 40, same run (`--ab`) | dense drive | `atlas:stream tick-gate hold` under load on the 40 arm; fewer speculative starts in slow stretches; household waits not worse |
| 10 off arm | defaults + Probe=1 | load, play, save | of the new lines only `atlas:stream layers Recloud=0 RecloudFarM=0 TilePageOut=0 TileM=512 TickGateMs=0` and the gate's registered line |

## Gates on this branch (last line each)

- native `native\atlas\build.cmd` (/W4 /WX): `built ...\atlas.asi (page core 0x8185382E, ...)`
- managed `node tools/build-mod.ts` (S3M_ROOT set): `built ...\atlas.package`
- self-tests: all 20 `tools/selftest/*/run.ts` PASS, `readable`, `terrainopt` and the 7 `native/atlas/test-*` PASS;
  asi exports `AtlasSelfCheck` 32, `AtlasBornSelfCheck` 31, `AtlasSelfCheckRings` PASS. `AtlasRebaseSelfCheck` not run
  (no rebase source touched).
- `node tools/icall-guard-check.ts`: `icall-guard: PASS (every internal call guarded)`
- `node tools/selfcheck-standdown-check.ts`: `PASS (10 sites, 0 bad)`
- `node tools/log-formats.ts diff ref:origin/main root:.`: 23 formats added, none removed or changed;
  `queue rules: 2080 required extraAsi log rules scanned, 0 break with the new formats`

## Owner questions

1. docs/071 names a "save data-loss fix" as order of work 1 without saying where. Taken here as the P1 hole (a save
   while a lot is dropped wrote it empty) and gated. Is that the fix meant, or is there another one in
   sims3-modernization?
2. Re-clouded pages as save data: the interim (refuse the save once, page in, save again) keeps the `.sims3` whole. Is
   that enough for the first round-trip gate, or must the page become save data first?
3. G-634: a forced return trip cannot be refused. Drain (finish page-ins before the trip) or accept and log?
4. docs/071 does not size a tile. `TileM` defaults to 512 (rings `SquareM`); 64 m pixels (docs/066) is one ini change.
5. `Budget.TryAtomic` for the R-9 strip build crosses the slide lane: who wires it?
