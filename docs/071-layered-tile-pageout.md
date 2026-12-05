# 071. Layered tile page-out (2026-12-04)

Status: **design, inferred. First build 2026-12-04 (see Build): rules, re-cloud hook, tile census; offline self-checks
only, not run.** Decided by Rodney 2026-12-04.

## Idea

Pages out a tile in three layers, so the tile layer only handles what the two layers below it cannot. Page-in runs in reverse: tile first, then lots, then Sims.

1. **Sims to far-Sim state.** Every Sim in the tile is de-instantiated. No routes, interactions or script references stay in the tile.
2. **Lots to cloud.** Each lot is paged out under fog ("re-cloud on demand", see below). Only the lot shell stays.
3. **Tile.** Pages out only world-level holders:
   - terrain tables (docs/044)
   - the road and sidewalk route graph (docs/064)
   - off-lot world objects (lamps, trees, fishing spots, spawners). Clouding does not cover these, so they need their own holder handling: a "street cloud"
   - effects
   - lot shells in the world-lot tree
   - fog

A tile pages out only when it is inactive: no Sims, no uncloudable lots.

## Why

Most holder kinds, and most of the risk (docs/070), sit in lot objects and Sims. Clouding and far-Sim are built and tested on ordinary worlds in sims3-modernization, with wide player testing. Atlas then needs its own code only for terrain, off-lot objects and lot shells. Each layer keeps its own self-check and live proof line.

## Rules

- **Household and selected Sims:** a household or selected Sim in the tile, or entering it, keeps the tile active. A Sim of unknown scope counts as household.
- **Never re-cloud** household lots, the active lot, lots near household or selected Sims, lots with Sims, objects in use or open interactions.
- A re-clouded lot keeps its current state, not the world file, so its page file is save data. Nothing goes inside the `.sims3` file.
- No refusal stopgaps: every holder kind gets handled (docs/070).

## Re-cloud on demand

Clouded load also works in reverse: a loaded lot can be paged back out under fog (memory tight, household far away, or a test asks), and pages in again on approach like a born-clouded lot. It reuses the P1 page-out code (docs/007, docs/020, docs/023), not a second copy. It ships behind a default-off switch until the round trip (re-cloud, page in, census equal) and save/reload both pass.

## Order of work

1. Save data-loss fix.
2. Re-cloud on demand.
3. Far-Sim (FX).
4. Layered tile page-out.

**Interim rule:** until far-Sim lands, only tiles with no Sims page out.

## Claims

- Inferred: the three layers cover all holder kinds of docs/070 except the world-level ones listed in layer 3. Check against docs/070 before building.
  **Checked 2026-12-04 (static, inferred from the docs/070 table): not quite.** Of the 51 kinds, 26 go with a layer,
  18 hold no content of a tile (a stored position stays valid when its tile pages out), and **7 are gaps** (one of
  them, locomotion bodies, partly covered): sea tiles,
  ponds, pond nodes and the water grid keys (proposed layer 3 kind "water"), road elements, bridges, stickers and rail
  (proposed kind "roads"; the list has only the route graph), and lots or objects across a tile edge (the census
  charges a lot to one tile). Rows: `docs/data/tile-pageout-layers.json`; `node tools/tile-layers-check.ts` fails on a
  holder kind without a row, `--strict` fails on a gap.
- Inferred: off-lot world objects need a street cloud. Not yet counted or measured.
  **Counter built 2026-12-04, not run:** with `[Stream] TilePageOut=1` the tile census counts every object on the world
  lot that is not a Sim, per tile, every 5 min: `atlas:tile street objects=N tiles=M largest-tile=K scan-ms=.. classes=..
  top=Class:n,...`. That the world lot's object query returns exactly the off-lot objects is inferred; bytes per
  object are not measured.
  **First game run 2026-12-04 (Sunset Valley, s3 queue `atlas-all-1204-local`): `objects=0` on all 7 scans
  [verified].** The scan asked `Queries.GetObjects<T>(lot)`, which asks the game by lot id and answers nothing for the
  world lot; the world lot's own `GetObjects<T>()` is an override with another source [verified in our installed
  copy]. Fixed: the scan calls the lot's own method, as `MultiWindow.BuildMap` already did, and an empty list is
  checked against every object's own lot (`atlas:tile street self-check FAIL`). That the count is now right is
  inferred until the next run.

## Build (2026-12-04, branch `feature/stream-next-1204`, not run)

Handoff with the open list and the game jobs: `docs/handoff/stream-next-1204.md`. Every switch is off by default.

- **Save data-loss fix (order 1):** a save or trip start is refused while a P1 lot is dropped (SaveBracket gate
  `p1-dropped`); before, EA wrote the lot empty. Rule `PageSetCore.SaveRefused`.
- **Re-cloud on demand (order 2):** rules in `RecloudCore.cs` (never-list, triggers, order, page-in rule, session
  latch), hook `Recloud.cs` over P1's own out / drop / loadA / verify, `[Stream] Recloud=0`, `RecloudFarM=0`,
  `RecloudMax=1` (lots out at once, see "Several lots out"). The page is not yet save data: a refused save pages the
  lots in, the next save passes. The pick (rule version 2, 2026-12-05): a scan asks P1's own refusal for the best 16
  lots (64 for the `recloud` test command) with one walk of the household's references, the first lot P1 allows goes
  out, and a refused lot waits 1, 2, 4 .. 32 min. Version 1 asked one lot per scan with a flat 60 s wait and a scan
  every 30 s, so the two best lots took every scan (Sunset Valley: 17 scans, 5 lots asked, no lot out).
- **Far-Sim (order 3):** not built here. `TilePageCore.Active` takes it as a flag; the game half passes false, which
  is the interim rule.
- **Tile (order 4):** rules in `TilePageCore.cs`, census hook `TilePage.cs`, `[Stream] TilePageOut=0`, `TileM=512`;
  log only. Layer 3 has no actuator yet, and the core starts layer 3 only when every resident holder kind has one.

Design choices made in the build [design]:

- Holder order out: fog covers, effects, street cloud, route graph, lot shells, terrain tables. In: the reverse, so
  terrain is back first and fog lifts last.
- Page-out distance `FarM x 1.5`, page-in distance `FarM`; a tile starts only after 30 s inactive.
- A tile is `floor(position / TileM)`: no world size, negative coordinates work. Tiles exist where a Sim or a lot is.
- "Entering" = a household, selected or unknown-scope Sim within `FarM` of the tile's box, or its route goal is, or
  the straight line to the goal passes that near.

Self-checks: `node tools/selftest/reborn/run.ts` (58 checks, 35 mutants), `pageset/run.ts` (50 checks, 6 mutants), `recloud/run.ts` (81, 53),
`tilepage/run.ts` (81, 46), `pagesave/run.ts` (54, 36).

### Several lots out (2026-12-04, built, not run)

P1 described one cycle. A dropped cycle can now be parked and resumed (`PagedLots.Park` / `Resume`; the native half
notes each page's header path and `PageOk(lot)` makes that page the last page again; P1 version 4, no new internal
call). `[Stream] RecloudMax=1` (1..16) caps re-cloud's list. For other callers: `PagedLots.IsDropped(lot)`,
`DroppedLots()`, `OutDropPark(lot)`. Limits: a parked lot has no route-aware mark and no fog of its own, and re-cloud
puts a second lot out only while no rebase can run, because `RouteAware`, `Fog` and `Rebase` still read the current
cycle only.

### Pages as save data: what it takes (2026-12-04, rules built, hooks not built)

"A re-clouded lot keeps its current state, so its page file is save data." Today the page is session data: the gate
`p1-dropped` refuses a save while any lot is out, and the lots page in first. The rules for the next step are in
`PageSaveCore.cs` (not wired):

- A lot stays out across a save only when the switch is on, its page is good, **nothing was kept live** for it, it is a
  lot of the world file and its vanilla census is known. Then the page is optional: a load takes the page when it
  matches the manifest's reference (lot, generation, crc, census, game), else rebuilds the lot from the world file.
  A lot that may stay out is never left empty by a load [checked offline].
- The reference is one line of a sidecar manifest (`p1page 1 <lot> <generation> <crc> <count> <census> <header file>`),
  never inside the `.sims3`.

What stands between the rules and a hook, found in the code:

1. **Kept contents** [verified in `PagedLots.Detach` / `Reattach`; that EA's save does not write them is inferred]. The
   page-out keeps the inventory contents and slotted children of paged containers as live objects outside the page and
   hands the same objects back at page-in. Nothing a save writes holds them while the lot is out. So a lot with kept
   contents (most furnished lots: fridges, bookshelves) must come back before a save, or its contents must go into the
   page (option A of `docs/handoff/p1-inventory-page-set-1204.md`).
2. **Vanilla census** [verified, `born.inl`]. The world-file rebuild is born's page-in, which checks the lot against the
   count, class census and worth of the born skip list. Only born-marked lots have those numbers.
3. **Born path on a lot that was loaded once** [read 2026-12-04, see "Re-born"; before: not read]. Born's page-in runs
   EA's transform fix-up `0xAB5130` after the load, on a lot whose first load was skipped. The fix-up reads no lot
   flag, so a lot that was loaded and then emptied by P1 can take that path again.
4. **Frame of a page** [inferred, docs/007 finding 8]. Page records hold world-absolute transforms, so a page written
   before a slide loads in the old frame unless the page shift sidecar is applied.
5. **Session state** [verified]. The native page notes and the script's parked cycles live in memory. A load must
   rebuild both from the manifest.

Order proposed: (a) the manifest line written and read next to born's manifest (same ledger and retention), (b) a load
that turns a matching page into a parked cycle and everything else into a born lot, (c) the gate on
`PageSaveCore.SaveRefused` behind `[PagedLots] PageSave=0`, (d) kept contents in the page. A cheaper first step for
the slide lane, if losing a visited lot's state changes is acceptable: hand a P1-emptied lot whose census equals the
vanilla one back to born's set ("re-born"), so born's own, already built save path covers it; it needs point 3 read
first. **Built 2026-12-04 with a dirty record instead of the census test, see "Re-born".**

### Re-born (2026-12-04, built, not run)

**Decision (ours, delegated by the user on 2026-12-04; the owner may change it).** Lot pages are not save data yet. A
lot that the cloud or the slide drops can come back only **re-born**: rebuilt from the world file, so its live state
is lost. Re-born is allowed only for a lot whose loss is harmless:

- the lot is born-marked (its world-file numbers exist), and
- no Sim of household scope touched it since load. A Sim of unknown scope counts as household. "Touched" is any of:
  a household Sim was on the lot; buy or build mode was used there; an object on it is owned by the household, or was
  moved in or out of a household inventory; a household Sim interacted with an object on it; a household purchase or
  real-estate action involved it.

Any other lot is dirty and keeps the strict behaviour: the save gate refuses and the slide holds the window. NPC-only
changes (dishes, trash, NPC use) are lost on re-born; that is accepted and counted. The full version, pages kept as
save data with inventory contents ("Pages as save data" above), stays future work.

**One rule added in the build, stricter than the decision** [design]: with `ReBorn=1` the lot's objects must also have
come from the world file in this session (the session loaded the world file, or a born page-in built the lot). The
dirty record is session data and starts empty at each load, so a lot loaded from a save can hold what the household
did in an earlier play session (a remodel in Edit Town, an object left there) and still look clean. Unknown counts as
household, so such a lot answers `history-unknown`. `ReBorn=2` is the decision as written: this session's touches
only. To make lots loaded from a save eligible without that risk, the clean record would have to be kept in a sidecar
next to born's manifest; not built (owner question 10 of the handoff).

**Switch** `[Stream] ReBorn=0` (0 off and nothing tracked, 1, 2; `StreamCfg(17)`). Needs `[PagedLots] Probe=1` and
`BornPaged=1`, and atlas.asi with P1 version 5.

**Dirty record** (`ReBornCore.Session`, hooks in `ReBorn.cs`; session data, nothing is saved):

| Touch | Hook | Tag |
|---|---|---|
| A household Sim was on the lot | once a second, every Sim of household scope: `Sim.LotCurrent` | [verified API; inferred that one second misses no visit that leaves state] |
| Buy or build mode was used there | `LotManager.EnteringBuildBuyMode` (EA sets `sActiveBuildBuyLot` and locks the active lot to it before the event), and once a second while a build-buy-like state is up; Edit Town marks **every** lot | [verified, decompiled `LotManager.EnterBuildBuyMode`]; that `ActiveLot` is that lot after `LockActiveLot` is inferred |
| An object owned by the household | not tracked here: P1's `Refusal` walks the household's references at page-out and refuses such a lot, so it is never dropped | [verified in `PagedLots.Refusal`] |
| An object moved in or out of a household inventory | `EventTracker` `kInventoryObjectAdded` / `kInventoryObjectRemoved`: the object's lot at the event and at the next poll; an event without an actor counts as unknown scope | [inferred: the sender was not found in the decompiled code] |
| A household Sim interacted with an object on it | once a second: the lot of the posture container and of every target in the interaction queue | [verified API, the reads of `PagedLots.SimRefers`] |
| A household purchase or real-estate action | once a second: the active lot, the home lot, every lot of the real-estate manager; `kBoughtObject` and `kBoughtObjectInEditTownMode` | [verified API]; the Edit Town sender is verified (`GameObject.SendBoughtEventForEditTownMode`), `kBoughtObject`'s is inferred |

Household scope = a Sim of the active household, the selected Sim, or a Sim whose description or household cannot be
read. A check that throws makes every lot dirty. A mask never loses a bit before the world closes.

**Path.** `ReBorn.Do(lot, why)` on a lot P1 dropped (its current cycle or a parked one):

1. `ReBornCore.May`: switch on, born-marked, mask 0, history known (or `ReBorn=2`).
2. Native `BornMark` op 5 (`born.inl BornAgain`): the lot joins born's set again with its skip-list numbers. Needs
   born paging live, the session's world file known and unchanged (size and time), the lot in that file's skip list,
   a community lot, not the active lot, and empty.
3. `PagedLots.GiveUp`: the cycle is dropped, the page stays on disk until `clean`. The kept contents (inventory
   contents and slotted children the page-out kept live) are destroyed, because the world file rebuilds them. Rings
   and the store are told the lot is no longer P1's, and an imposter rebuild owed from its paged time is dropped.

From there the lot is an ordinary empty born lot: born pages it in from the world file on approach, the slide's R-9
counts it as a shell (`AtlasLotBornEmpty`), and born's manifest lists it at each save.

**Born page-in on a lot that was loaded once** (point 3 above) [verified, capstone on the installed Steam 1.67
`TS3W.exe`, link stamp `0x52DEC247`]: `0xAB5130` calls `0xAB2C50` for the lot's transform (rotation and position),
then walks the lot's object vector `[lot+0x14, lot+0x18)`; for each object that answers the cast `0x935770` and whose
`+0x30` is 0 (read as "no parent" [inferred]) it reads the object's transform (`0x958EE0`), composes it with the lot's and writes it
back (`0x959720`). It reads and writes no lot flag. The born page-in refuses a lot that is not empty (-7), so on a
lot that was loaded once and emptied the vector holds only the objects just loaded, and they are moved once, as at a
first load. The object load itself (`0xC70320`) on an emptied lot is P1's own page-in path. The fix-up only runs when
the load leaves its flag set (record versions up to `0x11`); that comes from the file, not from the lot.

**Save gate.** `p1-dropped` first asks `ReBorn.Do` for every dropped lot (not for the lot loader A is paging in).
A lot that may is handed to born, so the save writes it as world-file state: born's Pre handler lists it in the
manifest, and the next load pages it in from the world file. What is still out is judged by the old rule
(`PageSetCore.SaveRefused`): a dirty lot refuses the save as before.

**Counters** (in `atlas:reborn done`, `refused`, `world-quit` and `reborn status`): `reBorn`; `reBornRefusedDirty`
(one per ask, a save asks every dropped lot); `reBornRefusedOther`; `npcStateLost` = re-born lots whose object count
or class census at page-out differed from the world file's. Equal numbers do not prove that nothing was lost.

**Limits** (each has a `shortcut:` comment or is inferred):

- The world file is known to born only when a lot was skipped at this load or the save's manifest listed one; a
  session without either never re-borns.
- Any time in Edit Town makes every lot dirty for the session.
- Sims are polled once a second.
- Destroying kept contents that were detached from their inventory is inferred to work (`GameObject.Destroy`); a game
  job checks it. With `[PagedLots] Oop=1` the store is told "lot live" as after a page-in [inferred].
- A re-born lot has no imposter rebuild guard while it is empty, like any born lot.

Self-check: `node tools/selftest/reborn/run.ts` (58 checks, 35 mutants: a dirty lot never re-borns, for each touch
kind, in both modes, on the record and at the gate; an unknown-scope Sim makes a lot dirty). Native: born self-check
35 (`BornAgainWhy`).
