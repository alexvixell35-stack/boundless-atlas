# 038. Hard stops for live rebase and born-paged lots (2026-11-26)

Question (coordinator, 2026-11-26): what could make the sliding-window rebase (docs/022 §8) or born-paged lots
(docs/036, with the 11-26 relaxed save rule: a save may hold skipped far lots empty, pages are save data)
impossible? Rank each candidate by how likely it is to kill the feature.

Static only. No build, no game run, no Ghidra reanalysis (a game chain was running). Sources: capstone 5.0.7 on the
Steam 1.67 copy `sims-3-modernization/game-copy/bin/TS3W.exe`; the local script decompile
`sims-3-modernization/game-copy/decompiled/` (line numbers below are of that decompile; no code is quoted); Atlas
docs/022 §8 (main) and §8.8.11 (branch `feature/rebase-p2-1126`, tip `88f3a99`), docs/036 (branch
`feature/born-paged-1126`), `mods/atlas/src/PagedLots.cs` and `Rebase.cs` (P2 branch). EA 1.69 was not checked.

This doc builds on the P2 holder table (docs/022 §8.8.11). It does not redo it. Most of the effort went into the five
groups P2 left unmapped, the unclassified script `Vector3` fields, the remaining locomotion body kinds, and the
inferred P2 items.

Tags: **[verified]** means read in the disassembly or the decompile during this pass. **[verified NNN]** means taken
from that doc, not re-read. **[inferred]** means reasoning, not checked. **[open]** means not read.

## 0. Verdict

**Neither feature has a proven hard stop.** Every candidate either has a reachable root and a method, or can be
fenced. Three candidates could still kill rebase (R-1..R-3); none can kill born-paged. Born-paged has four ways to
leave wrong state in a save (B-1..B-4), and each has a cheap fence.

| Rank | Id | Candidate | Feature | Kill likelihood | Verdict |
|---|---|---|---|---|---|
| 1 | R-1 | Save while the window is displaced. The `.sims3` / `.nhd` write takes the routing graph, lot routing and transforms as they sit in memory. A travel save cannot be refused, and the household stack veto can block the slide back. | rebase | **med-high** | design limit: window mode must save through block or switch format plus a sidecar origin (§1.1) |
| 2 | R-2 | Household task-stack locals: kill criterion 9 (clean in under 1% of ticks) has never been measured | rebase | med | open; one game job settles it (§1.5) |
| 3 | R-3 | Routing references across the old seam into count-0 wrapped chunks: the flood `0x66CE10` and A* `0x67659B` decode with no count check | rebase | med | fixable by our own seam rewrite once the references are counted (§1.2) |
| 4 | R-4 | Script positions outside `GameObject` instance fields: interactions, situations, alarm closures, statics, collections, `Matrix44` rows. P2's Rd walk does not see them | rebase | med-low | needs the full managed heap walk RB-1 designed (§1.4) |
| 5 | R-5 | Integer-encoded positions that the float vacated-range scan cannot see | rebase | low-med | add an explicit re-key list and a byte compare after a round trip (§1.3) |
| 6 | B-1 | World-start-only registries (tomb rooms, world-builder data, the future world's cause and effect, about 40 per-class post-world-load fixups) miss objects that are paged in later | born-paged | med (wrong state, not a kill) | fence: pin those lots, or replay per object (§2.2) |
| 7 | B-2 | Lot values cached from the empty lot and then saved: cost, virtual residential slots, lot metrics | born-paged | med (wrong persisted value) | fence: recompute after page-in (§2.3) |
| 8 | B-3 | NPC housing decisions skew: story progression move-ins skip "bedless" lots, and townies are reassigned when shell lots vanish | born-paged | low-med (wrong decision) | fence: pin shell lots; accept the move-in skew or page in first (§2.4) |
| 9 | B-4 | Real estate and the moving dialog list skipped vacant lots at land value | born-paged | low (economic exploit) | fence: cost from the page (§2.3) |

**Update (§7, later pass):** T1, T2 and T7 are settled statically. R-1 is covered by SaveBracket for every disk save
of a game (design: save in window coordinates, window in the sidecar). R-3 is real: CAW-built multi-region R has
100-200 references across each seam, fixed by our own compaction. B-2 / B-4 are confirmed. Two new low items, R-6
and R-7. Still no hard stop.

Ruled out (§3): the car and bicycle body slots (rig bone handles, not positions), the houseboat display transform, the
scene object location map as a position store, fire, burglars, `EnsureLotObjects` at world load, and EA's
world-specific position constants.

## 1. Rebase (part A)

### 1.1 R-1: saves while the window is displaced [med-high]

- **Native writer.** `LockedOp_Save 0x8293D0` calls `RTData_Save 0x66CC30`. Its callers are the world save
  (`0xC6B12F`, `0xC6BD27`) and the lot save (`0xAAC110`). [verified call chain] *[Corrected §7.1: the call sites are `0xAAC2BF`, `0xC6BE75`, `0xC6B1FA`; `0xAAC110` is the whole package write]* The routing graph R is written in
  its permuted chunk order. Object transforms, lot matrices and every managed `Vector3` are written in window
  coordinates. [inferred: this runs on every `.sims3` / `.nhd` write, from s3 docs/60]
- **docs/022 §8.2's answer** is to slide back to the save's origin slots before the native save, or to record the
  window origin in the sidecar. Three problems:
  1. **A travel save cannot be refused** (`SaveTravel`'s result is ignored [verified 031]). If the slide back is
     vetoed by the household stack scan (§8.5) or fails, the travel save writes the slid world.
  2. **Past 8192 m EA's format cannot represent the world**: a window at grid column 5 has no "origin slots" in an
     8192 m `.sims3`. Saves past 8192 m must be block or switch format (docs/022 §2.3) with the window origin in the
     sidecar. Under the relaxed save rule a no-mod load is allowed to be wrong, but a modded load must re-apply the
     origin before any reader runs.
  3. **Autosave and NRaas Saver** go through SaveBracket [verified 031]. That is fine for refusal, but the bracket
     must run the slide back (or stamp the origin) before `0x8293D0`.
- **Not a hard stop if:** the slide back is exempt from the veto (a slide back to a recorded origin moves a household
  Sim's stack locals by the same 2048 m as everything else, so a stale local is right again only after the next
  slide). The cleaner design is "**never slide back; save in window coordinates and write the origin to the
  sidecar**", applied at load before `LoadLots`.
- **Settling test:** static, 30-60 min. List every path into `0xC6B12F` / `0xAAC110` (travel, autosave, lot export,
  EditTown) and check each passes SaveBracket. Then a game job: a one-way slide, save, reload with Atlas, run the
  vacated-range scan, then a no-mod load to observe what breaks.

### 1.2 R-3: references across the seam into wrapped chunks [med]

- P2 gives wrapped chunks a waypoint count of 0 and runs the flood. I-022-39 says no live chunk refers into the
  wrapped column, because content at the window edge has no neighbour across it.
- That holds only at the *window* edge. After a slide, the kept column's **former interior seam** (the border with
  the dropped column) now faces count-0 chunks. Records there may hold neighbour steps (3-bit dx / dz) into the
  dropped column. The flood `0x66CE10` reads them with a word index (`movzx ... [ecx+eax*2+2]`) and no count check,
  and A* does the same at `0x67659B` (V-022-61). A reference with index k into a count-0 chunk reads the next chunk's
  records, which gives a wrong colour or path. No crash is expected, because the record area is contiguous.
  [verified decode; that seam records carry cross-region references is open]
- **Fix:** on drop, rewrite every neighbour reference that crosses into the dropped column into a self-reference or
  an "edge" byte. The flood ignores the edge byte [verified s3 99]. This is our code and needs only the record layout
  s3 docs/99 already gives.
- **Settling test:** offline, 30 min. Parse R from a stitched world and count references that cross region seams.
  Zero means I-022-39 holds as written.

### 1.3 R-5: positions the completeness proof cannot see [low-med]

The vacated-range scan (docs/022 §8.3) looks for floats. These holders are integers:

| Holder | Form | Method | Tag |
|---|---|---|---|
| Water and footprint grid `G = world+0x8C`: `shorelineMap +0x2C` (key = chunk << 16 \| waypoint, absolute chunk), `lotInternalShorelineMaps +0x64` (cell pairs), `blockedNodeMap +0x35C` (cell index hash), `highCostFootprints +0x7D0` (cell lists) | integer keys | P for the cell array and boat grids; **re-key** the maps | [verified s3 100] layout; re-key [inferred] |
| Lot portal chunk `+0x4C` (14 bits) | chunk number | rebuilt by the docs/010 hooks | [verified 010] |
| Terrain cell resource key at `0xC2EDF2` (z << 16 + x, absolute metres) | resource instance | **I**: add the window origin at the key build. Heights load on demand, so a moved cell would otherwise fetch the resource of its new place | [verified 006 key]; on-demand path [inferred] *[Corrected §7.4: `0xC2EDF2` is the init loop; play-time keys at `0xC8035E` / `0xC83D70` (R-7)]* |
| Lot index `WM+0x1D8` (16 m cells) | integer cell | dirty flag, EA rebuild | [verified 022] |

**Settling test:** a round trip (east then west), then a byte compare of G, its trees and the cell table against a
snapshot. Count shoreline keys that point into wrapped chunks.

### 1.4 R-4: script positions the P2 walk does not reach [med-low]

- P2's Rd pass walks the `Vector3` instance fields of every live `GameObject`, along its class chain (`Rebase.cs`
  header comment and `Walk`). It refuses a one-way slide while any unclassified field holds a position in the window.
  [verified source]
- The RB-1 census (docs/022 fact 10a) counts 326 fields of `Vector3` / `Vector2` / `Matrix44` in four assemblies, 32
  of them static, plus 25 collections, 20 arrays and 105 embedding-struct fields. `Sim`, `GameObject`,
  `SimDescription` and `Household` declare none. So most holders are **not** `GameObject`s: interactions (for
  example `InteractionInstance.mSavedTargetPosition`), situations, roles, alarm and event closures
  (compiler-generated display classes), and statics.
- **Reachability:** none of these is opaque. They are managed heap objects or statics, which the typed-field index
  plus a linear walk of the GC heap blocks reaches (RB-1 §8.7.7 item 7, through the s3 GC lane). That walk is designed
  but not built. [inferred]
- **Extra forms found this pass:** `Matrix44` is four `Vector4` rows (`SimIFace` `Matrix44.cs` 5-13), and only `pos`
  is a position. The one live gameplay holder is `CarNpcManager.mTargetMatrix` (`CarNpcManager.cs` 42, written at 54,
  applied to a car at 62). A walk typed on `Vector3` misses it. `Vector2` fields (13) are UI and CAS points, not
  world positions [verified names]. [verified]
- **Constants:** only three world-position literals exist in the scripts: `BusyCrowd.cs` 72 and
  `CauseEffectService.cs` 686 / `SkyVFXholder.cs` 34 (Oasis Landing). They are specific to EA worlds and lie outside
  the window, so a slide does not change them. [verified grep]
- **Settling test:** build the heap walk (RB-1 item 7) in dry-run mode, run one slide, and list every in-window hit by
  declaring type. A hit in a type the walk cannot shift stops one-way slides; the refusal already does that.

### 1.5 R-2: household task stacks [med, unmeasured]

Kill criterion 9 of docs/022 §10 is the oldest open risk: if household task stacks hold a position in fewer than 1%
of clean ticks, the veto never clears. Nothing static can settle it. **Test:** a game job with the stack scan in
count-only mode on a household doing ordinary play (cooking, a trip to a community lot). Report the share of ticks
with zero in-window hits per household Sim.

### 1.6 The five P2-unmapped groups

| Group | Root | Shiftable | Hard stop? | Evidence | Tag |
|---|---|---|---|---|---|
| Terrain tables (heights `0xAA8640` + 8 raw sites, optimizer copy `0xC883E0`, paint, type map) | the allocations | P | no | grid-relative; no world float in the `0xC2C0D0` fill (stack floats only) | fill [verified]; others [inferred] |
| Terrain cell resource key | cell loader | I at `0xC2EDF2` | no | §1.3 | key [verified 006] |
| Terrain and paint shader UVs from world position | GPU | none needed: the fade hides the pop | no (visual) | not read | [open] |
| Routing world-lot tree, cached polygons, portals, finished paths | `world+0x95C`, route handle type `0x25`, steering `+0x58 / +0x5C` | P / S as in RB-1 and RB-2 | no | typed | [verified 022 RB-1/RB-2] |
| Queued FrameDatabase frames | `FrameDb_Get 0x5934C0`, a 3-slot ring | let them expire under black (I-022-40), or S per slot | no | ring | ring [verified s3 22]; slot layout [open] |
| Effects and particles | SwarmRenderer `0x720620`: ParticleSets, 10,000 ids (`+0xF8` = `0x2710`) | R: restart unparented effects under the fade | no (visual) | allocation tags `Renderer/SwarmRenderer/*`, `Swarm/ParticlesDesc/PathPoints` | store [verified]; world space [inferred] |
| Scene maps | SOM `+0x1034` SceneObjectLocationMap, `+0x1054` SceneNodeMap, `+0x1074`, regional fog map (`0x70362A`) | none or R | no | `0x7020A6` tests a 64-bit key against 0 with no float math: an id, not a position | key width [verified]; meaning [inferred] |
| Lights (LightObjectMap `0x6B1AA0`, probes) | main thread, rebuilt per frame `0x6B0500` | none | no | derived from models each frame | [inferred] |
| Audio listener | camera, per frame | none | no | not read | [inferred] |

### 1.7 Locomotion bodies and the inferred P2 items

- **Body kinds form a closed set of six** (factory `0x956850`). The P2 row "paddle boat, simple body, writes
  `+0xD0..+0xF4`" at `0x855942` / `0x8566D8` is the car and bicycle body. Every slot there is the result of a call to
  `0x575E30` with a bone name pushed first (`transformBone`, `steeringWheel`, `front_L_wheelStructure`,
  `lowerBracket_anim`). These are **rig bone handles, not positions**, so nothing needs shifting. Rail (`0x1027690`)
  and stairs (`0x1027390`) are mapped in P2. [verified]
- **Houseboat display transform** `Lot+0x444..+0x4AC`: `0xAB9C40` stores the boat id at `+0x460 / +0x464` and a flag
  at `+0x444`. The display is built on demand from the boat's transform. The houseboat lot frame lies off the map past
  max z (`0xC6ACB0`), so the range test skips it. [verified]
- **Sticker `+0x40`, pond lookup nodes `G+0x5C`, pond lookup `+0x8C..+0x9C` / `+0xB8`, pond terrain registration:**
  still inferred, all typed stores of the road network or pond list. EA's road reload `0xB7DC30` is the fallback.
  The vacated-range scan settles them. [inferred]
- **Flood `0x66CE10` after a chunk clear:** see R-3. It is safe for wrapped chunks that nothing refers into, and
  unsafe for references across the seam.
- **Apex / Remix history** lives in another process. A camera-cut signal is Apex's area. Visual only. [inferred]

## 2. Born-paged (part B)

### 2.1 What a skipped lot is

`Refusal` (`PagedLots.cs` 475-509) pages only unoccupied residential lots and community lots: no household, no
household property, no houseboat, no Sim on the lot, not near a household Sim or the camera, and no household or
routing reference. Every object is then checked one by one, which pins rabbit holes, urnstones and the like.
[verified source] Under born-paged the skip list comes from that check and is armed for the next load, and the
native skip works only in per-lot mode (world file, first visit; docs/036 §1). Under the relaxed save rule, a later
save writes the lot empty, so the save's world-level stream has no records for its objects. That removes docs/036
§2's transcoder problem for later loads. [inferred]

Born from a world file, nobody holds a reference to a skipped lot's objects yet, because world files carry no script
state for lots (docs/016 [verified 016]). The cross-reference loss that docs/007 tokens handle for pages written after
play does not arise at a first visit. [inferred]

### 2.2 B-1: world-start-only registries [med, fenceable]

These scan objects once at world start and are not told about objects added later:

| System | Where | Effect on a skipped lot | Fence | Tag |
|---|---|---|---|---|
| World-builder data (tombs, keystones, treasure) | `WorldBuilderData.StartupBegin` 232 (destroys duplicate data objects per lot), `StartupComplete` 260 (calls `LoadWorldBuilderData` on every `IHasWorldBuilderData`, then clears the key remap) | a paged-in object never gets its world-builder data, and the key remap is gone by then | pin lots with an `IHasWorldBuilderData` object (lot census by class name) | [verified] |
| Tomb rooms | `TombRoomManager.LoadWorldBuilderData` 110, `PostWorldStartup` 985 (table from every lot's markers) | the tomb is missing from `mTombRoomInfoTable` | pin lots with `TombRoomMarker`; or born-paged off in World Adventures worlds | [verified] |
| Future world | `CauseEffectService.PostFutureWorldLoadProcess` 633 (spawners repopulated, lots walked, sky effect objects destroyed) | a paged-in lot keeps its unswapped objects | born-paged off when `IsFutureWorld` | [verified] |
| About 40 per-class post-world-load fixups (`Crib`, `Counter`, `TV`, `ObjectSpawner`, `TreasureSpawnPoint`, `ParkingSpace`, `Vehicle`, `Mailbox`, `RoutingComponent`, `SeasonalLotMarker`, `ElevatorInterior`, `TubeElevator`, `HorseJump`, ...) | 43 methods, list in §5 | the fixup does not run for paged-in objects. Some spawn objects, so replaying them globally would spawn twice | replay per object after page-in, class by class; or pin lots holding those classes | [verified] list; per-class harm [open] |

The same gap exists for P1 page-in (I-036-2). It is a known list, not a hard stop.

### 2.3 B-2 / B-4: values cached from the empty lot [med, fenceable]

| Value | Where | Persisted? | Fence | Tag |
|---|---|---|---|---|
| Lot cost `mCachedCost`, from native `World.GetLotWorth` | `Lot.PostWorldLoad` 3957 computes it only when the cache is -1 (4036); the native call is at 3706 | **yes**, `mSavedData`. A world-file first visit starts at -1, so the empty lot's worth is cached | after page-in, recompute with `UpdateCachedValues` (Lot.cs 3654) | call chain [verified]; that `GetLotWorth` sums objects [open] |
| `mHasVirtualResidentialSlots` | `UpdateVirtualResidentialSlots` 5301, from `PostWorldLoad` | **yes**; false on an empty lot | pin lots with a `PublicRoomMarker` (shell lots, Bridgeport) | [verified] |
| Lot metrics (beds, fridges) | `GetLotMetrics` 6264, dirty flag; set dirty in a few callers only (`LotManager` 1374, `RoleManagerTask` 30, moving) | no (cache only) | `MakeLotMetricsDirty` after page-in | [verified] |
| Object caches | `CacheRoomObjects` 4247 (portal connection objects, built in `PostWorldLoad`) | no | `RefreshObjectCaches` after page-in | [verified]; refresh on object add [open] |

**B-4:** `RealEstateManager.GetPurchaseableLots` 687 and the moving dialog list vacant lots by `Cost`. A skipped
furnished house shows at land value, so a player could buy furniture for nothing. Buying it pages the lot in (it
becomes household property), but the price is already paid. Fence: the cost recompute above, or a cost carried in the
page and written back at skip time. [verified call sites; exploit inferred]

### 2.4 B-3: NPC housing decisions [low-med]

- Story progression move-ins (`MoveInHousehold.SupportsHousehold` 47, `MoveToLargerHouse` 40,
  `MoveToSmallerHouse` 39) use `CanSupportPopulation` and the bed count. An empty lot has no beds, so NPC households
  never move into skipped houses and town growth leans toward resident lots. A wrong decision, not a crash.
  [verified]
- Townie and service accommodation (`Household.FindSuitableServiceAndTownieAccomodations` 1918 over
  `AllHabitableShellLots`) reassigns virtual residents when shell lots lose their slots (B-2 row 2). Pinning shell
  lots fences it.
- Service Sims vanishing (`Service.FindLotForServiceNPCToDisappearInto` 372), trick-or-treat, NPC show and
  meta-autonomy venue picks (`MetaAutonomyManager.SelectTodaysUnpopularLots` 953) may target a skipped lot. A Sim
  routing there triggers page-in (`RouteLots` / `HurryReason`). [verified call sites; page-in on route
  verified source]
- Opportunities (`OpportunityManager.GetSetupObject` 4718 / 4768) and `Writing.AddBookToLibraries` 2477 skip objects
  that do not exist. A library on a skipped lot misses a newly published book: a small silent loss, fenced by pinning
  libraries or accepted. [verified]

## 3. Ruled out

| Item | Why | Tag |
|---|---|---|
| Car and bicycle body `+0xD4..+0xF4` | bone handles from `0x575E30`, not positions | [verified] |
| Houseboat display transform | id and flag; display rebuilt on demand; frame off the map | [verified] |
| Scene object location map | 64-bit id key, no float | [verified] key |
| Fire | `FireManager` does not walk all lots; fires start from objects on live lots | [verified grep] |
| Burglar | household lots only, which are never skipped | [verified 036 rules] |
| `EnsureLotObjects` creating mailboxes or trash cans on skipped lots | `EnsureAllLotObjects` has no world-load caller; the per-lot form runs on lot placement (`LotManager` 913) and in EditTown | [verified] |
| EA world-position constants | three, all specific to EA worlds and outside the window | [verified] |

## 4. Tests that settle the rest

| Test | Settles | Kind | Effort |
|---|---|---|---|
| T1: list every caller path into `0xC6B12F` / `0xAAC110`, and check SaveBracket covers each | R-1 | static | done, §7.1 |
| T2: count routing neighbour references across region seams in a stitched world's R | R-3 | offline parse | done, §7.2 (`tools/rt-seams.ts`) |
| T3: count-only stack scan on household Sims during ordinary play | R-2 (kill 9) | game job | 1 job |
| T4: heap-walk dry run over a slide, listing in-window hits by type | R-4 | build + game job | 2-3 h + 1 job |
| T5: round-trip byte compare of G, its trees, the cell table and the portal chunks | R-5 | game job | 1 job |
| T6: one-way slide, save, Atlas reload, vacated-range scan | R-1 | game job | 1 job |
| T7: is `World.GetLotWorth` native and object-summed? Compare a skipped lot with the same lot paged in | B-2 / B-4 | static + probe | static half done, §7.3 |
| T8: born-paged lot census of `IHasWorldBuilderData`, `TombRoomMarker`, `PublicRoomMarker` and the §5 classes on the test worlds (`tools/lot-census.ts`) | B-1 / B-2 pin list | offline | 30 min |
| T9: page in a skipped lot, then compare the §5 fixup state against an unskipped arm | B-1 | game job | 1 job |

## 5. Post-world-load scans (B-1 list)

Methods that read objects globally or walk every lot at world start (local decompile, `Sims3GameplaySystems` /
`Sims3GameplayObjects`, file and line): `Bed.PostLoadFixup` 443, `Crib.PostWorldLoad` 767,
`CookingProcess.PostWorldRecipeCheck` 555, `BarProfessional.PostWorldLoad` 675, `Counter.PostWorldLoadFixup` 370,
`PoolBar.PostWorldLoad` 267, `DigitalFishTank.OnPostLoad` 739, `FishTank.OnPostLoad` 1336,
`HoloGraphicPlantObject.PostLoadFixup` 16, `StereoCommunity.PostWorldInit` 404, `TV.PostWorldInit` 3204,
`HorseJump.PostWorldLoadStartup` 1316, `MinorPetBirdLarge.PostWorldInit` 1280, `BuffetTable.PostLoadFixup` 620,
`TimePortal.PostWorldInit` 2093, `VelvetRopes.PostWorldLoad` 1145, `ClothingPedestal.PostLoadFixup` 1200,
`KeystonePanel.PostWorldLoadAdventureFixup` 215, `GameStates.PostLoadEditTownFixup` 2351,
`ObjectSpawner.PostWorldInit` 330, `Sim.Startup` 53330, `TombRoomManager.LoadWorldBuilderData` 110 and
`PostWorldStartup` 985, `Mailbox.OnPostWorldLoad` 2366, `RoutingComponent.PostWorldLoad` 1140,
`BuyModeSuite.PostWorldFixup` 1069, `SeasonalLotMarker.PostWorldLoad` 1172, `TreasureSpawnPoint.PostWorldInit` 245,
`TubeElevator.PostWorldInit` 573, `ElevatorInterior.PostWorldLoadFixup` 937, `Scrap.PostLoadWorldFixup` 203,
`BikeRack.PostWorldLoadFixup` 53, `IceCreamTruckManager.Startup` 103, `MooringPost.PostWorldLoadFixup` 41,
`ParkingSpace.PostWorldLoadFixup` 25, `Vehicle.PostWorldLoadFixup` 615, `CauseEffectService.PostWorldInit` 389 and
`PostFutureWorldLoadProcess` 633, `WorldBuilderData.StartupBegin` 232 and `StartupComplete` 260; also the build, buy
and blueprint mode `Startup` lot walks (UI only).

## 6. Claims

| Id | Claim | Tag |
|---|---|---|
| V-038-1 | The car and bicycle body slots `+0xD4..+0xF4` (writes `0x855942`, `0x8566D8`) hold rig bone handles from `0x575E30`; the body factory `0x956850` makes six kinds | [verified] |
| V-038-2 | `LockedOp_Save 0x8293D0` calls `RTData_Save 0x66CC30`; the callers are `0xC6B12F`, `0xC6BD27` (world) and `0xAAC110` (lot) | [verified] *[Corrected §7.1: call sites `0xAAC2BF`, `0xC6BE75`, `0xC6B1FA`; see V-038-10]* |
| V-038-3 | The scene object location map key at `0x7020A6` is a 64-bit value tested against 0 with no float math | [verified] |
| V-038-4 | P2's Rd walk covers `Vector3` instance fields of `GameObject` classes only (`Rebase.cs` header, `Walk`) | [verified source] |
| V-038-5 | `CarNpcManager.mTargetMatrix` (`Matrix44`, `pos` row is a world position) is the one gameplay `Matrix44` field besides `Lot.mWorldToLotTransform` | [verified grep] |
| V-038-6 | `Lot.PostWorldLoad` caches the lot cost from `World.GetLotWorth` only when the cache is -1, and sets `mHasVirtualResidentialSlots` from the lot's objects; both live in `mSavedData` | [verified] |
| V-038-7 | Story progression move-ins require beds (`CanSupportPopulation`, bed count), so empty lots are never chosen | [verified] |
| V-038-8 | `EnsureAllLotObjects` has no world-load caller | [verified grep] |
| V-038-9 | `WorldBuilderData.StartupComplete` runs `LoadWorldBuilderData` once over the objects that exist then, and clears the key remap afterwards | [verified] |
| I-038-1 | Seam records of the kept column can refer into the dropped column, which makes the count-0 trick unsafe there | [inferred]; T2 *[Verified §7.2: V-038-13]* |
| I-038-2 | The native world save writes routing data and transforms as they sit in memory on every `.sims3` / `.nhd` write | [inferred from s3 docs/60]; T1 *[§7.1: verified for R; rest inferred]* |
| I-038-3 | `World.GetLotWorth` sums the lot's objects | [open]; T7 *[Verified §7.3: V-038-14]* |
| I-038-4 | A first-visit skipped lot has no outside references to its objects, so born-paged has no token problem there | [inferred] |
| I-038-5 | The script positions outside `GameObject` instances are all reachable by a GC-heap block walk | [inferred]; T4 |

## 7. Static settling pass: T1, T2, T7 and the integer keys (2026-11-26, later the same day)

Static only, during a game chain: capstone 5.0.7 and a rel32 / absolute-reference scan of `.text` on the Steam 1.67
copy, the s3 symbol table `tools/ghidra/symbols/ts3w-1.67.symbols.csv`, the local script decompile (line numbers of
that decompile, no code quoted), the NRaas source clone (read and cited only), `mods/atlas/src/SaveBracket.cs` on
Atlas main (`8ba8e90`), and the new offline counter `tools/rt-seams.ts` on world copies under s3 `game-copy/worlds/`.
No Ghidra run. EA 1.69 not checked.

**Verdict: no new hard stop.** SaveBracket covers R-1 for every disk save of a game. R-3 is real (references cross
the seam) and our own compaction fixes it. B-2 is confirmed (`GetLotWorth` sums objects). Each integer key has a
method. Two new items: R-6 (EA's whole-world routing rebuild replaces the rebased graph) and R-7 (the terrain cell's
integer x / z is both a resource key and a road cell coordinate).

### 7.1 T1: every path to the native routing save

**Correction to §1.1 and V-038-2:** the call sites of `LockedOp_Save 0x8293D0` are `0xAAC2BF`, `0xC6B1FA` and
`0xC6BE75`, not `0xC6B12F` / `0xC6BD27` / `0xAAC110`. `0xAAC110` is `Save_WritePackage`, the whole `.sims3` package
write, not a lot save. `RTData_Save 0x66CC30` has one caller, `0x8293EF` in `LockedOp_Save`, under the routing lock
`world+0x918`. Neither function has an absolute reference. [verified xref scan]

| Call site | Function | Reached from | Writes | SaveBracket |
|---|---|---|---|---|
| `0xAAC2BF` | `Save_WritePackage 0xAAC110`, after `RoutingWorld_Save 0x834FC0` | only `0xAB12AF` in `Save_Native 0xAB1030`, whose only caller is `IC_LoadSaveManager_SaveGame_Impl 0x742A50` (`0x742A95`) | R into the save package | yes (list below) |
| `0xC6BE75` | `WorldManager_LotRebuildCaller 0xC6BCC0`, only when the world dirty byte `WM+0x46` is set | (a) `World_Save 0xC6D460` (`0xC6D529`), whose only caller is `0xAAC320` in `Save_WritePackage`; (b) `IC_World_BuildRoutingDataImpl 0x78AE40` (`0x78AE5D`) | EA's **whole-world rebuild** of R (`RoutingWorld_BuildWorldRoutingData 0x8349C0`, called at `0xC6BE53`), then R into the package it is given: the save in (a), the world base package `WM+0x84` in (b) | (a) yes; (b) no |
| `0xC6B1FA` | `0xC6B090` (terrain blend maps `0xC2C740`, then R) | only through vtable slot `0x10788C4` (method `0xC6CC20` of the interface whose name string `WorldUserDataLoadSave` sits just before it) | world file | no |

`WM+0x46` is set by `0xC645F0`. Its callers are `IC_World_BulldozeLotImpl` and `IC_World_DeleteHouseboatLotImpl`
(both through `0xB04AF0`), `IC_World_CreateHouseboatLotImpl` (`0x792E5B`) and a user-tool path (`0xD41B0E`). It is
cleared at `0xC6C072`. [verified] That `0xC6CC20` is the body of `LoadSaveManager.SaveWorld` (IC `0x743680`, which
queues a task) is [inferred] from the interface name and the terrain writes.

Managed entries [verified, decompile file:line]:

- **SaveGame** (SimIFace `LoadSaveManager.cs` 175, ScriptCore `LoadSaveManager.cs` 128, travel flag false) goes
  through `OptionsModel.SaveGame` (`OptionsModel.cs` 511, native call 1109). Its callers: menu save (`OptionsMenu.cs`
  172), Save As (`PuckCommon.cs` 452, 465), quit (`OptionsModel.cs` 566), prompted save and quit
  (`InWorldState.cs` 758, 804, 814), exit to the main menu (989, 1031), autosave (`AutoSave.cs` 81), forced-name save
  (`LiveModeState.cs` 221), Passport (`Passport.cs` 926, `PassportModel.cs` 287) and Move to world
  (`MovingWorldUtil.cs` 185, 187). NRaas Saver (`NRaasSaver/Saver.cs` 347) and Traveler (`NRaasTraveler/Traveler.cs`
  239) also go through `OptionsModel.SaveGame`.
- **SaveTravel** (ScriptCore 133, travel flag true): `GameStates.SwitchWorlds` (`GameStates.cs` 1643, 1678: vacation,
  home, university and future travel), `EditOtherTownSwitchWorlds` (1785), NRaas Traveler (`GameStatesEx.cs` 1599,
  1716).
- Both reach native code only through the SimIFace forwarders that SaveBracket swaps (`SaveBracket.cs` 66-67). So
  every disk save of a game passes the bracket: menu, Save As, autosave, quit save, Move to world, Edit Other Town,
  every travel type, NRaas Saver and Traveler. A mod that called the ScriptCore instance directly would bypass it.
  The NRaas source has no such call. [verified source]
- **Not bracketed:** `World.BuildRoutingData` (SimIFace `World.cs` 3027) from `EditTownModel.UpdateRoutingData` (727)
  and `UpdateRoutingDataAndUnloadHeightMap` (740), and `LoadSaveManager.SaveWorld` from `OptionsModel.cs` 961, which
  runs only when `World.IsEditInGameFromWBMode` is true (world-builder edit in game). CAW is a separate program.
- Lot export (`DownloadContent` ExportLot\*, travel bins, `SaveTravelSim`) never reaches `0x8293D0`: only the three
  sites above exist. [verified xref]

What the save takes from memory: R as offset table plus record area (s3 docs/99 §1.1) [verified 99]. Object records
(`0x939220` in `Lot_SaveObjectGroup 0xC6F520`) and the script state (`0x937100`, Mono persistence of every managed
field, `Vector3` included) are written from live state [call chain verified s3 25 §1; field forms inferred]. I-038-2
is verified for R and stays inferred (strong) for the rest.

**Design: save in window coordinates, keep the window in the sidecar, shift nothing on write or on load.**

- *Shift back on write* works for R alone: undo the offset-table rotation in a wrapper of the call at `0x8293EF`. It
  does not work for object records or the script state without decoding Mono's persistence stream and every native
  object record. Rejected.
- *Chosen:* the save holds window coordinates as they are in memory. A SaveBracket Post handler runs on result 0 and
  writes the window to the sidecar: the grid column and row of slot 0, the region in each slot, the slide epoch and
  the §7.2 stash. The seed Post at order 40 uses the same pattern. At load, Atlas reads the sidecar before the native
  world load and puts the same regions in the same slots. The hook is the entry of `WorldManager_LoadWorld 0xC6CF80`,
  call sites `0xAABE33` and `0xC6D9E8`. s3 `[LoadProf]` already wraps those call sites, so the Atlas hook composes
  with it rather than adding a second entry detour. The save's positions, R, lot matrices and lot hash keys are then
  right as written, so **nothing is shifted at load**. Later moves are ordinary live slides. The cell keys at world
  init follow the slot's region (§7.4).
- *Hooks:* gate order 20 "rebase" (already reserved, `SaveBracket.cs` 18) refuses `SaveGame` with `kRefuseCode` while
  a slide is between slices. A travel save cannot be refused, so a Pre handler of the rebase lane finishes or rolls
  back the open slide before EA's body runs. Save and slide both run on the sim thread, so there is no lock wait.
- *Unbracketed paths:* window mode stays off in world-builder edit-in-game mode, and slides are refused while Edit
  Town is open. After any `WM+0x46` rebuild (in a save or in Edit Town), the §7.2 seam pass and EA's flood run on the
  new R before the next slide (R-6).
- *No-mod load:* wrong, because window coordinates do not match the base world's slots. This is allowed only under
  the relaxed save rule with block or switch format, as §1.1 point 2 already says.

**R-1 verdict:** not a hard stop. Still open: T6 (one game job: slide, save, reload with Atlas, vacated-range scan).

### 7.2 T2: routing links across region seams

- Layout [verified s3 99 §1.3]: a packed reference holds a 10-bit waypoint index and chunk steps dx, dz in -3..+3. A
  link reaches up to 3 chunks (96 m), so links cross chunk borders by design. The flood `0x66CE10` and A* `0x67659B`
  decode them with no bounds or count check (V-022-61).
- Counter: `node tools/rt-seams.ts <file.world> [--region-chunks 64] [--json]` (self-check: `--self-check`). It decodes
  R through s3 `tools/rtdata-decode.ts` and counts references whose source and target lie in different 64-chunk
  (2048 m) regions. A memory image dumped in the version-2 file form works the same way. [measured, offline]

| World copy | R | References | Crossing x / z | Source waypoints | Max depth |
|---|---|---|---|---|---|
| `AtlasCawStitched_4096` (2 x 2 regions, R built by CAW) | v2, 128 x 128 | 131,926 | 0 / 120 | 101 | 2 chunks |
| `AtlasCawFlat_4096` | v2, 128 x 128 | 18,164 | 100 / 78 | 176 | 2 chunks |
| `AtlasStrip_8192` | v2, 256 x 256 | 18,164 | 100 / 78 | 176 | 2 chunks |
| `AtlasP0_8192` | v2, empty R | 0 | - | - | - |
| Sunset Valley, Bridgeport, Isla Paradiso, Great Sunset Valley, Setra (one region each) | 64 x 64 | 157,482-318,416 | 0 / 0 | 0 | none leaves the map |

Every crossing reference lands on an existing waypoint, with edge byte 7 and waypoint types `0x10` / `0x11` / `0x13`.

- **I-038-1 is verified** for any R built as one graph over more than one region: CAW-built multi-region worlds, and
  EA's runtime rebuild `0x8349C0` of the live window (§7.1). An R built for one region alone has none. After a slide
  the kept column holds about 100-200 references into the dropped column per 4096 m seam, from waypoints at most 2
  chunks from the seam (bound 3). Left alone, they decode into whatever the rotated chunks hold: a wrong colour, or
  a path through a place that is gone. No crash is expected, because the record area is contiguous [inferred, as
  §1.2].
- **Rewrite** (our code, on the sim thread, while the slide holds `world+0x918`): before the rotation, walk the 3
  chunk columns on the kept side of the seam (384 chunks for a 4096 m column). In each record, drop every reference
  whose target chunk is in the dropped column. Compact the refs and edge bytes inside the record: n falls, the record
  keeps its offset, and the freed bytes become slack at its end. Stash (chunk, waypoint, slot k, ref, edge byte).
  When the same region re-enters, its records come back in the same order from its region data [inferred], and the
  stash is written back into the slack. Then EA's flood runs as P2 plans. The stash goes into the sidecar with the
  window (§7.1).
- If an EA rebuild (R-6) renumbered the kept column, the stash is stale. Then set `WM+0x46` and let EA's
  whole-window rebuild reconnect the seam (the cost of `0x8349C0` is not measured). `RTData_Save` writes the record
  area as one block, so slack and compacted records save and load as they are [verified 99 §1.1 for v2].
- **R-3 verdict:** real, fixable, not a hard stop. Effort: 1-2 h build plus the T5 round trip.

### 7.3 T7: what `World.GetLotWorth` counts

- `IC_World_GetLotWorth 0x7881A0` finds the lot (`WorldManager_FindLotByIdTyped 0xC62D40`) and tail-jumps to
  `0xACBD10`. That function goes to `0xAC6D90` when `lot+0x2E8` is 0 and the holder at `lot+0x298` has an empty list
  (`+0x120` = `+0x124`), and to `0xABB390` otherwise. [verified branch; what `+0x2E8` and `0xABB390` mean is open]
- `0xAC6D90` [verified] works in two parts:
  - Objects: when the dirty byte `lot+0x334` is set, or the stamp `lot+0x338` differs from `[0x11CDDA8]`, it walks the
    lot's objects (count `0xC6E2F0`, item `0xC6E300`, record `0xB01770`) and skips objects with bit 6 or 7 of
    `+0xD0`. It sums each object's value (`0xB036E0`) into `lot+0x32C`; objects with bit 1 of `+0xA8` also go into
    `+0x330`.
  - Land and building: when `lot+0x328` is set, it rebuilds the land term into `lot+0x324`: width x depth
    (`lot+0x174` x `+0x178`) x the price per tile `[0x1182EF0]` (set up by `0xAB24D0`), plus the parts at `lot+0x298`
    (`0xB4CC40`), `+0x290` (`0xA8FD20`) and `+0x2CC` (`0xA77AB0`), and a walk over `+0x2A4`.
- `MarkLotWorthDirty` (IC `0x788170` -> `0xAB2400`) sets `+0x328`, `+0x334`, `+0x33C` and `+0x33D`.
  `GetEmptyLotWorth` (`0xAB56F0`) starts with the same land term.
- **So lot worth = land + building parts + the sum of the objects' values.** The native lot caches it behind dirty
  bytes. Script caches it as `Lot.mSavedData.mCachedCost` (`Lot.cs` 3705-3706: mark dirty, then read), which is saved
  (V-038-6). The script value is refreshed only by `PostWorldLoad` when it is -1 (4036), and by `UpdateCachedValues`
  from build/buy exit (`LotManager.cs` 1503), Edit Town (`EditTownModel.cs` 1109, 1351, 1922, 2009) and bin
  placement (`BinCommon.cs` 593). [verified grep]
- Whether the native cache fields reach the save is open. The dirty bytes make a load recompute anyway [inferred].
- **I-038-3 is verified; B-2 / B-4 are confirmed.** On a skipped lot's first visit, the cached worth leaves out the
  objects (and whatever building parts the skip removed), and that value is saved. The fence is unchanged: call
  `Lot.UpdateCachedValues()` after page-in.

### 7.4 Integer-keyed positions

**Terrain cell key. Correction to §1.3:** `0xC2EDF2` is in `0xC2ECA0`, the world-init cell loop. It is called from
`0xC2EFE0` / `0xC2F000`, both from world init `0xC622D0` after `TerrainData_ctor`. It walks the cell list at
`+0xAC..+0xB0` and builds the instance z << 16 + x for type `0x033B2B66`, once per load. [verified] The keys built
during play come from the cell object's own integers, x at `+4` and z at `+8` [verified]:

- `0xC8035E..0xC8036B` in `0xC80300` (caller `0xB893FB`): type `0xAE39399F`, level in the high dword (`0x10000`),
  passed to `0xC7EDB0`;
- `0xC83D70..0xC83D7F` in `TerrainChunk_BuildHeightFieldShape 0xC83D00` (17 call sites): type `0xAE39399F`.

`0xC83D00` passes the same `+4` / `+8` to the road network queries `0xB7F640`, `0xB79E90`, `0xB78AA0` and
`0xB79EF0` as world cell coordinates [verified]. This is **R-7:** the cell's x / z is both a world position and a
resource key. Shifting it fixes the road queries and breaks the key; leaving it fixes the key and breaks the road
queries.

- *Method:* S on cell `+4` / `+8` together with the rest of the cell, and I at the two play-time key builds: replace x
  and z by the cell's source key (its instance in its region data), read from a per-slot side table. When a load
  restores a window (§7.1), the same I applies at `0xC2EDF2`.
- *Sites:* `0xC8035E` (two 3-byte loads, 6 bytes) and `0xC83D70` / `0xC83D7A` (3-byte loads around the shift), as
  call-site detours that re-run the moved instructions. No ts3native site sits at these addresses (s3
  `tools/hook-sites.ts` list), and s3 docs/68 lists none [verified grep]. S3SS, S3PP and Apex sites were not checked
  beyond docs/68.
- *Open:* other readers of the two types were not read: `0xC274A0` (world-builder layer), `0xC30860`, `0xC64ED0`,
  `0xC302D0..0xC317E0` and `0x67DCC0..0x67EE90`.

**Water and footprint grid G** (layout from s3 docs/100 §2; Δc = 64 chunks and Δcell = 512 cells for a 2048 m slide):

| Map | Key; value | Method | Tag |
|---|---|---|---|
| `shorelineMap +0x2C` (tree) | R `chunk << 16 \| waypoint`; body id and cells | erase the dropped column's entries (EA's erase), then subtract Δc << 16 (x slide) or Δc · w << 16 (z slide) from every remaining key in place. A uniform shift keeps the tree order, so nothing rebalances. S on the payload cells. The §7.2 compaction keeps waypoint indices, so the keys stay valid | layout [verified 100]; order argument [verified arithmetic]; node key offset [open] |
| `reverseShorelineMap +0x48` (tree) | body id; cells | S on the payload | [inferred] |
| `lotInternalShorelineMaps +0x64` (tree) | lot id; (land cell, water cell) list | S on the cells | [inferred] |
| `blockedNodeMap +0x35C` (hash) | cell index; count | re-key: move each node to bucket (key + Δcell) mod bucket count (`+0x364`), no allocation | node layout [open] |
| `highCostFootprints +0x7D0` (tree) | (owner id, footprint id); cell list | S on the cell lists | [inferred] |

Cell indices in G are linear (z · W + x) [inferred], so a slide moves them by Δcell (x) or Δcell · W (z). The
entering column's shoreline entries come only from EA's whole-world builder `0x66FD00` (s3 100 §3 step 8). A
per-column build of our own, or a whole rebuild, is still open. Until then, boats and swimming at the new column's
shore are missing. That is not a hard stop. Houseboat lots sit off the map (§1.7), outside the window.

### 7.5 New items and claims

| Id | Item | Feature | Kill likelihood | Fence |
|---|---|---|---|---|
| R-6 | EA's whole-world R rebuild (a save with `WM+0x46` set, or Edit Town `BuildRoutingData`) replaces the rotated table, the count-0 chunks and the compaction | rebase | low-med | rerun the §7.2 pass and the flood after it; refuse slides in Edit Town |
| R-7 | terrain cell `+4` / `+8` is both a road cell coordinate and a resource key | rebase | low | S plus I at `0xC8035E` / `0xC83D70` (§7.4) |

| Id | Claim | Tag |
|---|---|---|
| V-038-10 | `LockedOp_Save 0x8293D0` has exactly three call sites: `0xAAC2BF` (`Save_WritePackage`), `0xC6BE75` (`LotRebuildCaller`, only with `WM+0x46`) and `0xC6B1FA` (world-file save `0xC6B090`). `RTData_Save` is called only at `0x8293EF` | [verified] |
| V-038-11 | Every managed game save (menu, Save As, autosave, quit, Move to world, Edit Other Town, all travel, NRaas Saver and Traveler) reaches native code only through SimIFace `LoadSaveManager.SaveGame` / `SaveTravel`, which SaveBracket swaps | [verified source] |
| V-038-12 | A save with `WM+0x46` set rebuilds R from scratch (`0x8349C0`) before writing it. `WM+0x46` is set by bulldoze, houseboat create and delete, and a user-tool path | [verified] |
| V-038-13 | A CAW-built multi-region R has 100-200 references across each 4096 m region seam, with sources at most 2 chunks deep; one-region worlds have none | [measured, `tools/rt-seams.ts`] |
| V-038-14 | Lot worth = land (tiles x price) + building parts + the sum of object values, cached behind the dirty bytes `lot+0x328` / `+0x334` | [verified] |
| V-038-15 | Play-time terrain cell keys are built at `0xC8035E` and `0xC83D70` from cell `+4` / `+8`, which `0xC83D00` also passes to road queries. `0xC2EDF2` is the init loop only | [verified] |
| I-038-6 | `0xC6CC20` (interface `WorldUserDataLoadSave`) is the body behind `LoadSaveManager.SaveWorld` | [inferred] |
| I-038-7 | A re-entering region's records come back in the same order, so the §7.2 stash fits back into the slack | [inferred]; T5 |
| I-038-8 | G cell indices are linear (z · W + x) | [inferred]; T5 |

V-038-10 supersedes V-038-2 (wrong call-site addresses). §7.2, §7.1 and §7.3 settle I-038-1, I-038-2 (for R) and
I-038-3.
