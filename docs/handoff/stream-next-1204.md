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
- One lot at a time by default (`RecloudMax=1`). Above 1 the dropped cycle is parked (round 2, #10); a parked lot has
  no route-aware mark and no fog of its own, and a second lot goes out only while no rebase can run, because
  `RouteAware`, `Fog` and `Rebase` read the current cycle only. lot+0xBA of a lot that is not the last page-out is not
  put back after its page-in (EA rebuilds that imposter). The native page notes hold 16 lots.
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
| 10 | `93b3161` | P1 several lots out: `PagedLots.Park` / `Resume` (a dropped cycle set aside and brought back), native page notes and `PageOk(lot)` making that page the last page again (P1 version 4, no new internal call), re-cloud keeps a list and pages one lot in per second, household reason first; the save gate refuses while any lot is parked | `[Stream] RecloudMax=1` (1..16) | pageset 50 checks 6/6, recloud 81 checks 53/53, asi `AtlasSelfCheck` 36 |
| 11 | `43258c9` | M-1 track recorder (G-640): `PredictCore.Recorder`, lines `atlas:track`, `atlas:track-lot`, `atlas:track-gone`; reader `Replay.cs ParseLog`, `node tools/predict-replay.ts --log atlas.log [--dump dir]` | `[Stream] Record=0` (tests only, needs `Predict=1`) | predict 78 checks 20/20 mutants; `predict-replay.ts --check` round trip of all four scenarios |
| 12 | `30381af` | `PagedLots.IsDropped(lot)`, `DroppedLots()`, `OutDropPark(lot)` for callers that page several lots | - | builds, icall-guard |
| 13 | `0e175cc` | `PageSaveCore.cs`: rules of pages as save data (which lot may stay out over a save, manifest page reference, load decision, gate). **Not wired** | - | pagesave 54 checks, 36/36 mutants |

### Slide lane blockers (coordinator, 2026-12-04): status

The slide lane's top 12-10 risk: one visited lot in the leaving strip holds the window, because P1 held one page, the
page is session data and `p1-dropped` refuses saves.

| # | Blocker | Status |
|---|---|---|
| 1 | P1 page state per lot | **built** (#10, #12), not run. `Rebase.cs` is not changed here; two call sites need one line each: the leaving-strip loop's `PagedLots.DroppedLot() == lot.LotId` becomes `PagedLots.IsDropped(lot.LotId)`, and `leaving-strip-lots-over-pager` (refusal at more than one ordinary lot) becomes a loop over `PagedLots.OutDropPark(id)`. `PageInEntered` reads one dropped lot; `DroppedLots()` lists all. Needs atlas.asi with P1 version 4 (`p1=4` in the start line); on an older asi `Park` returns false and the old one-page behaviour stays |
| 2 | Pages kept as save data | **rules only** (#13). Hooks not built: see docs/071 "Pages as save data: what it takes". Round 3 goes around it for clean lots (re-born) |
| 3 | Load as a born shell from that page | from the page: **not built**. From the world file: **built** for clean born-marked lots (round 3, #16), not run |
| 4 | Relax the gate | **built for clean born-marked lots only** (round 3, #17), not run; every other lot refuses as before. The full rule (`PageSaveCore.SaveRefused`) waits for 2 |

Why 2-4 stopped at the rules: three things found in the code need a decision or a static read first (docs/071):
kept inventory contents are outside the page and nothing a save writes holds them; the world-file rebuild has vanilla
numbers only for born-marked lots; and born's page-in on a lot that was loaded once is not read. A blind hook here
could lose lot contents in a save, which the gate exists to prevent.

Not built this round, moved behind the above by the coordinator: the G-634 return-trip drain (design: a
`SaveBracket.RegisterDrain(gate, handler)` asked once before an unrefusable travel save, behind a default-off key;
drains for `p1-dropped` = page every lot in, for `born` = hurry loader A and wait for the page-in in flight) and the
loader A rows.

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

## Round 3: re-born (same day, same branch)

**Decision (ours, delegated by the user on 2026-12-04; the owner may change it).** Lot pages are not save data yet. A
lot that the cloud or the slide drops can come back only re-born: rebuilt from the world file, its live state lost.
Allowed only when the lot is born-marked (its world-file numbers exist) and no household-scope Sim touched it since
load (unknown scope counts as household): on the lot, buy or build mode there, a household object or inventory move,
an interaction with an object on it, a purchase or real-estate action. Any other lot is dirty and keeps the strict
behaviour (the save gate refuses, the slide holds the window). NPC-only changes are lost on re-born, accepted and
counted. Pages as save data with inventory contents stay future work. Full text and tags: docs/071 "Re-born".

| # | Commit | What | Switch | Offline check |
|---|---|---|---|---|
| 15 | `d643667` | Dirty record: `ReBornCore.cs` (touch bits per lot, household scope, a touch with no lot named dirties every lot), hooks in `ReBorn.cs` (poll once a second, `LotManager.EnteringBuildBuyMode`, bought-object and inventory events). Session data, nothing saved | `[Stream] ReBorn=0` (`StreamCfg(17)`; 0 = nothing tracked) | reborn 22 checks, 13/13 mutants |
| 16 | `e904cab` | Re-born path: `ReBornCore.May`, native `BornMark` op 5 (`BornAgain`, P1 version 5), `ReBorn.May(lot)` / `ReBorn.Do(lot, why)`, `PagedLots.GiveUp` (cycle dropped, kept contents destroyed, rings and store told), probe command `reborn <lot\|status>`. The docs/071 point 3 read (`0xAB5130` reads no lot flag) | same; 1 = also needs the lot built from the world file this session, 2 = this session's touches only | reborn 43 checks 25/25; born asi self-check 35 |
| 17 | `a69208e` | Save gate `p1-dropped` relaxed for clean dropped lots only: they are handed to born before the gate judges, so the save writes them as world-file state (born's manifest). Dirty lots refuse as before | same | reborn 51 checks 29/29; pageset 50, 6/6 |
| 18 | `3fc86f8` | Counters `reBorn`, `reBornRefusedDirty`, `reBornRefusedOther`, `npcStateLost` in the `atlas:reborn` lines and `reborn status` | same | reborn 58 checks 35/35 |

What changed against the decision as given: `ReBorn=1` adds "history known" (the lot's objects came from the world
file in this session). The record is session data, so without it a lot loaded from a save looks clean even when the
household changed it in an earlier play session, and a re-born would lose that for good. `ReBorn=2` is the decision
as written. Owner question 10.

### Slide wiring (for the slide lane; `Rebase.cs` is not changed here)

The two call sites of round 2, plus one call. All three are script calls, sim thread.

```csharp
// 1. leaving-strip loop; was: PagedLots.DroppedLot() == lot.LotId
PagedLots.IsDropped(lot.LotId)

// 2. where more than one ordinary lot refused with leaving-strip-lots-over-pager: page each lot out, then hand it to
//    born when it may. A refused step keeps today's refusal for that lot.
string r = PagedLots.OutDropPark(lot.LotId);
if (r.StartsWith("p1: RESULT PASS")) ReBorn.Do(lot.LotId, "slide");

// 3. the window is held only by a lot that stayed P1's (dirty, not born-marked, history unknown, switch off)
bool holds = PagedLots.IsDropped(lot.LotId);   // false once the lot is re-born
```

- `ReBorn.Do` returns true when the lot is now an empty born lot. Natively that is `AtlasLotBornEmpty(id)`, which
  `EaR9Shell` (`rebase-strip.inl`) already counts as a shell; it is no longer `AtlasLotPaged`, and the save gate does
  not see it.
- To know before paging whether a lot will hold the window: `ReBorn.May(lot.LotId) == ReBornCore.kMay`. `May` also
  answers for a lot that is still full.
- With `ReBorn=0`, or an atlas.asi older than P1 version 5, `Do` returns false and nothing changes.
- Born pages a re-born lot in again on approach (`Born.Tick`); `Rebase.Busy` already stops that during a rebase.

### Known limits of round 3

- Born knows the world file only when a lot was skipped at this load or the save's manifest listed one. A session
  without either never re-borns (`born refused the lot (-3)`).
- Any time in Edit Town makes every lot dirty for the session. A check that throws does the same.
- Sims are polled once a second. The inventory events' sender was not found in the decompiled code, so that hook is
  inferred; job 21 reads how many lots it marks.
- Kept contents are destroyed with `GameObject.Destroy` after the page-out detached them from their inventory:
  inferred to work, job 19.
- A re-born lot's P1 page file stays on disk until `clean`.
- `reBornRefusedDirty` counts asks, not lots.

## Open items

Size: S under 2 h, M 2-8 h, L more. "job" = needs a game run.

### docs/071 layered tile page-out

| Id | What | Size | Status |
|---|---|---|---|
| 071-1 | Save data-loss fix (order of work 1) | S | **built** (#1); job 1. Owner question 1 |
| 071-2a | Re-cloud rules | S | **built** (#2) |
| 071-2b | Re-cloud hook, round trip | M | **built** (#4), one lot at a time; jobs 2-7 |
| 071-2c | P1 page state per lot, so several lots can be out | M | **built** (#10, #12); jobs 11, 14. Open: `RouteAware`, `Fog`, `Rebase` reading `IsDropped` (S each, two of them other lanes) |
| 071-2d | Re-clouded page as save data (manifest, retention, missing page), save without page-in | L | rules **built** (#13); hooks open: manifest line beside born's (M), load into a parked cycle or a born lot (M), gate behind `[PagedLots] PageSave` (S), kept contents in the page (M-L). Owner questions 2, 6, 7 |
| 071-2e | "Re-born": a clean P1-emptied lot goes back to born's set | S-M | **built** (#15-#18) with a dirty record instead of the census test; jobs 15-22. Open: the two slide call sites (slide lane), the clean record in a sidecar so lots loaded from a save are eligible (M). Owner questions 9-12 |
| 071-3 | Far-Sim layer (Sims to far-Sim state) | - | not this lane (sims3-modernization FX). The core takes `farSim`; game half passes false (interim rule) |
| 071-4a | Tile rules | S | **built** (#3) |
| 071-4b | Tile census hook | S | **built** (#5); job 8 |
| 071-4c | Layer 3 actuators: fog cover, effects, street cloud, route graph (docs/064), lot shells, terrain tables (docs/044) | L each | open. `TilePage.kActuators = 0`, so every tile reports `blocked` after its lots |
| 071-4d | Street cloud census: off-lot world objects per tile, counted and measured | S + job | counter **built** (#9); job 8 reads it. Bytes per object not measured |
| 071-4e | Check the three layers against docs/070, kind by kind | S | **done** (#8): 7 gaps. Open: layer 3 kinds for water and roads (owner question 8), census by lot box for lots across a tile edge (S) |
| 071-4f | Tile-driven re-cloud (an inactive tile's `lots-to-cloud` step feeds Recloud) | S | open, waits for 071-2c |

### docs/050 predictive staged streaming

| Id | What | Size | Status |
|---|---|---|---|
| G-640 | Predictor hit rate in real play | 6 jobs | recorder **built** (#11), log only, no new internal call; job 12 records, `predict-replay.ts --log` replays. Lot rows carry a fixed 0.5 s loader time until M-2 |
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
| G-634 | Travel save gates | S + job | trips gated 11-27. Open: forced return trips and Edit Town's other-town switch. Drain option designed (see "Slide lane blockers"), not built. Owner question 3 |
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
| 10 off arm | defaults + Probe=1 | load, play, save | of the new lines only `atlas:stream layers Recloud=0 RecloudFarM=0 RecloudMax=1 TilePageOut=0 TileM=512 TickGateMs=0 Record=0 ReBorn=0` and the gate's registered line; start line `p1=5` |
| 11 `recloud-max` | Recloud=1 RecloudMax=3, `[Rebase]` off | `recloud auto` three times, `recloud status`, camera to the second lot, then `recloud in` | three `atlas:recloud out` with out=1..3, `p1: cycle of lot .. parked`; the camera's lot comes back first (`p1 page: lot .. made the last page again`, `p1: cycle .. resumed`, `roundtrip .. PASS why=camera-approach`); then the other two PASS; a save in between is refused once and all three page in |
| 12 `track-record` | Predict=1 BornPaged=1 Record=1 | 5 min play with a drive and a camera pan | `atlas:track start`, `atlas:track` rows, `atlas:track-lot` rows, `atlas:track end rows=N capped=0`; `node tools/predict-replay.ts --log atlas.log --dump out` prints both policies |
| 13 `street-census` | TilePageOut=1 | load, wait | `atlas:tile street objects=N tiles=M largest-tile=K` with N above 0 and classes that are street objects (lamps, trees, spawners), no lot furniture |
| 14 `strip-two-lots` (slide lane, after its two-line change) | Rebase on, Probe=1 | a slide whose leaving strip holds two ordinary lots | expected: no `leaving-strip-lots-over-pager`, and both lots counted as paged shells on the next ask (`hub: R-9 leaving strip: ... paged shells 2`) |
| 15 `reborn-off` | defaults + Probe=1 | load, `out auto`, `drop`, save | `atlas:stream layers ... Record=0 ReBorn=0`, start line `p1=5`, no `atlas:reborn` line; the save is refused as in job 1 |
| 16 `reborn-save` | Probe=1 BornPaged=1 Recloud=1 ReBorn=1, a new game from a world file with a born skip list | `recloud <born-marked lot the household was never on>`, wait for `atlas:recloud out`, save, reload, camera to the lot | `atlas:born reborn lot=..`, `atlas:reborn done lot=.. for=save`, no `p1: save-refused`, `atlas:born after-save .. lots=` one more; after the reload `atlas:born manifest-read` holds the lot and `atlas:born pagein lot=.. rc=0 .. census=equal` |
| 17 `reborn-dirty` | as 16 | `born visit <lot>`, the Sim leaves, `recloud <lot>`, save, wait, save | `atlas:reborn refused lot=.. for=save: dirty (sim-on-lot..)`, `p1: save-refused kind=save`, `roundtrip .. PASS why=save-wanted`, second save passes, census equal (state kept) |
| 18 `reborn-history` | ReBorn=1, then ReBorn=2, a save load | `reborn <a born-marked lot loaded full from the save>` | ReBorn=1: `REFUSED .. may=history-unknown`; ReBorn=2: `PASS .. may=may` |
| 19 `reborn-kept` | as 16 | re-born a lot with a fridge and a bookshelf (`p1 drop: kept live K of K`) | `kept contents destroyed K of K`, no script error file, after the page-in `census=equal`, each inventory filled once |
| 20 `reborn-npc` | as 16 | an NPC leaves dishes on the lot, `recloud`, save | `npc-state=lost`, `npcStateLost=1`; after the page-in the lot is vanilla |
| 21 `reborn-dirty-rate` | ReBorn=1 | 10 min play with a trip to two lots, `reborn status` | `dirty-lots=` about the lots the household was on plus home, `every-lot=clean`; no `atlas:reborn every-lot-dirty` |
| 22 `strip-reborn` (slide lane, after its wiring) | Rebase on, ReBorn=1 | a slide whose leaving strip holds one clean and one visited born-marked lot | `atlas:reborn done .. for=slide` for the clean lot, the window is held for the visited one only |

## Gates on this branch (last line each)

- native `native\atlas\build.cmd` (/W4 /WX): `built ...\atlas.asi (page core 0x8185382E, ...)`
- managed `node tools/build-mod.ts` (S3M_ROOT set): `built ...\atlas.package`
- self-tests (after round 3): all 22 `tools/selftest/*/run.ts` PASS (new: `reborn`, 58 checks, 35/35 mutants),
  `readable`, `terrainopt` (96/96 quick) and the 7 `native/atlas/test-*` PASS (`test-longroute` needs `S3M_ROOT`); asi
  exports `AtlasSelfCheck` 36, `AtlasBornSelfCheck` 35, `AtlasSelfCheckRings`, `AtlasLoaderASelfCheck` exit 0;
  `predict-replay.ts --check` PASS; `tile-layers-check.ts` PASS (51 rows, 7 gaps). `AtlasRebaseSelfCheck` not run (no
  rebase source touched).
- `node tools/icall-guard-check.ts`: `icall-guard: PASS (every internal call guarded)`
- `node tools/selfcheck-standdown-check.ts`: `PASS (10 sites, 0 bad)`
- `node tools/log-formats.ts diff ref:c282d1a root:.` (the merge base; origin/main has moved on): `+41 added, -0
  removed, ~0 changed`; `queue rules: 2080 required extraAsi log rules scanned, 0 break with the new formats`.
  Against the round 2 tip `b9117dc`: +7 added, ~2 changed (`atlas:stream layers` gains `ReBorn=`; `p1: save-refused`
  keeps its text).
- The start line's P1 integer is now `p1=5` (round 2: 4). Queues pin it per build (the scanned checkout has 3 files on
  `p1=3`, 724 rules on `p1=2`): a queue staged for this build pins 5.

## Owner questions

1. docs/071 names a "save data-loss fix" as order of work 1 without saying where. Taken here as the P1 hole (a save
   while a lot is dropped wrote it empty) and gated. Is that the fix meant, or is there another one in
   sims3-modernization?
2. Re-clouded pages as save data: the interim (refuse the save once, page in, save again) keeps the `.sims3` whole. Is
   that enough for the first round-trip gate, or must the page become save data first?
3. G-634: a forced return trip cannot be refused. Drain (finish page-ins before the trip) or accept and log?
4. docs/071 does not size a tile. `TileM` defaults to 512 (rings `SquareM`); 64 m pixels (docs/066) is one ini change.
5. `Budget.TryAtomic` for the R-9 strip build crosses the slide lane: who wires it?
6. Slide blocker 2-4: is "re-born" acceptable as the first step (a visited lot with the vanilla census goes back to
   born's set and is rebuilt from the world file, so its state changes since load are lost), or must the page keep the
   state from the start?
7. Kept inventory contents: put them into the page (option A of `p1-inventory-page-set-1204.md`), or keep the rule
   "a lot with kept contents comes back before a save"? The rule excludes most furnished lots.
8. docs/071 layer 3 has no kind for water (sea tiles, ponds, pond nodes, water grid keys) or for road elements
   (roads, bridges, stickers, rail). Add "water" and "roads" to the list?
9. Re-born (round 3) is built under a decision the user delegated to us, recorded in docs/071 "Re-born". It answers
   question 6 with "re-born first, only for clean born-marked lots". Keep, change the list of touches, or wait for
   pages as save data?
10. `ReBorn=1` is stricter than that decision: a lot loaded from a save never re-borns, because the dirty record
    starts empty at each load and cannot see what the household did in an earlier play session. Keep it (and keep the
    clean record in a sidecar next to born's manifest so such lots become eligible, size M), or take `ReBorn=2`?
11. Any time in Edit Town makes every lot dirty for the session. Enough, or read which lot Edit Town edits?
12. A re-born destroys the kept inventory contents of the lot (the world file rebuilds them). Accepted as part of
    "NPC state is lost"?
