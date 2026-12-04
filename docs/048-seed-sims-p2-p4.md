# 048. Seed-only far Sims P2-P4: looks pool, shadow households, save gate (2026-11-27)

Built offline on branch `feature/seed-sims-p2-p4-1127` (from main 212e136, Atlas 0.3.15). The design is
sims-3-modernization docs/361 (§1.3 promotion, §2.3-2.4 saves and the no-mod contract, §3.1 looks pool, §6.1 phases,
§6.4 S1 conditions C1-C5, §6.5 C6). P1 (generator `G`, sidecar) is on main since 0.3.8. Nothing here has run in the
game: the mod builds against the Steam 1.67 script assemblies, the asi builds, the selftests pass, and the two queues
pass `--dry-run`.

## 1. What was built

| Phase | Switch ([Regions], default 0, each needs SeedSims=1) | Code | Checked |
|---|---|---|---|
| P2 bake | `SeedLooksBake` | `SeedLooks.Bake(perSlot)` (harness): `perSlot` Sims per life stage and gender with `Genetics.MakeSim` (EA's random generator, authoring only) in one homeless household; one log line per outfit key | compiles; queue `atlas-seed2-bake-1127` |
| P2 tool | - | `tools/looks-pool.ts build`: the last bake block of `atlas.log` + the scratch save -> `<name>.looks.package` (outfits under `PoolInstance(pg, bucket, index, cat)`, index text resource `0x0333406C` at `IndexInstance(pg)`) | self-check (synthetic save and log: dense indices, dropped entries and categories, one type and group, only the last block); golden keys equal to the C# ones |
| P2 reader | - (on with SeedShadow or SeedLooksBake) | `SeedLooks.Open(pg)` at load reads and checks the index; `Outfit(member, cat)` loads `new SimOutfit(key)` | `SeedRules` selftest (index round trip, refusals, pick) |
| P3 | `SeedShadow` | `SeedSims.Shadow(live)` (harness): `G` on the free slot farthest from the household's home (>= 400 m); `SeedHouse.Create` (C1, C2, C4); hourly `SeedHouse.Pass` in live mode: far (200 m from every household Sim and the camera) -> evict test -> `Evict` (C3, EA's emigration sequence) or `Promote`; `SeedSims.Leak` (C5) | `SeedRules` selftest (evict verdicts, far test, shadow pick); queue `atlas-seed2-p3p4-1127` jobs 1-2 |
| P4 | `SeedSave` | gate order 40 (`SeedRules.Gate`: refused while an evicted household's dispose is pending, C6, or a household Sim stands outside the world, N1); Pre handler order 40 (`SeedHouse.PreSave`: every transient household promoted, relationships to a generated id outside the save stripped, N2); born-paged lots (docs/036) joined as virtual-only slots; `SeedSims.Virtual(id)` | `SeedRules` selftest (gate, relationship action, virtual lookup); savebracket selftest; queue jobs 3-7 |

Native seed version 2 (`native/atlas/seedsims.cpp`) reads the three switches back (`Switch("SeedShadow")` etc.) and logs
`atlas:seed native switches SeedLooksBake=.. SeedShadow=.. SeedSave=..`; the script start line ends in
`looksBake=.. shadow=.. save=..`. SeedSims 0.2.0-seed2 (0.2.1-seed3 since 2026-12-04: G-542, G-547; 0.2.2-seed4: `SeedShell`, G-543).

## 2. P2: looks pool

- Bucket = life stage x gender (14). Categories: Everyday, Formalwear, Sleepwear, Swimwear, Athletic (bit c of the
  mask). A member's entry is `looks % count[bucket]` (looks is `G`'s draw, 0..511). An empty bucket or a missing
  Everyday outfit means no create: a generated Sim is never built with EA's random CAS.
- Keys: instance = `SeedCore.Fnv` of `atlas:looks:pg<pg>:b<bucket>:<index>:<cat>`, type and group of the baked outfits
  (one of each, written in the index). Index text: `atlas-looks 1 pg=1 type=<8 hex> group=<8 hex>` then
  `b<k> <count> <mask>` for all 14 buckets; refused whole on any bad line, another pg, a newer index version or a
  missing bucket. Its hash is logged at load (`atlas:seed looks pool pg=1 ok entries=N hash=..`).
- The pool package holds EA-made outfit data: it goes in the creator's Mods folder and game-copy, never in git.
- Determinism: the pool is fixed per pg by the authoring rule (an entry is never edited; a new pool is a new pg,
  docs/361 §3). **G-542 built 2026-12-04 (offline, not run):** the sidecar world line carries the index hash of the
  pool the world was first saved with (`"lk":"<16 hex>"`, file version 2, min still 1: a version-1 reader skips the
  field and a version-1 file reads as "not recorded"). The hash is identity like the seed: kept on a stale stamp, never
  replaced once recorded (`SeedRules.LooksToWrite`). At load `SeedRules.LooksCheck` compares it with the open pool; a
  different pool under the same pg logs `atlas:seed looks pool SWAPPED ... recorded=.. package=..` and is closed until
  the next world load (`SeedLooks.Refuse`), so nothing is created with another look. `State()` gives `looksSwapped`
  and `looksRecorded`. SeedSims 0.2.1-seed3 (queue rules that name `0.2.0-seed2` change at the repin).

## 3. P3: create, go-far, evict or promote

- **Create** (docs/361 §6.4 C1, C2, C4): pool Everyday outfit -> `new SimDescription(outfit)`; our own
  `IsSimDescriptionIdUnique(id)` before the setter, then `MakeUniqueId()` must return the id of `G` (else
  `idClash`, create undone); names, zodiac from the id, other categories, traits by `TraitNames` name (a missing one
  counts `traitMiss`), `AddSilent` + `OnHouseholdChanged`, `Relationship.Get(a, b, true, false)` for every pair, the
  tree inside the household (marry, children, siblings, elder parent), occupation by `OccupationNames` name, then
  the spec's level (G-543, below), funds, `Lot.MoveIn`; `live = 1` also instantiates every member on the lot. The household telemetry
  id (EA's one draw per `new Household`) is overwritten from the lot seed. The allergy draw is left forgettable (C2).
- **Far** (`SeedRules.IsFar`): every member (Sim object, else the lot) farther than 200 m from every household Sim
  and from the camera target; a distance that cannot be read counts as near.
- **Evict test** (`SeedRules.Verdict`, order fixed): household or ever household, selected, unknown scope (no active
  household, or a holder that cannot be read), an outside relationship (either direction of
  `Relationship.sAllRelationships`, the other side not transient; a partner outside), an inbound reference (role,
  academic career), a protected mini record (L1), occult or ghost, pregnant, funds outside half to double the
  generated funds, then the durable set: one line per member (id, names, stage, gender, visible traits sorted,
  occupation), equal to the spec it was created from or to `G` now. Any line promotes the whole household.
- **Evict** (C3): mini record removed, genealogy cleared, outfits cleared, then EA's emigration sequence (move out,
  destroy Sim objects, remove and `Dispose(true, false, false)` each description: no mini record added) and
  `Household.Destroy`. The household stays pending until its deferred dispose has left `Household.sHouseholdList`
  (C6). Weak references to every evicted description and household: `SeedSims.Leak` counts the live ones after a full
  collection (`evictLeft`, C5; harness only, it calls `GC.Collect`).
- **Promote**: the household is no longer tracked. A lot with an EA household is never a slot, so every later load
  leaves it to EA (P1 rule).
- Session only: the transient list, pending list and weak references are dropped at quit; nothing is saved.

## 4. P4: save gate, pre-save audit, joins

- **Gate** (order 40, normal saves only): `evict-pending N` or `sim-outside-world N` refuses with
  `SaveBracket.kRefuseCode` (EA's save-failed dialog). A travel save cannot be refused: logged as
  `travel-unrefusable`, counted. Outside the world = a placed household Sim with a NaN position or more than 1 m past
  the terrain extents read at that save (`World.GetTerrainExtents()`, `SeedRules.OutsideWorld`; G-547, 2026-12-04: no
  fixed box, so a region world, a world past 8192 m or a slid window is judged by its own bounds). Extents that cannot
  be read judge NaN only and log one `terrain extents unread` line [built offline, not run].
- **Pre-save** (order 40, before EA's body): every transient household still listed is promoted (`why=save`): it is in
  this save, so it is EA's from now on (docs/361 §2.3 "near or failed: promoted"). An evict cannot run here: its
  dispose needs a script tick (C6), so far households are evicted only by the hourly pass. Then every relationship
  whose generated side is in no household is stripped and counted (`relStripped`, must stay 0; N2 last resort).
  "Generated" here is `SeedRules.StripScope` (G-252, 2026-12-04): bit 0 set **and** an id that a create of this
  session set (`SeedHouse.sMade`). Until then bit 0 alone decided, so a Sim with an odd id and no household that we
  never made (a dead relative, a Sim from another mod) would have lost its relationships at every save if C4 does not
  hold for its id. EA ids, and every id we did not create, are never touched.
- **Id census** (G-252): each load logs `atlas:seed ids world=.. ids=N odd=M`. On a save never run with SeedShadow M
  must be 0: `SimDescription.MakeUniqueId` takes ids only from `DownloadContent.GenerateGUID` [verified, decompile],
  whose native generator `0x7CFC00` leaves bit 0 clear [s3 docs/361 §6.4, bit layout read]; ids in shipped worlds,
  library Sims and other mods' Sims are unproven until this count is read. After a promote M also counts our own Sims.
- **Born-paged lots** (docs/036): their ids join the slot list as virtual only (never created; answered by
  `Virtual`). The P1 population hash keeps covering the resident slots only, so the regen compare is unchanged.
- **Virtual record**: `SeedSims.Virtual(id)` gives lot and slot of a generated id at the current tick (bit 0 clear =
  EA's, never ours). The `SimDescription.Find` miss hook of s3 docs/359 that should call it is not on this line
  (G-546); `findMiss` counts hits.
- **Save matrix** (queue `atlas-seed2-p3p4-1127`): normal save with a transient household, the save loaded without
  Atlas (plain EA load and save), reloaded with Atlas (status ok, regen match), sidecar deleted (new seed, nothing
  lost), travel save (France and back). Not covered yet: autosave, save-as under a new name with a transient
  household, a no-mod load of a save with a promoted household that had Sim objects (G-548).

## 3a. Career level at create and in the durable set (2026-12-04, G-543, offline, no game run)

**EA's promotion path, read in the Steam 1.67 decompile [verified].** `Career.PromoteSim()` sets `ShouldPromote` and
calls `PromoteIfShould()`. That method: at a fork (`CurLevel.NextLevels.Count` above 1) asks the player when the Sim
is selectable and otherwise takes `RandomUtil.CoinFlip()`; pays `GivePromotionBonus()` into the family funds for a new
highest level; gives reward objects (`GivePromotionRewardObjectsIfShould`, a random pick where a level has several);
then `SetLevel(level)` and `OnPromoteDemote`. `SetLevel` (protected virtual, 11 careers extend it) is the part that
sets the level: outfit, work alarms, performance reset, highest level, boss check, level skills for a Sim that is not
selectable. EA's own "create at level N" is the world-builder import (`CharacterImportOnGameLoad`): acquire the
occupation, then `PromoteSim()` once per level; story progression (`PromoteDemote`) calls `PromoteSim()` too. There is
no public call that sets a level without the coin, the bonus and the rewards.

**Built.** After `AcquireOccupation`, `SeedHouse.Level` walks `CareerLevel.NextLevels` from the first level to the
spec's level and calls EA's `SetLevel` once on the level reached (reflection, because it is protected). At a fork it
takes `SeedRules.Branch(member id, count)`, the id's bits above bit 0: no draw from EA's generator, the same branch in
every session. No bonus, so the funds stay in the generated band; no reward object. A failure leaves the level EA gave
(`levelMiss` in the state). The spec kept for the household then holds the level that was reached.
`SeedRules.MemberLine` ends in `<career>:<level>` (`None:0` without one), from the spec and from EA's objects alike: a
promotion or demotion by EA afterwards is a durable change, the household is promoted, never evicted.

No new switch: all of it runs only inside `SeedShadow=1` (default 0). SeedSims `0.2.2-seed4`.
[inferred: `SetLevel` on a description without a Sim object is safe; `AcquireOccupation` runs the same method for
level 1 on the same description. Game check: the P3 queue, `careerMiss` and `levelMiss` 0, one member's
`Occupation.CareerLevel` equal to the `career=X:N` of the lot line.]

## 4a. Shell lots as EA uses them (2026-12-04, `[Regions] SeedShell=0`, offline, no game run; G-247, owner question 6)

**Vanilla, read in the Steam 1.67 decompile [verified].**

| Question | EA's code | Answer |
|---|---|---|
| What is a habitable shell | `Lot.HasVirtualResidentialSlots`: a residential lot whose saved flag `mHasVirtualResidentialSlots` is set (at least one `PublicRoomMarker` on the lot); `LotManager.AllHabitableShellLots` lists them | an apartment building |
| How a new household gets one | story action `CreateHousehold.Execute`: instantiate the household (maybe a pet), then `Household.FindSuitableVirtualHome()`. Only a townie household (no home lot), only shells; no shell: return. A weighted draw: per shell a penalty of 1 per filled virtual slot (`VirtualSlotsFilled` = virtual households + virtual single Sims) plus a penalty for the distance between the shell's rank and the household's rank by funds; weight = largest penalty - own penalty + 1. Then `Lot.VirtualMoveIn(household)` and `Lot.PlaceInNPCDoor(household)` | a virtual resident, never the unit's own household (`Lot.Household`) |
| Capacity | `VirtualMoveIn` appends to `mVirtualSlotHouseholds` with no test. `PlaceInNPCDoor` takes a free NPC door at random and does nothing when none is left | none |
| Does EA stop using a full shell | the weight is never below 1 | no: a fuller shell is only less likely |
| Births, adoptions | story actions `AddSim` / `AddPet` pick a household that `CanAddSpeciesToHousehold` and call `household.Add`. The lot holds households, not members | the household grows where it lives; no new home |
| Leaving | `Lot.VirtualMoveOut(household)`: out of the list, `ClearNPCDoor`, mailbox; `Household.MoveOut()` calls it for a household without a home lot | - |

**The seed rule before:** a residential lot is a slot while `Lot.Household` is null, and the generated household moves in
with `Lot.MoveIn` (the lot's own household). For a shell that is not what EA does: virtual residents were not looked
at (right, by the table), but a shell with a household in its unit was no slot, and the generated household took the
unit itself.

**With `SeedShell=1`:** a shell counts as a slot exactly while EA would still place a household there, which is always.
- `SeedCore.SlotAction(..., shell)`: a habitable shell is a slot also while EA holds a household in it (`SlotOpen`).
  Still never a slot: a lot of the active household (home or property), a lot where an EA Sim carries a planned id.
- `SeedHouse.Create`: on a shell `VirtualMoveIn` + `PlaceInNPCDoor`, EA's two calls; elsewhere `MoveIn` as before. One
  generated household per shell (the slot is the lot id); a shell that already holds one of ours is taken (`HoldsLot`).
- Evict: `VirtualMoveOut` (frees the door) beside `MoveOut`.
- Line at load: `atlas:seed shell lots are slots as EA uses them (SeedShell=1): ...`.

Default 0, because the slot list changes in a world with occupied shells and with it the population hash. With 0
nothing changes. Not done: more than one generated household per shell (EA has no limit; the slot list is keyed by lot).

Checks: `tools/selftest/seedsims` 54,603 checks (6 new), 14 / 14 mutants (3 new). Game check (not written): on
Bridgeport with `SeedShell=1`, `Shadow` on a high-rise with an EA household: `created`, the household's `VirtualLotHome`
is the lot, `Lot.Household` unchanged, `VirtualSlotsFilled` one higher; evict: one lower, the door free again.

## 5. Household rule

- The shadow lot is a slot (never the household's home or property, never with the active household unknown) and at
  least 400 m from the household's home.
- Any member that is household, selected or of unknown scope promotes the household and keeps it EA's; nothing of
  ours ever removes it afterwards. `[Experimental] HouseholdToo` does not apply (creates and removes Sims, docs/361
  §3). The queues forbid `promote ... why=household|selected|unknown` lines.
- The gate refuses only a save the player can retry; it never moves a household Sim.

## 6. Queues (sims-3-modernization branch `feature/atlas-seed-p2p4-queues-1127`, from `bugfix/atlas-main13-repin-1127`)

Dry-run only. Pins: `game-copy/atlas-seed2/atlas.asi` (built from this branch, native unchanged since d956140, sha256
`e3d4358b4a2b...`), mod sets `game-copy/mod-sets/atlas-seed2` and `atlas-seed2-looks` (the latter waits for the pool
package). Order: `atlas-seed2-bake-1127` (bake + OFF arm), then offline `tools/looks-pool.ts build` into
`atlas-seed2-looks`, then `atlas-seed2-p3p4-1127` (shadow, live, save, nomod, reload, sidecar-gone, travel, OFF).
Estimates: 2 + 8 jobs, about 2.5 h of game time.

## 7. Claims

| id | Claim | Tag |
|---|---|---|
| V-048-1 | Every EA API the create, evict and audit paths call exists with these signatures in Steam 1.67 (`SimDescription(SimOutfit)`, `IsSimDescriptionIdUnique`, `MakeUniqueId`, `Household.AddSilent`, `Relationship.Get(.., checkForAttraction)`, `MiniSimDescription.RemoveMSD`, `Dispose(bool, bool, bool)`, `Relationship.RemoveRelationship`, `Simulator.LoadXMLString`) | verified (compiled against the game's assemblies) |
| V-048-2 | `MakeUniqueId` keeps a set id that is unique and resets the three owner ids | verified decompile (SimDescription.cs:6235-6258) |
| V-048-3 | EA's emigration passes `addMiniSim: true`; our evict passes false, so no mini record is left (L1) | verified decompile (EmigrateHousehold.Execute) |
| I-048-1 | A homeless household's outfits are written into the save under the keys `GetOutfit(cat, 0).Key` names | inferred (bake job, then looks-pool.ts) |
| I-048-2 | `new SimOutfit(key)` from a Mods package loads a pool outfit and `SimDescription(SimOutfit)` takes age and gender from it | inferred (S1 read; shadow job) |
| I-048-3 | EA's aging of a transient household does not make the durable set differ from `G` within one visit (stage steps) | inferred (live job; kill criterion 4) |
| I-048-4 | Role, academic career and partner are the inbound references that matter for play; the rest is caught by the weak-reference count | inferred (C5; docs/361 §6.4 census) |
| I-048-5 | Promoting at a save writes an EA-loadable household that a no-mod load shows normally | inferred (nomod job) |
