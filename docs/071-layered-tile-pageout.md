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

## Build (2026-12-04, branch `feature/stream-next-1204`, not run)

Handoff with the open list and the game jobs: `docs/handoff/stream-next-1204.md`. Every switch is off by default.

- **Save data-loss fix (order 1):** a save or trip start is refused while a P1 lot is dropped (SaveBracket gate
  `p1-dropped`); before, EA wrote the lot empty. Rule `PageSetCore.SaveRefused`.
- **Re-cloud on demand (order 2):** rules in `RecloudCore.cs` (never-list, triggers, order, page-in rule, session
  latch), hook `Recloud.cs` over P1's own out / drop / loadA / verify, `[Stream] Recloud=0`, `RecloudFarM=0`,
  `RecloudMax=1` (lots out at once, see "Several lots out"). The page is not yet save data: a refused save pages the
  lots in, the next save passes.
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

Self-checks: `node tools/selftest/pageset/run.ts` (50 checks, 6 mutants), `recloud/run.ts` (81, 53),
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
3. **Born path on a lot that was loaded once** [not read]. Born's page-in runs EA's transform fix-up `0xAB5130` after the
   load, on a lot whose first load was skipped. Whether a lot that was loaded and then emptied by P1 can take that path
   again depends on lot flags that are not read (docs/030 G-346).
4. **Frame of a page** [inferred, docs/007 finding 8]. Page records hold world-absolute transforms, so a page written
   before a slide loads in the old frame unless the page shift sidecar is applied.
5. **Session state** [verified]. The native page notes and the script's parked cycles live in memory. A load must
   rebuild both from the manifest.

Order proposed: (a) the manifest line written and read next to born's manifest (same ledger and retention), (b) a load
that turns a matching page into a parked cycle and everything else into a born lot, (c) the gate on
`PageSaveCore.SaveRefused` behind `[PagedLots] PageSave=0`, (d) kept contents in the page. A cheaper first step for
the slide lane, if losing a visited lot's state changes is acceptable: hand a P1-emptied lot whose census equals the
vanilla one back to born's set ("re-born"), so born's own, already built save path covers it; it needs point 3 read
first.
