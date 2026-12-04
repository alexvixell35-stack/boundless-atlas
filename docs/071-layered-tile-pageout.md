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
  latch), hook `Recloud.cs` over P1's own out / drop / loadA / verify, `[Stream] Recloud=0`, `RecloudFarM=0`. One lot
  at a time, because P1 holds one page. The page is not yet save data: a refused save pages the lot in, the next
  save passes.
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

Self-checks: `node tools/selftest/pageset/run.ts` (45 checks, 4 mutants), `recloud/run.ts` (67, 44),
`tilepage/run.ts` (77, 42).
