# 037. Hard stops in the engine: what could kill 8192 m or a seamless large world (2026-11-26)

Hard-stop hunt over Steam 1.67 `TS3W.exe` (our `game-copy` copy, image base `0x400000`) and the script assemblies
(local decompile, read only; nothing quoted). Question: is there anything in the engine that makes an 8192 m world,
or a seamless large world, impossible or forces a redesign? Each candidate is ranked by how likely it kills a goal.

Method: capstone linear sweep of `.text` with reference, immediate and constant scans (scratch script, rewritten in
minutes), reads of the named functions, string scans, `grep` of the decompiled assemblies, and the existing docs
(Atlas docs/006, 008, 010, 011, 012, 015, 018, 026, 030; sims3-modernization ("s3") docs/11, 45, 65, 99, 100, 142,
320, 360, 644). No Ghidra run (a game chain was running), no game or CAW run, nothing built. EA 1.69 not read.

Tags: **[verified]** = read in the disassembly or decompiled code in this pass; **[verified NNN]** = verified in
that doc, not re-read; **[inferred]**; **[open]** = not settled, test named.

Goals checked: **G8** = one 8192 m world, loaded and played with the docs/026 patches; **GS** = a seamless world
larger than 8192 m (regions, rings, paging); **GF** = either one filled with towns.

## 0. Verdict

- **No new hard stop for G8.** Nothing found makes an 8192 m world impossible beyond what docs/008 / 026 already
  patch (physics root, paint index, portal chunk field) or rule (road counts, scene quadtree ini). Two new world
  rules and one memory risk are added (§1 HS-1, §3).
- **8192 m is the ceiling for one world file, from two independent limits** [verified sizes, inferred effect]:
  the terrain optimizer copy jumps from 268.5 MB to 1,074 MB one sample past 8193 (N = 2^k + 1), and every routing
  structure outside the portal record carries the chunk as u16 (65,536 chunks of 32 m = 8192 m, with `0xFFFF` as a
  marker). **GS therefore needs region files or region graphs; a single world file above 8192 m is a redesign,
  not a patch.** docs/022 (regions, 2048 m files) already avoids both.
- **Top risk for G8 is address space on demand, not a size field:** Edit Town, bulldoze, terrain edits and a
  world save with dirty terrain allocate 134.3 MB + 268.5 MB in two single blocks at 8192 m (HS-1). Whether a
  free block that large exists after an 8192 m load is unmeasured.
- Ruled out with evidence: float precision of routing tolerances, managed size constants, lot / object id widths,
  fixed lot or object tables, world-size textures, the new light grid, closest-waypoint radius (§4).

## 1. Ranked hard-stop candidates

Likelihood = how likely the item kills the goal as stated, with today's design. Confidence = in the facts, not in
the ranking.

| # | Candidate | Evidence | Kills | Likelihood | Verdict | Confidence | Test |
|---|---|---|---|---|---|---|---|
| HS-1 | **Terrain on-demand blocks.** Height map N x N x 2 and optimizer copy N x N x 4, each one allocation, N = 2^k + 1 covering the map: 8.4 + 16.8 MB (2048 m), 33.6 + 67.1 (4096), **134.3 + 268.5 (8192)**, 537 + 1,074 (8193-16384 m). Water-grid build loads a second full height map (134.3 MB at 8192, release unread) | sizing and copy `0xC883E0`, `0xC88330` [verified 360]; load mode 1 at world load, so neither block is allocated in plain play; loaded by Edit Town (`World_LoadHeightMapRelatedDataImpl` `0x787040`, `EditTownModel.cs:719`), bulldoze `0xB04B70`, edit-mode update `0xC6D61B`, world save with dirty terrain `0xC6BCC0` [verified 360]; second loader `0xC2A370` at `0x672B19` [verified 015] | **GS (single file > 8192 m): certain.** G8: only when those paths run | GS: certain; G8: medium | GS: one world file must stay at <= 8193 samples per side. G8: needs >= 403 MB free in two blocks at those moments, or a tiled optimizer patch | sizes high; failure mode on a failed allocation [inferred: crash, EA heap has no fallback seen] | T1 |
| HS-2 | **Routing chunk is u16 outside the portal record.** Path record u16 chunk with `0xFFFF` = virtual water node (`0x6565A1`, `cmp ax, 0xffff` after the u16 store at `0x656596`); search node `+0x08` u16 chunk, candidate record `+0x16` u16 chunk, A* reads `w` as u16, map keys `chunk << 16 \| waypoint` | `0x6565A1` [verified]; node / candidate / key layouts [verified 99] | **GS single graph: certain.** G8: no (fits exactly) | GS single graph: certain; G8: low | One graph tops out at 256 x 256 chunks = 8192 m. G8 world rule: **no waypoint in chunk 65,535** (the 32 x 32 m far corner), else it reads as a virtual node. GS: one graph per region (docs/008 option c, docs/022) | high | T2 |
| HS-3 | **Address space with content** (lots, objects, Sims) | docs/011, 012 budgets [inferred there] | GF at 8192: yes without streaming | high for GF, none for an empty G8 | known; streaming design (docs/012, 019, 022, 025) is the answer; not re-estimated here | medium | `[MemDiag]` on filled loads (docs/012) |
| HS-4 | **World A* has no node, time or cost cap.** A failing search closes every reachable waypoint | `WorldAStar_Search 0x676260`, exits `0x676C14` / `0x676BF7` only [verified s3 11, 142] | GS / GF playability (stalls), not correctness | medium | perf: cost of a failing route grows with reachable graph (16x at 8192 m vs 2048 m at equal density). s3 `[RouteEarlyOut]` / `[RouteBudget]` exist (s3 docs/142, 18). Region graphs bound it | high (structure); cost [inferred] | T4 |
| HS-5 | **Water grid G rebuild on the sim thread** | `0x6729D0` sweeps the world; 688 ms BP measured, ~2-3 s at 4096 m, ~10 s at 8192 m [inferred s3 320]; u16 cells, `(size/4 + 1) x (size/4)` [verified s3 100] | G8 load and every rebuild (bulldoze / place lot): long hitch | low-medium | not a stop; offload or per-region grid later (s3 docs/100 §13) | sizes high, times inferred | T6 |
| HS-6 | **Scene quadtree Y range** 512 (`0x1063524`) beside the 2048 m XZ default (`0x10795A8`), both read at `0xEC9D23..0xEC9D43` before the `SceneQuadTree` key | [verified] | none (culling cost only) | low | the docs/008 B5 ini line must keep a Y value that covers the tallest terrain and objects; world rule or ini | high | T2 (max height in paint header) |
| HS-7 | **Non-square routing graph quirk**: loader / builder take the chunk row from `c div h`, search and path converter from `c div w` | [verified 99] | wrong chunk rows on any non-square graph | low (all Atlas worlds square) | world rule `w == h` in the world check; regions are square 2048 m | high | T2 |
| HS-8 | **CAW at 8192 m** (B7 not built) | docs/008 B7, G-074, G-081 | building 8192 m content in CAW | medium for content, none for generated worlds | known; not re-read here | - | CAW job `world-8192-b7` |

Not new and patched (docs/026, switches off by default, unproven in game): physics root `0xFEFBCC` (B1), paint
index `0xC23BD4` / `0xC23F4A` (B2), portal record 14-bit chunk at 7 readers (B3). Their in-game proof is G-010,
G-013, G-014, G-022.

## 2. Per question

### 2.1 Routing

- **Graph sizes:** 32 m chunks, u32 chunk offsets, u16 per-chunk counts and record offsets, 10-bit waypoint index
  (1,024 per chunk; Sunset Valley's largest 332) [verified 99]. All per chunk, so they do not grow with the world.
- **Chunk index widths:** 14 bits in the portal record (patched, B3); u16 everywhere else (HS-2). 16 bits =
  8192 m exactly.
- **Quadtree depth:** routing footprint quadtrees are per lot and level (`0x62F8A0`, level + 4 <= 16; depth from
  the lot box, `0x6646F0`) [verified 006]: world size does not enter. Physics tree depth fixed at 11
  (`0x681B2F`) [verified 008]: leaves grow from 4 m to 8 m with the B1 root at 8192 (cost only).
- **World-bounds clamps:** physics insert `0x6818F0` (B1); camera clamp `0x976FC0` inset 50 m from the bounds
  [verified 021]; managed `GameObject.cs:7920` refuses points outside `World.GetTerrainExtents` (scales).
- **Max route length:** no cap. World A* has none (HS-4). Cell A* `0x61E500` has a node cap of `0xFA00` (64,000),
  or `0x40002` with route flag `0x100000` (`0x61E76E`) [verified s3 644], but it runs inside one lot or room leg
  under LotPlan / LotSearch, so its size follows the lot, not the world [inferred from the call graph in s3 644
  §8]. Closest-waypoint candidates are keyed by d² and walked only while the key is below 1e8 (`0xFED3D4`)
  [verified 99]: a 10 km radius, which only matters if no waypoint lies within 10 km of a point. Ruled out.
- **Float precision at 8192 m:** f32 spacing is 0.000244 m at 2048-4096 m and 0.000488 m at 4096-8192 m. EA's
  routing tolerances are 1e-5 m (`0xFEFA74`, `0xF9D2C8`; 46 float references, 20 of them in `0x610000..0x690000`) and 1/65536 m (216 sites, docs/006
  §2): **already below the f32 spacing beyond 128-256 m in every stock world**, so those compares are effectively
  exact today and stay so. A scan of every f32 constant in (0.000122, 0.000488] m with a float code reference found
  none used as a routing tolerance (only two multipliers at `0x814014` / `0x81402E` and non-routing ranges)
  [verified scan]. The 1 mm tolerance (`0x1010960`, 225 references) is still 2 ULP at 8192 m. Worst case: no
  tolerance changes regime between 2048 m and 8192 m. Route costs (10 per metre walking, hub 5,000,000, wall 1e8,
  docs/99) stay far below f32 trouble at 16 km. **Open:** any orientation test that crosses absolute coordinates
  (x · z products) loses precision with the square of the coordinate (ULP of 6.7e7 is 4-8); not found, not ruled
  out (T3).

### 2.2 Terrain

- **Height map, optimizer copy, second height map:** HS-1. One world file above 8192 m cannot work in a 32-bit
  process (1,074 MB single block).
- **Paint (blend) map:** 16 m tiles, 2-byte index = 4096 m (patched B2, format v4); per-tile 256-byte heap blocks,
  not one texture [verified 015]. Layers per world: layer id u8 [verified s3 320]; paint MB at 8192 m 200-420
  [inferred 015, G-084].
- **D3D9 texture limits (4096 / 8192):** no world-sized texture found. Terrain normal and light map builders
  `0xC245D0` / `0xC28140` take a rect (015 H4); `0xC245D0` creates its texture from width / height arguments
  (`0xC24630..0xC2463F`, format `0x24` = A16B16G16R16, one level) passed from the builder's fields by `0xC2934A`
  [verified]; that those fields are a chunk rect, not the world, is [inferred 015]. Snow maps are fixed textures or
  per lot (`Lot/Terrain/SnowMeltingMap`) [verified strings]. T5 would settle it.
- **Chunk counts:** terrain cells of 256 m from WTXT (32 x 32 at 8192 m), vectors, keys good to 65,535 m
  [verified 006 / s3 320].
- **Memory by world size (terrain path only, MB):**

| Consumer | 2048 m | 4096 m | 8192 m | Tag |
|---|---|---|---|---|
| Height map (on demand) | 8.4 | 33.6 | 134.3 | verified 360 |
| Optimizer copy (on demand, one block) | 16.8 | 67.1 | 268.5 | verified 360 |
| Second height map in water build (transient) | 8.4 | 33.6 | 134.3 | verified 015 call; release inferred |
| Water grid G cells (u16 per 4 m cell; side maps not counted) | 0.5 | 2.1 | 8.4 | verified layout s3 100; total with side maps 4 / 17 / 67 inferred 006 |
| Terrain type map (5 bytes per 4 m cell) | 1.3 | 5.2 | 21 | layout verified 018; MB arithmetic |
| Paint layers | 4 each | 16 each | 200-420 | inferred 006 / 015 |
| Routing graph R | < 1 | ~3 | ~12 | inferred 006 |
| Light grid (32 m cells x 16 bytes, §4) | 0.06 | 0.25 | 1 + lists | verified sizing |
| Stored kd-tree cell shapes (mode 1) | in world file | | | not measured |

Resident terrain floor at 8192 m: roughly 230-520 MB; bursts on the HS-1 paths add 403 MB (537 MB with the water
build) in blocks of 268.5 and 134.3 MB [inferred sum].

### 2.3 Lots

- Lot ids 64-bit; no lot-count constant in managed code [verified 006 / 320]. `LotLocation` holds lot-local int x /
  z, sbyte level, short room (`SimIFace/Sims3.SimIFace/LotLocation.cs:7-15`) [verified]: lot-local, world size does
  not enter.
- Lot score buffer: 128 entries inline on the stack, heap above (`0xC66690`) [verified s3 65]. Not a cap.
- Lot hash grid key `z << 16 | x` (`0xC688A0`) [verified 006]: fine below 65,536 cells per side.
- Objects: `ObjectGuid` is 64-bit (`SimIFace/Sims3.SimIFace/ObjectGuid.cs:7`) [verified]; lookup is one hash with
  1,033 fixed buckets (`0x939100`) [verified s3 45]: chains grow linearly with object count (cost, not a cap;
  Apex's ObjectLookupIndex at `0x939104` covers it, docs/031). Script handles `tag << 24 | random 24 bits` [verified
  s3 45]: 16.7 M per tag, not reached.
- Sim descriptions: managed collections only; no fixed table found [inferred: grep].

### 2.4 Camera, LOD, culling, audio, VFX

- Camera clamp from the bounds (scales) [verified 021]; LOD and clip distances are config and camera driven
  [verified strings 006, "not size derived" inferred].
- Scene quadtree XZ 2048 default and Y 512 (HS-6), ini key `SceneQuadTree`.
- Audio: maps keyed by ids and names only (`Audio/*Map` tags), no world grid found [verified string scan].
- VFX: `Swarm/EffectsManager/IDToWorldMap` is an id map; no world-size table found [verified string scan].
- **New world-size consumer: a light grid.** After the bounds are read, `0xC626D8` passes max x / max z
  (`WM+0xBC` / `+0xC0`, min + size, `0xC62663..0xC626B1`) to `0x6B6EC0`, which sizes a grid at 1/32 m per cell
  (`0xFA1BA4` = 0.03125) as two u32 counts (`+0x30`, `+0x34`, floor 1) and fills one entry per cell
  (`0x6B6F80..0x6B6F96`). Owner reached through `[0x11D1860]+0x1C0` -> `+0x104` (`0x6E97D0`); the code sits in the
  lighting range (tags `Renderer/LightObjectMap`, `Lighting/*` near `0x6AF3DD..0x6B1AC4`) [verified call and
  sizing; "light grid" is inferred from the neighbours]. 256 x 256 cells at 8192 m: fits, no patch.
- Seasons storm lightning picks points over the world radius (`SeasonsManager.cs:793`): fewer strikes near the
  town in a bigger world (behaviour, not a stop).

### 2.5 Script side

- Bounds API: only `World.GetTerrainExtents` (`SimIFace/Sims3.SimIFace/World.cs:2482`). Six users, all scale with
  the extents [verified]: `GameObject.cs:7920` (point inside the world), `Lot.cs:5511` (world lot corners),
  `LotManager.cs:2639` (counter pass), `SeasonsManager.cs:793` and `:1367` (storm radius and centre),
  `GoOutsideWorld.cs:23` (routes the Sim to the world's min corner plus 1 m).
- **`GoOutsideWorld` is a region design point:** in a region world the min corner may lie in a paged or far
  region; the route crosses the whole world [verified target; effect inferred]. Region worlds need the corner to
  be reachable or the interaction pointed at the current region (T7).
- No 1024 / 2048 / 4096 / 8192 / 16384 / 32767 / 65535 used with positions (re-grep of all five gameplay and
  core assemblies: hits are enums, product ids, thumbnails, the TSP index packing in `Sim.cs:48696`, and the
  varint writer in `ScriptCore/ScriptCore/Persist.cs:26`, `:84`) [verified]. No `short` / half position field
  [verified grep]. Save positions are f32 Vector3 [verified s3 320].
- Save format: lot ids 64-bit; world file is DBPF with u32 offsets (4 GB cap; signed reads would make it 2 GB)
  [inferred]; the 8192 m strip world is 161.8 MB (docs/026 §9.3), so only a filled single file could approach it.
  Regions split it anyway.

### 2.6 W8192 patch list: complete?

docs/026 patches 14 code sites + 1 data address; docs/008 adds B4 (road counts, world check), B5 (ini), B6
(memory), B7 (CAW). Checked against this pass:

| # | Site or rule | In the list? | Needed for G8 | Action |
|---|---|---|---|---|
| U1 | Path record `0xFFFF` marker `0x6565A1` vs chunk 65,535 | no (G-072, was inferred) | yes, as a world rule | world check: no waypoint in chunk 65,535 |
| U2 | Scene quadtree Y 512 `0x1063524` | B5 sets X, Y, depth; Y value not discussed | yes if terrain or objects pass 512 m | queue ini value covers the paint header max height |
| U3 | Non-square graph (`c div h` vs `c div w`) | docs/010 risk table only | yes, as a world rule | world check: `w == h` |
| U4 | HS-1 on-demand blocks | no (B6 names content, not these) | yes for Edit Town / bulldoze / terrain edits | T1; tiled optimizer patch if it fails |
| U5 | Light grid `0x6B6EC0` | no | no (fits) | none |
| U6 | 0x3FFF mask scan | - | - | 21 `and ..., 0x3fff` sites: the 10 known pack sites plus stream-read masks (`0x8CE2E5`, `0x9007E2`, `0x92B052`, values read by `0x4DD700`) and others outside routing; `shr 14` hits in routing at `0x645363` / `0x6464B9` are single-bit flag tests. No 11th portal site [verified pattern scan; supports I-010-5, not a data-flow proof] |
| U7 | docs/006 §2 4096.0f sites | - | - | re-read four: `0xA5F3B0` scales a constant (`0x1060514` / `0x1060518`) into a 16-bit word, `0x8A4935` / `0x8A55C9` feed `fistp` pixel math, `0x810B48` is the 64 m squared-distance test: none is a world size [verified]; `0x6EB7D6`, `0xA5E152` are SIMD splats, not traced (I-006-4 narrowed) |
| U8 | CAW (B7) | yes, not built | for CAW-made content | G-074 |

Verdict: the patch list is complete for code sites that hold a world coordinate or chunk index on the 8192 m path,
as far as pattern scans reach. What it lacks are three world-check rules (U1-U3) and the HS-1 memory item (U4).

## 3. World file rules added (for the stitcher / generator check)

1. No routing waypoint in chunk 65,535 (8192 m x 8192 m graph) (HS-2, U1).
2. Routing graph square: `w == h` (HS-7, U3).
3. Max terrain height plus tallest object below the scene quadtree Y extent, or the ini Y raised (HS-6, U2).
4. One world file at most 8193 height samples per side (HS-1); larger worlds are region sets (docs/022).

## 4. Ruled out

| Item | Why | Tag |
|---|---|---|
| Bounds size compare | none in the reader `0xC65E00` | verified 006 |
| Routing tolerances at 8192 m | already sub-ULP in stock worlds; no tolerance in the 2048-to-8192 band | verified scan |
| Closest-waypoint 1e8 key | 10 km radius around a point, never reached | verified 99 |
| Cell A* 64,000-node cap | per lot / room leg | verified cap, scope inferred |
| Lot score 128 buffer | spills to heap | verified s3 65 |
| Lot / object id width | 64-bit; `LotLocation` lot-local | verified |
| Object table | hash with fixed bucket count, no cap (cost only, Apex index) | verified s3 45 |
| Managed constants, short / half positions | grep | verified |
| World-sized texture | none found; builders take rects | inferred (T5) |
| Light grid | sized from the world, u32 dims, ~1 MB | verified |
| Terrain cell / lot hash keys | 16-bit halves to 65,535 m / cells | verified 006 |

## 5. Tests that would settle the rest

| # | Test | Settles | Pass | Effort |
|---|---|---|---|---|
| T1 | 8192 m strip load with `[MemDiag]` largest free block after load; then force `World.LoadHeightMapRelatedData` (Edit Town entry) and one bulldoze; log the two block allocations | HS-1, U4 | no crash, largest free block >= 403 MB before the force | 1-2 jobs |
| T2 | world check rules 1-4 of §3 with self-tests (generator / `world-empty.ts check`) | HS-2, HS-6, HS-7 | rules refuse a bad file, pass the strip world | 30-60 min |
| T3 | routes near (8100, 8100) vs mirrored routes near (100, 100) on the same graph shape, fail-fast on; count failures and fallback | 2.1 open (absolute-coordinate products) | equal failure counts | 1 job, needs a world with a road there |
| T4 | route to an unreachable goal on the strip world; ms per call with and without s3 `[RouteEarlyOut]` | HS-4 | cost per call; decides region-graph priority | 1 job |
| T5 | bridge / DXVK texture-creation log: max width and height during an 8192 m load and a terrain edit | 2.2 D3D9 | max <= 4096 | rides T1 |
| T6 | `[WaterGrid] Prof` on the 8192 m load | HS-5 | build time and peak | rides T1 |
| T7 | `GoOutsideWorld` on a region set from a far region | 2.5 | Sim leaves without a cross-world route | 1 job after regions |

## 6. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-037-1 | The world path record converter treats chunk value `0xFFFF` as a virtual node right after storing the u16 chunk | `0x656596..0x6565B2` | verified |
| V-037-2 | The scene quadtree defaults are 2048.0 (XZ) and 512.0 (Y), read before the `SceneQuadTree` key | `0xEC9D23..0xEC9D4E`, `0x10795A8`, `0x1063524` | verified |
| V-037-3 | After the bounds load, `0x6B6EC0` sizes a grid of 32 m cells from max x / max z as u32 counts with floor 1 | `0xC62663..0xC626D8`, `0x6B6EC0..0x6B6F96`, `0xFA1BA4` | verified |
| V-037-4 | No f32 constant in (0.000122, 0.000488] with a float reference serves as a routing tolerance | constant and reference scan of `.text` | verified scan |
| V-037-5 | The six managed users of `World.GetTerrainExtents` scale with the extents; `GoOutsideWorld` routes to min corner + 1 m | decompiled files at the lines in §2.5 | verified |
| V-037-6 | No managed size constant and no short / half position field | grep of five assemblies | verified |
| V-037-7 | Four of the docs/006 §2 4096.0f sites are not world sizes | `0xA5F3B0`, `0x8A4935`, `0x8A55C9`, `0x810B48` | verified |
| V-037-8 | No `and 0x3fff` / `shr 14` site beyond the ten known portal pack sites handles a portal chunk | pattern scan, nine extra sites read | verified (pattern only) |
| I-037-1 | A world file above 8193 samples per side cannot get its optimizer copy in a 32-bit process | N = 2^k + 1 rule (s3 360) plus address-space size | inferred (arithmetic) |
| I-037-2 | A failed HS-1 allocation crashes rather than falls back | no fallback seen in s3 360 | inferred, T1 |
| I-037-3 | The `0xC245D0` texture size is a chunk rect, so no texture scales with the world | 015 H4, argument flow | inferred, T5 |
| I-037-4 | The cell A* node cap bounds one lot or room leg, not a world route | s3 644 §8 call graph | inferred |
| I-037-5 | `0x6B6EC0` belongs to the lighting system (light grid) | neighbour tags | inferred |
| I-037-6 | No routing code forms products of absolute coordinates | not found by this pass | open, T3 |

## 7. World-check rules (T2, built 2026-11-26)

Rules 1-4 of §3 are in `tools/world-empty.ts` `engineRules()` on branch `feature/w8192-world-rules-1126` (not
merged), run by `check` in every mode; HS-6 takes the ini Y with `--scene-y`. Self-check has a pass and a fail case
per rule, and each rule removed in turn fails it. `AtlasStrip_8192.world` passes (terrain top 16.3 m, paint header
max height 100 m). Rule 3 does not count objects standing on the top (no object heights in the world file).

## 8. HS-1 mitigation design

See docs/040. Chosen: a size-gated pre-reserve of the three terrain blocks at ASI start, served through five call
patches (`0xC884A5`, `0xAA86FB` allocations; `0xC87C3F`, `0xC88437`, `0xAA87ED` frees), default off, released
under address-space pressure; with s3 docs/360 `UnloadOnLive` and an Edit Town / bulldoze refusal as fallback. T1
(docs/040 §8) decides whether it is needed. New fact for I-037-2: the optimizer allocation has no null check
(`0xC884AA`), the height map allocation has one (`0xAA8700`) [verified, docs/040 V-040-1/2].
