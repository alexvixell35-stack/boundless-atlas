# 043. Bare 64 m squares as low-poly stand-ins: worth it? (2026-11-26)

Question (Rodney, 2026-11-26): medium-distance 64 x 64 m squares with no lots (bare terrain) get replaced by
low-poly stand-ins until visited, to cut memory further. Camera-driven both ways: the camera coming near raises a
square to full objects and terrain detail, moving away releases them and drops the square back to low-poly. Decide
with numbers whether it is worth it and what exactly to swap.

Static and offline only. No game run, no Ghidra (a game chain ran until about 07:45 PHT). Sources: an offline census
of three EA world files (`Sunset Valley.world`, `Bridgeport.world`, `IslaParadiso.world` in the s3 `game-copy/worlds/`;
Riverview is not on this machine) written for this pass with the readers of `tools/world-stitch.ts` and
`tools/lot-census.ts` (scratch, not committed; method in §6), Atlas docs 006, 007 §9, 012, 013, 015, 019 §T, 021 §8,
023, 029, 037 §2.2 (branch `research/hard-stops-engine-1126`), 039 §2, 040 (same branch), 041 (branch
`design/far-terrain-standins-1126`). Nothing EA is quoted; object kinds are named in plain words.

Tags: **[verified file]** = read from the world files in this pass; **[verified NNN]** = from that doc, not re-checked;
**[inferred]**; **[open]**.

## 0. Verdict

**Skip it as stated.** A bare square is nearly empty: what it costs in the game process is its share of the
whole-world terrain arrays, which cannot have holes, plus on average under one object.

| Variant | What is swapped | Gain per 2048 m region | Gain at 8192 m (16 regions) | Cost | Call |
|---|---|---|---|---|---|
| (a) terrain swap only | render meshes of bare squares -> low-poly | **0 MB** in process (EA builds terrain meshes only near the camera, and their GPU copies live in the bridge host); the stand-ins add 0.2-1.3 MB (docs/041 §4) | **<= 0 MB** | - | **no** |
| (b) objects only (far-object pager, deco only) | bare-square deco objects: released past the fog end, a batch stand-in between R_out and the fog end | gross 0.3-1.6 MB; net -0.4 to +1.2 MB once batches are paid | **about 4-20 MB** (released past the fog end only), 0.6-3% of the ~700 MB line | 9-13 h build + 4 game jobs | **park**: small, and every square still needs save restore |
| (c) both, with a tile pager | terrain arrays of far squares paged out, plus (b) | 11-29 MB of terrain floor for the bare squares (14-32 KB each) | **about 150-370 MB** of the +233-607 MB floor (bare squares past the fog end) | the docs/041 §5 / docs/040 B reserve: heights (about 12 raw-pointer readers), paint tile pager, tiled optimizer copy; about 20-40 h, low-medium confidence | **not as a bare-square feature**: a tile pager pages by distance, lots or not; switch mode (one 2048 m region live) already avoids it |

The one lever with real size is (c), and it is not specific to bare squares: if a tile pager is ever built it should
page every far square. Rodney's camera-driven design (§4) is written down so it can be picked up if a measured
8192 m run (docs/040 T1, docs/041 G3) shows the content budget short by an amount (b) can cover.

Confidence: **high** that (a) gains nothing in process and that bare squares hold under one object on average
[verified file]; **medium** on the per-object resident cost (2-5 KB [inferred]) and therefore on (b)'s MB;
**medium** on (c)'s MB (terrain floor from docs/037 §2.2 [inferred there]).

## 1. What a bare 64 m square costs in the game process

### 1.1 Census of EA worlds per 64 m square [verified file]

Positions: a world-file object record holds x, y, z as three f32 at **22 + 4n bytes** from the record head (n =
component count at head + 12). Check: 87-90% of lot objects fall in their own lot's squares (7,669 / 8,810 Sunset
Valley, 7,590 / 8,669 Bridgeport, 7,692 / 8,534 Isla Paradiso); the rest have no position (inventory) or sit on an
edge. Objects at exactly (0, 0) are unplaced (102 Sunset Valley, 1,175 Isla Paradiso) and are left out. Lot
squares: any 64 m square that a lot's footprint (corner, rotation, size; `lotPoints`) touches.

| World (2048 m, 1,024 squares) | Lot squares | Bare squares | Bare, mostly water | Lot-list objects | Layer objects (no lot) | Layer objects in bare squares |
|---|---|---|---|---|---|---|
| Sunset Valley | 123 (12%) | 901 | 269 | 8,810 | 1,318 | 443 |
| Bridgeport | 135 (13%) | 889 | 253 | 8,669 | 898 | 327 |
| Isla Paradiso | 213 (21%) | 811 | not told (sea guess fails, lots on water) | 8,534 | 1,845 | 244 |

One non-lot list per world holds the world's Sims and their inventories; it is left out of every layer count.

Objects per bare dry square (Isla Paradiso: all bare squares):

| World | Squares with any object | Squares with a stateful object | Mean | p50 | p90 | p99 | Max |
|---|---|---|---|---|---|---|---|
| Sunset Valley | 149 / 632 | 52 | 0.65 | 0 | 2 | 9 | 24 |
| Bridgeport | 78 / 636 | 49 | 0.37 | 0 | 1 | 7 | 11 |
| Isla Paradiso | 106 / 811 | 66 | 0.30 | 0 | 1 | 5 | 13 |

Bare-square layer objects by kind, three worlds together: decorative with no script component 617 (trees, rocks,
bushes, props), street lights 80, scripted decoration 12, **spawners 305** (rock, gem, metal, insect and seed
spawners). Fishing spots in dry bare squares: 0 (they sit in water or lot squares). Distinct object prototypes in
bare squares (class + record size): 112-125 per world.

So bare-square objects are **3-5% of a world's objects** (lot objects are 8.5-8.8k per world); 85-90% of bare
squares hold none.

### 1.2 Cost per bare 64 m square, by component

| Component | Per 64 m square | Pageable per square today? | Where | Source |
|---|---|---|---|---|
| Height samples | 8.2 KB (on demand), + 16.4 KB optimizer copy on HS-1 paths | no: one linear array, raw-pointer readers | in process | [verified 360 via 037 §2.2] / 040 §2.3 |
| Paint and blend layers | 12-26 KB (200-420 MB at 8192 m / 16,384 squares) | only with the paint tile pager (docs/015 O9) | in process | [inferred 037] |
| Terrain type map | 1.3 KB (5 bytes per 4 m cell) | no | in process | [verified layout 018] |
| Water grid | 0.5 KB (u16 per 4 m cell), 4 KB with side maps | no | in process | [verified 100 via 037] / [inferred 006] |
| Routing graph records | about 0.7 KB (12 MB at 8192 m) | no (raw pointers) | in process | [inferred 006] |
| Light grid | 64 bytes | no | in process | [verified 037 §4] |
| Terrain cell resources `0x033B2B66` / `0xAE39399F` | 15.8 KB of file per square (16.2 MB per 2048 m world) | residency **[open]** (G-481) | in process if resident | [verified file] |
| Terrain render meshes | 0 for a far square: EA builds chunk meshes and LODs only near the camera (`WorldTerrain_Update 0xC845C0`) | already camera-bound | GPU copy in the bridge's 64-bit host; in-process CPU copies unmeasured | [verified 019 / 041 §1.2], 006 row "camera bound" |
| **Terrain resident total** | **14-32 KB** (8192 m terrain floor 230-520 MB / 16,384 squares; matches docs/012's 7-11 MB per km²) | **none** without a tile pager | | arithmetic |
| Layer objects | mean 0.3-0.65 objects x 2-5 KB = **0.6-3.3 KB**; p99 square 10-45 KB | yes (destroy / re-create) | native half 0.9-1.6 KB [verified 007 §9] + scene node (lot imposter nodes are 0x2D0, docs/021) + script half for scripted ones | [inferred] (G-480) |
| Their models and textures | shared per prototype (112-125 per world); dropped only when no instance remains anywhere | in practice no: the same trees and rocks stand on lots | resource cache in process; GPU copies in the bridge | [inferred] |

## 2. What can be dropped, and the realistic gain

- **Flat world arrays** (heights, paint, type map, water, routing) have no holes; a square's share goes only with a
  tile pager (docs/041 §5 reserve, docs/040 B). A tile pager pages by distance, so restricting it to bare squares buys
  nothing extra; the bare share is 79-88% of squares.
- **Objects** can be removed and re-created (P1 page-out / page-in, Loader A's budgeted create). Only **pure deco**
  (no script, street lights, stateless scripted deco) can be re-created from the world file record; spawners keep
  state (respawn timers, spawned items) and stay, or would go to a page file for 1-3 KB each, not worth the path.

Gains (deco only: 323 / 228 / 158 objects per region in bare squares; 2-5 KB each):

| | Per 2048 m region | At 8192 m | Against the ~700 MB line | Against the +233-607 MB floor |
|---|---|---|---|---|
| (a) terrain swap only | 0 (stand-ins add 0.2-1.3 MB) | <= 0 | 0% | 0% |
| (b) objects only, released past the fog end (2,048 m), no stand-in there | 0.3-1.6 MB | about 4-20 MB (80% of an 8192 m world lies past a 2,048 m fog circle) | 0.6-3% | 1-9% (frees content budget, does not lower the floor) |
| (b) with batches between R_out and the fog end | batch about 7 KB per square with deco (51-104 squares) = 0.35-0.75 MB, about what it saves | adds about 0 | - | - |
| (c) tile pager for bare squares past the fog end, plus (b) | 11-29 MB terrain + (b) | about 150-370 MB | 21-53% | most of the terrain part of the floor |

In **switch mode** (docs/041 §5) none of it applies: one 2048 m region is live, its whole terrain floor is 15-25 MB, and
layer objects stay in the main region only (G-184), so other regions carry none.

## 3. Gameplay constraints

| Thing | Rule for this feature |
|---|---|
| Spawners and collectibles (rock, gem, metal, insect, seed) | **never released**: respawn state and spawned items; 52-66 squares per world hold one |
| Fishing spots | never released; none in dry bare squares anyway |
| Gardening (seed spawners, wild plants with growth state) | never released |
| NPC routes and story progression on world objects | only deco without script is released; a scripted object other than street lights is never released; a square any route ends in or crosses (Rings viewer points, docs/029) is pinned |
| Household Sims and the selected Sim | a square within 64 m of any viewer point of docs/029 (active household, selected Sim, every Sim of unknown scope, their lots, head-interaction target lots, route ends) is never released; unknown scope counts as household; no `HouseholdToo` effect (this is a cut, never lifted) |
| What they can see | the camera target drives R (§4); in map view, live-mode exits, saves and travel the state freezes (released stays released, nothing new released) |
| Saves | no mod data in `.sims3`: every released square is re-created **with its world-file object id** before any allowed save and before a travel save (which cannot be refused); 8192 m worst case 2.5-5k deco objects x 60-300 us = 0.15-1.5 s added to the save [inferred]; a quit resets all state |

## 4. Camera-driven design (written down, not built)

| Item | Design |
|---|---|
| States per 64 m square | FULL (EA objects live) -> BATCH (deco released, one batch stand-in) -> GONE (deco released, no stand-in, past the fog end); PINNED (exempt or stateful) never leaves FULL |
| R and margin | **R_in = 768 m**, **R_out = 1,024 m** (margin 256 m = half a Rings square), Chebyshev distance from the camera target's square; **fog end 2,048 m** = `D1Rings x SquareM` (docs/029) is the BATCH/GONE line (+256 m margin the other way). Reasons: zoom stop 350 m and camera target 50 m inside the world (docs/021 §8) put fine detail well inside 768 m; the far clip 3,000 m is past the fog end, so nothing past 2,048 m needs a stand-in |
| Hysteresis | in at R_in, out at R_out; a square stays FULL at least **30 s** real time after it was last within R_in; a camera jump (map view click, teleport) uses the same hold, so a jump back finds the squares still FULL |
| Per-tick budget in | Loader A's N-per-frame create (docs/023 L1 / L1b): about 2 ms per frame = 6-30 deco objects per frame at 60-300 us each [verified cost range 023] |
| Per-tick budget out | about 1 ms per frame of destroys [inferred similar per-object cost]; batch objects created on the same budget |
| Hitch per square in | mean 0.04-0.2 ms (0.3-0.65 objects); p99 square 0.3-2.7 ms (5-9 objects); max 24 objects = 1.4-7.2 ms, split over frames by the budget |
| Memory per square out | deco only: mean 0.6-3.3 KB gross; p99 square 10-45 KB; minus about 7 KB for a batch in the BATCH band, so only GONE saves memory |
| State on release | pure deco: re-created from the world-file record (same id, same transform); anything with state: never released (no page-file arm, see §2) |
| Exemptions | §3; checked every 30 sim ticks with the Rings viewer points; a viewer point update that cannot read a Sim's lots pins everything (as docs/029 does) |
| Leaks | released-square set and its batch objects dropped at world quit and on switch-off; counters for squares per state and objects released, read back in the queue check |

**Reuse:**

| Piece | Comes from | New work |
|---|---|---|
| Viewer points, exempt lots, update cadence, lift outside live mode, map view, saves, travel, world quit | Rings (docs/029) | add a 64 m sub-grid under the 512 m squares |
| Budgeted object create from an object-list stream, ids kept | Loader A (docs/023 §9) | feed it per-square slices of the world file's layer lists (same `0x4D1A5589` record format [verified file]) |
| Page files for stateful objects | P1 (docs/020) | not used (nothing stateful is released) |
| Save gate and before-save lift | `[PagedLots] SaveGuard` (docs/029) | re-create every released square before the save |
| Batch stand-in writer and mesh bake | FT-1 / FT-2 (docs/041 §6) | deco cards or merged low-poly per square |
| Square index (position, kind, stateful flag) | this pass's census | an offline tool beside `lot-census.ts`, with self-check |
| Release path for a layer deco object without side effects | - | new; static read first (G-485) |

## 5. Work packages, if picked up

| Id | Work | Effort | Confidence |
|---|---|---|---|
| BS-0 | offline square index tool (`tools/bare-squares.ts`, position at 22 + 4n, kinds, stateful flag) with a self-check | 1.5-2 h | high |
| BS-1 | static: layer deco destroy side effects; id-kept re-create from world records through Loader A; holders of layer deco (docs/013 world-layer holders are spawners and street performances) | 1.5-2 h | medium |
| BS-2 | runtime state machine in `Rings.cs` + native counters, off by default (`[BareSquares] On=0`, `RinM=768`, `RoutM=1024`, `HoldS=30`) | 2-3 h | medium |
| BS-3 | Loader A adapter for world-file record slices | 2-3 h | medium |
| BS-4 | save and travel restore, quit reset | 1.5-2 h | medium |
| BS-5 | optional batch stand-ins for the BATCH band (FT-1 / FT-2) | 2-3 h | medium |

Build 9-13 h (11-16 h with BS-5). Game jobs on our generated worlds, one at a time: memory A/B (2 jobs, `[MemDiag]`
largest free block), pan thrash (1), save census (1). For about 4-20 MB at 8192 m this stays parked.

## 6. Method

Scratch scripts (not committed): read every `0x4D1A5589` list with `readResources`, find record heads with
`scanLots`, take x, y, z at head + 22 + 4n, bin into 64 m squares; lot squares from `lotPoints(lot, 2)`; water
share per square = 4 m samples below the lowest lot height minus 0.5 m (fails on Isla Paradiso); kinds from the
script class of each record (no script = pure deco). Prototypes counted as class + record size. Light CPU, about 10 s
per world.

## 7. Claims

| Id | Claim | Tag |
|---|---|---|
| V-043-1 | World-file object records carry x, y, z (f32) at 22 + 4n bytes from the record head | verified file (87-90% of lot objects inside their lot's squares, three worlds) |
| V-043-2 | 79-88% of 64 m squares of three EA worlds touch no lot; bare squares hold 0.30-0.65 layer objects on average, p99 5-9 | verified file |
| V-043-3 | Bare-square layer objects are 244-443 per world against 8.5-8.8k lot objects; 305 of 1,014 (three worlds) are spawners | verified file |
| I-043-1 | A layer deco object costs 2-5 KB resident in process | inferred (G-480) |
| I-043-2 | Terrain render meshes of far squares cost nothing in process on the bridge | inferred from 006 / 019 / 041 (bridge share open, G-482) |
| I-043-3 | Re-creating released deco before a save adds 0.15-1.5 s at 8192 m | inferred from 023's per-object cost |

## 8. Open

G-480..G-485 in docs/030. Riverview and other EA worlds not censused (not on this machine); Isla Paradiso's water
squares not told apart.
