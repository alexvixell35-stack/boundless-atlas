# Sims across a big world: open list and what was built (handoff, 2026-12-04)

Branch `feature/sims-next-1204` from origin/main c282d1a. Offline only: no game run, no CAW run, nothing pushed.
Scope: the gap-register rows tagged `longRoute` (docs/046), `freeze` (docs/042), `seedSims` (docs/048) and `farDesc` /
`OOP` (docs/045). Not in scope (other lanes): the slide and rebase, the left-behind Sim of docs/022 §6, multi-window,
streaming, far Sims inside a loaded world (sims3-modernization).

Tags: **[verified]** = shown by a tool run or a source named here; **[inferred]** = reasoned, not run.

## 1. What was built

| # | Commit | Item | Switch | Self-check |
|---|---|---|---|---|
| 1 | a97c7b9 | **G-547** seed save gate: the "household Sim outside the world" box is the terrain extents read at each save, not a fixed -1..8193 m box | none new (`[Regions] SeedSave`, default 0) | `tools/selftest/seedsims`: +9 checks, 4 mutants |
| 2 | 45da149 | **G-542** seed sidecar records the looks pool hash (`"lk"`, file version 2, min 1); a different pool under the same pg is refused at load | none new (`SeedShadow` / `SeedLooksBake`, default 0) | `tools/selftest/seedsims`: +13 checks, 5 mutants (9 / 9 caught in all) |
| 3 | 0fb3aad | **G-720** (new, found here): `fardesc.cpp` `FdArr` and `longroute.cpp` `IcLrNpcSet` bounded script arrays by the word at `+12`; EA's Mono 1.2.3.1 keeps max_length at `+8`. Far description `Put` / `GetCopy` and the long-route NPC set could not work in the game. Also: the far description client check links again | none | `test-longroute` 103; `native/atlas-oop/test/fd.ps1` unit 153 + client 45; old read fails 3 and 31 |
| 4 | 04ea011 | **LR-6a** corridor calls (`LegsOn`, `Route`, `Store`, `StoreLoad`), the pure leg rule `LongRouteCore.Pick`, harness probe `LongRouteLegs` (docs/046 §4.10) | `[LongRoute] Legs=0` (new, default off, needs `[PagedLots] Oop=1`) | `tools/selftest/longroute` 34 checks, 15 / 15 mutants; `test-longroute` 120 (17 new) |

| 5 | a988885 | **G-252** the seed pre-save strip takes only ids a create of this session set (bit 0 alone no longer decides); id census line at load | none new (`SeedSave`, default 0) | `tools/selftest/seedsims`: +3 checks, 2 mutants (11 / 11 in all) |
| 6 | b2d14c1 | **LR-6b** trip driver for explicit trips: `LongRouteLegs.Go`, pure rule `LongRouteDriveCore.Next`, EA's go-here per leg (docs/046 §4.11) | `[LongRoute] Drive=0` (new, default off, needs `Legs=1`) | `tools/selftest/longroute` 55 checks, 24 / 24 mutants; `test-longroute` 121 |

Version read-backs: start line `fd=3 lr=3` (was `fd=2 lr=1`), SeedSims `0.2.1-seed3` (was `0.2.0-seed2`), seed
sidecar `"atlasSeed":2,"min":1`. Queue rules that pin the old values change at the repin.

### 1.1 G-720 in short

- Evidence for `+8` [verified]: `native/atlas/rebase-rddirty.inl` "Mono spans" (`0xE6F5A0` / `0xE6F5D0`, 4-byte object
  header), docs/022 §8.8.46, sims3-modernization `monohost-jit.cpp` and `autshadow-run.cpp`. `fardesc.cpp` itself read
  strings with the 4-byte header and arrays with an 8-byte one. Independent (coordinator, 2026-12-04):
  sims3-modernization `native/ts3native/monojit.cpp:925,969`, the JIT that runs live, reads max_length at `+8`, data `+0x10`.
- Effect with the pad word at 0 [inferred: Mono clears a new array]: every far description `Put` answered 2 and every
  `GetCopy` -1; every NPC set of one or more ids answered -1, so `Guard=1` refused nobody. Fail-safe, but both features
  were dead. With a pad that is not 0, `GetCopy` could write past a short `byte[]` in the Mono heap.
- Why the checks passed: the fakes built the same wrong layout. They now build EA's layout and set the pad word to
  `0xFFFFFFFF` in one case each.
- Every internal call that takes an array was checked: `Put`, `GetCopy`, `NpcSet` (fixed), `ScriptStream` (data `+16`,
  length from the script: right), `DirtyRead` (rebase, already `+8`). No other reader of `+12`.

### 1.2 Found, not fixed (other lanes)

- `rundll32 atlas.asi,AtlasSelfCheckScope` FAILS on untouched origin/main c282d1a:
  `atlas:selfscope meta: FAIL (6 checks, 1 failed; 15 self-checks ran, 1108 guarded globals, 591 driven restores, 4 leaks, first g_r9d14)`.
  `g_r9d14` is a rebase global (slide lane). Same result on this branch (§4).

## 2. Open list

Size: S under 1 h, M 1-4 h, L over 4 h, J a game or CAW job only. Status as of this branch.

### 2.1 longRoute (docs/046)

| Id | What | Size | Status |
|---|---|---|---|
| G-720 | script array bound at `+12` (NPC set) | S | **fixed here**, game proof left |
| G-721 | LR-6 open points: window origin sign, `kReachedM` 4 m, store folder | J | **LR-6a and LR-6b built here**; game proof left |
| LR-6 rest | the leg loop inside `DoRoute` (docs/046 §3.2 step 3), an alternative entrance after a failed leg, the H-2 hold | L (4-6 h) | **auto-start built (§6.2)**: a far request opens a trip by itself; the loop that resumes the caller's interaction is open |
| LR-3 | tile enter / leave in the slide | L | open; waits for rebase P3 in the game (slide lane) |
| LR-7, LR-8 | car legs, far-Sim arrival times | L each | open |
| G-493 | band width of the closest-waypoint gather `0x654790` per try | S (static, needs the exe copy) | open |
| G-494, G-495, G-496, G-506 | straight goal leg; closed-list canary; stale rings; stale FindClosest hit | J (T-L1..T-L3) | open |
| G-497 | s3 `[RouteSnap]` discard on re-key | M | open, with LR-3 |
| G-500, G-503 | NPC hand-off at off-screen exits; bike and horse | M (static sweep) | open, LR-7 |
| G-505, G-532 | seam band width on real windows; lr-cut window layout | J (CAW) | open |
| G-533 | mixed plans pass the guard | S | open on purpose: needs `lrMixed` from T-L5 first, and the fix edits EA's goal vector |
| G-534, G-535, G-536, G-655 | store file cap; cost factors; surface bytes; tile files | S each | open (nice to know) |
| G-654 | NPC set never run in the game | J | open; could not have passed before G-720 |
| G-677 | household boat routes past the window | M | open, after LR-6 |
| G-499, G-501 | pin frequency; walk / car run length | J | open |

### 2.2 freeze (docs/042)

| Id | What | Size | Status |
|---|---|---|---|
| G-049, G-195..G-214 (most) | FZ-1, frozen park, placement re-apply | - | **suspended**: FZ-1 and the park stood down 2026-11-27 (docs/042 §15): a household Sim is never frozen. Nothing to build until there is a non-household target |
| docs/042 §15 items 1-6 | a non-household FZ-1 (far NPCs): mover census, alarm / field census for NPC graphs, release rule, save cleanup | L | open, not started (needs the s3 far-Sim machine's target set, G-500) |
| G-046, G-047, G-048, G-171, G-175, G-176, G-178 | parking and fetch across an EA region switch | L | open; no region switch exists yet (docs/042 §9) |
| G-203 | placement file | J | built 11-26, not run, suspended with FZ-1 |

### 2.3 seedSims (docs/048)

| Id | What | Size | Status |
|---|---|---|---|
| G-547 | N1 box fixed -1..8193 m | S | **built here**, game check left |
| G-542 | looks pool hash not recorded | S | **built here**, game check left |
| G-548 | save matrix: autosave, save-as, no-mod load of a promoted household | S + 3 J | open (queue rows, §3) |
| G-543 | career level not set at create | M | **built (§6.3)**, game check left |
| G-546 | `SeedSims.Virtual` has no caller | M | open, unchanged: no EA read is missing here; it needs an id index (one pass per sim hour), then the call from `FarDesc.FindMiss` (§6.3) |
| G-247 | where EA and NRaas story progression pick empty lots | M (static) | **part read here**: EA's `CreateHousehold` uses only habitable shell lots as virtual homes, never an empty lot [verified]; other `Lot.MoveIn` callers and NRaas left. **Shell rule read and built behind `SeedShell=0` (§6.4)** |
| G-252 | ids in shipped worlds have bit 0 clear | S (static) | **hardened here** (the strip no longer depends on it); the census line answers it in the next seed job |
| G-544, G-545, G-059, G-248, G-249, G-250 | aging vs `G`, inbound references, costs, evict timing | J | open (P3 / P4 queues) |
| G-246, G-253 | s3 merges (`OnSimThread`, `MakeUniqueId` detour) | - | s3 side |

### 2.4 farDesc / OOP (docs/045, docs/025)

| Id | What | Size | Status |
|---|---|---|---|
| G-720 | `byte[]` bound at `+12` (`Put`, `GetCopy`) | S | **fixed here**, game proof left |
| G-650, G-652 | quit reset; lookups in travel and load | J | open; the queue could not have passed before G-720 |
| G-653 | `Enable=1` still stands down until a soak with `mhEvictLeft` 0 | J (soak) | open |
| G-520, G-522, G-526 | bytes per description, size of R, materialise cost | J (D0) | open |
| G-523, G-524 | full a / b / c walker table; class (b) predicates | M | G-523 was stale: MH-1 is built (`docs/data/mh1-enumerators.csv`, 519 sites, 195 read, 324 by rule); **the manual read is done (§6.5)**: every row decided by a read; `kPickSites` 64 against 70 class b methods is the open point |
| G-525 | NRaas StoryProgression | M | stand-down rule is in (`FarDesc.NraasSp`); census hook open |
| G-521, G-651 | Boehm growth rule; stuck host | S | open (nice to know) |
| OOP G-055..G-058, G-235..G-245 | Apex PRs #157 / #158, restart host, install step, refuse-save hook | J / upstream | open, not offline work |

## 3. Game jobs that would test each built item (s3 harness; none written, none run)

1. **G-720, far descriptions:** queue `atlas-far-desc-1126` on a build with `fd=3`: the shadow arm must show stored
   groups (a `Put` answer of 0, then a load-back equal to what was stored). Before the fix every `Put` was 2. Add a
   rule that requires `fd=3` on the start line.
2. **G-720, long routes:** a job with `[LongRoute] Guard=1`: `lrUnrouted` above 0 for NPC plans with every goal far,
   `lrFarPassed` for household plans, no `lrUnrouted` for a household Sim. Needs a window smaller than the world.
3. **G-547:** queue `atlas-seed2-p3p4-1127`, save job on a 2048 m world: normal save allowed; then a household Sim
   placed past the world edge on a scratch save: `atlas:seed save gate refused sim-outside-world 1`. No
   `terrain extents unread` line.
4. **G-542:** bake job, then p3p4 with pool A: the first save writes `"lk"`; load with pool B under pg 1:
   `atlas:seed looks pool SWAPPED`, `looksOk` false, shadow create refused; pool A back: no SWAPPED line. A version-1
   sidecar of an older run loads with status ok.
5. **G-548 (not built, rows to add):** autosave and save-as with a transient household; no-mod load of a save with a
   promoted household that had Sim objects.
6. **LR-6a, job T-L5a** on `AtlasSlide4096` with `Legs=1`, `Oop=1`: `tiles.lrts` (from `tools/lr-cut.ts cut`) copied
   to `<page root>lr\store\AtlasSlide4096.lrts`; `LongRouteLegs.Load`, `Store()` until state 2; `Probe` from a spot in
   region (1,0) to one in region (1,1): `found=1`, a hop at the road gate (3169, 2048), `leg=leg` or `edge`; after a
   +z slide the probe line shows the moved window origin and the next hop. This settles G-721 points 1 and 2.

7. **G-252:** any seed job on a fresh Sunset Valley and Bridgeport save: `atlas:seed ids world=.. ids=N odd=0`. With
   `SeedSave=1` and a dead relative in the family tree: `relStripped` 0 after a save.
8. **LR-6b, job T-L5** on `AtlasSlide4096` with `Drive=1` (after T-L5a): `LongRouteLegs.GoSelected` to a spot in region
   (1,1) from region (1,0): `drive push ... leg` lines, a slide, more pushes, `drive end ... why=arrived`. Second run with
   the go-here cancelled by hand: `why=leg-ended-short`, no further push. An NPC: `Go` answers `npc`.

### 3.1 Queue rules that pin the old start-line values (other repo)

None in this repo (`tools/`, `docs/release`: no match). In sims3-modernization `tools/harness/queues/` 47 queue files
pin `fd=2 lr=1` inside their start-line rule (`... heights=1 fd=2 lr=1 built ...`); they also pin the staged build the
rule was written for, so they keep passing until a queue is repinned to a build with these commits. At that repin the
rule becomes `fd=3 lr=3`. Files (all `atlas-*.json`): every Atlas queue since 2026-11-27, among them
`atlas-far-desc-1126`, `atlas-4096-release-1127`, `atlas-knowncases-rerun*-1204`, `atlas-lazyslide-pond*-1204`; list
them with `grep -l "fd=2 lr=1" tools/harness/queues/*.json`. No queue pins `0.2.0-seed2` (the two `atlas-seed2-*`
queues only carry `seed2` in their names and mod-set paths). `tools/log-formats.ts diff` does not see this: it matches
formats, not values.

## 4. Gates (this branch head)

Run at b2d14c1 (plus the docs of this handoff), `S3M_ROOT` = a sims3-modernization checkout with `game-copy/assemblies`.
Last line of each:

| Gate | Result |
|---|---|
| native `native/atlas/build.cmd` (`/W4 /WX`) | `built ...\atlas.asi (page core 0x8185382E, commit b2d14c1+dirty)` (dirty = this doc) |
| managed `node tools/build-mod.ts` | `built ...\atlas.package (685723 bytes, ...)` |
| `tools/selftest/*` (22 folders) | all rc 0: decodeahead 32, fardesc 142, fog 59, freeze 206, guard 12, houseboat 36 / 36 mutants, **longroute 55 + 24 / 24 mutants**, lotseam 31, multiwindow 65, pageset 39, park 65, predict 57, readable 9, ready 115, rebasewalk 147, routeaware 55, savebracket 24, seedbind 10, **seedsims 54,597 + 11 / 11 mutants**, slidepark 31, terrainopt (driver builds) |
| `native/atlas/test-*` (7 folders) | all rc 0: heights 96, **longroute `PASS: 121 checks, 0 failed`**, paint 24, pixels 60, predict 26, tilelocal 12, tiles 24 |
| `native/atlas-oop/test/fd.ps1` | `all far description store checks passed` (unit 153, client 45). On origin/main this script does not link (`AtlasLogV`), fixed in 0fb3aad |
| `node tools/icall-guard-check.ts` | `icall-guard: PASS (every internal call guarded)`; `--self-check` PASS (20 cases) |
| `node tools/selfcheck-standdown-check.ts` | `selfcheck-standdown-check: PASS (10 sites, 0 bad)`; `--self-check` PASS (10 checks) |
| `node tools/log-formats.ts diff ref:origin/main root:.` | `queue rules: 2987 required extraAsi log rules scanned, 0 break with the new formats` (+17 formats added, 0 removed, 0 changed) |
| `rundll32 atlas.asi,AtlasSelfCheckScope` (meta) | **FAIL, same line as on origin/main c282d1a** (§1.2): `atlas:selfscope meta: FAIL (6 checks, 1 failed; 15 self-checks ran, 1108 guarded globals, 591 driven restores, 4 leaks, first g_r9d14)`. The rebase self-check inside it: `PASS (1038 checks, 0 failed)` |

Not run: any game or CAW job; the x64 `native/atlas-oop/test/run.ps1` round trip (needs the Apex fork checkout); `tools/*.ts`
tool self-checks outside this area.

## 5. Questions for the owner

1. **Store location (G-721):** is `<page root>lr\store\<name>.lrts` the right place for the offline long-route store,
   and should `world-build.ts slide-set` run `lr-cut.ts cut` and copy `tiles.lrts` there?
2. **Gap ids:** G-720 and G-721 were taken out of sequence to stay clear of the other 12-04 lanes. Renumber at the
   merge if needed (G-720 is named in comments of `fardesc.cpp`, `longroute.cpp`, `test-longroute/longroute.cpp` and
   `atlas-oop/test/fdclient.cpp`).
3. **Selfscope meta FAIL on main** (§1.2): who owns `g_r9d14`?
4. **LR-6:** the explicit-trip driver is in behind `Drive=0`. Is the funnel hook on EA's own route requests wanted
   before 12-10? Without it nothing starts a trip by itself.
5. **Non-household FZ-1** (docs/042 §15): still wanted now that multi-window gives every household location a window?
   Not started, by decision of the coordinator (2026-12-04): it stays a question.
6. **Seed slots on shell lots (G-247):** should a lot whose residents are all virtual (`VirtualSlotsFilled` above 0, no
   `LotHome` household) stop being a seed slot? It changes the slot list and so the population hash of worlds with
   high-rises.

## 6. Second pass (2026-12-04, later, with the decompile at hand)

Same branch. The four game assemblies were decompiled into a scratch folder (ilspycmd 11.2, the version the MH-1 line
numbers come from: `mh-census --check` passes on it). Nothing of the decompile is in the repo. No game run.

### 6.1 Commits

| Commit | Item | Switch | Self-check |
|---|---|---|---|
| f7710fe | **G-523** MH-1: the 324 rule-decided rows read (260 methods), all 519 rows `decidedBy=read` | none | `mh-census --check` PASS |
| 15ad1a9 | **LR-6 auto-start**: a household-scope Sim's far route request opens a trip (docs/046 §4.12) | `[LongRoute] Drive=0` (existing) | `tools/selftest/longroute` 71 checks, 34 / 34 mutants |
| c3a5348 | **G-247** shell lots as EA uses them (docs/048 §4a) | `[Regions] SeedShell=0` (new) | `tools/selftest/seedsims` +6 checks, 3 mutants |
| 5f88d74 | **G-543** career level at create and in the durable line (docs/048 §3a) | none new (inside `SeedShadow=1`) | `tools/selftest/seedsims` 54,607 checks, 17 / 17 mutants |

Version read-backs: SeedSims `0.2.2-seed4` (was `0.2.1-seed3`); start line unchanged (`fd=3 lr=3`, no native long-route
change); load line `atlas:longroute auto on: ...` with `Drive=1`; `atlas:seed shell lots are slots ...` with `SeedShell=1`.

### 6.2 LR-6 auto-start
- EA's route-request entry [verified, decompile]: the four callers of the native planner (`ScriptCore.Route.Plan`,
  `PlanFromPoint`, `Replan`, `ReplanFromPoint`) call the static delegate `Route.AboutToPlanCallback(route, kind, point)`
  first; the 39 `PlanTo...` helpers end in the first two. `SimRoutingComponent.DoRoute` only follows a planned route.
- Built: `LongRouteLegs.AutoArm` joins that delegate (no swap). A point outside the window: no Sim on foot passes, an
  NPC is refused and counted, a household-scope Sim gets `Go` unless its trip already goes there
  (`LongRouteAutoCore.Decide`).
- Limit: the request that opened the trip fails in EA's way and is not resumed at the goal. The leg loop inside
  `DoRoute` is the open rest (the crossing gate already swaps `DoRoute`: the loop belongs in `FgSimRouteHook`).
- Game job T-L5b: docs/046 §4.12.

### 6.3 G-543 built, G-546 not
- EA's promotion path [verified]: `Career.PromoteSim` -> `PromoteIfShould`: a coin flip at a fork for a Sim that is not
  selectable, `GivePromotionBonus` into the funds, reward objects, then the protected `SetLevel`. EA's import calls
  `PromoteSim` once per level. No public setter without those.
- Built: one call of EA's `SetLevel` (reflection) on the level reached along `NextLevels`, fork by the member id
  (`SeedRules.Branch`); `MemberLine` carries `career:level`. [inferred: `SetLevel` is safe on a description without a
  Sim object; the P3 queue checks `levelMiss` 0.]
- G-546: the promotion read has no bearing on it. It still needs the id index named in the register; not built.

### 6.4 Owner question 6: shell lots (answered from EA's code, built behind `SeedShell=0`)
Vanilla [verified, docs/048 §4a]: story progression places a new household only in a habitable shell
(`HasVirtualResidentialSlots`), through `Household.FindSuitableVirtualHome`: a weighted draw, then `VirtualMoveIn` and
`PlaceInNPCDoor`. A shell has no capacity: the move-in only appends, a missing free door is ignored, and each filled
slot lowers the shell's weight by one step but never to zero. So EA never stops using a shell because of its virtual
residents. Births and adoptions (`AddSim`, `AddPet`) add to the household where it lives; no new home is looked for.

Rule built: with `SeedShell=1` a shell is a slot also beside an EA household, and the generated household moves in
virtually (never as the unit's own household). Default 0: the slot list and the population hash change in worlds with
occupied shells. With 0 the old rule stays (a shell is a slot while `Lot.Household` is null, ordinary move-in).

### 6.5 G-523 MH-1 read
- 32 methods changed class; most went from c, u or s to a (a name rule had fired on a per-Sim or by-id walk).
- Six methods are new in class b: `AcademicCourse.SocializeTone.Update`, `MagicMirror.Gossip.Run`,
  `NpcParty.ChooseHostAndGuests`, and `GetCandidateHosts` of the masquerade, tailgating and victory parties.
- **Open point:** `FarDesc.kPickSites` (the "no gaps" list of `Enable=1`) still has 64 entries, the CSV now 70 class b
  methods. None of the six opens a gap as read: four work on the pool of the hooked `NpcParty.GetCandidateHosts`, the
  academic one finds its Sims by id (the by-id hook loads a stored description back), the mirror reads live Sims only
  [inferred from the read, not run]. Decide: add the six to `kPickSites` (then `Enable=1` stands down until they have
  hooks) or note them as covered.
- Two older entries looked wrong to the reader and were left: `Household.DestroyMermaidHousehold` (c, its three twins
  are x) and `MiniSimDescription.RemoveMSD` (c, removes one Sim by id).

### 6.6 Gates at 5f88d74
`S3M_ROOT` = a sims3-modernization checkout beside this one with `tools/dbpf.ts` and `game-copy/assemblies`.

| Gate | Result |
|---|---|
| native `build.cmd` (`/W4 /WX`) | `built ...atlas.asi (page core 0x8185382E, commit 5f88d74)` |
| managed `node tools/build-mod.ts` | built |
| `tools/selftest/*` | all rc 0; longroute 71 + 34 / 34, seedsims 54,607 + 17 / 17, the rest as §4; readable 9; terrainopt driver builds |
| `native/atlas/test-*` | all rc 0 (heights 96, longroute 121, paint 24, pixels 60, predict 26, tilelocal 12, tiles 24) |
| `native/atlas-oop/test/fd.ps1` | `all far description store checks passed` |
| `icall-guard-check`, `selfcheck-standdown-check` | PASS, PASS (10 sites) |
| `log-formats diff ref:origin/main root:.` | +21 added, 0 removed, 0 changed; 0 rules break (the checkout at hand holds 2 required rules, not the 2,987 of §4) |
| `swap-target-check` | FAIL, the two `RebaseWalk.cs:971-972` lines, as on main (fixed on the slide branch) |
| meta `AtlasSelfCheckScope` | FAIL, the same line as on main (§1.2) |

### 6.7 Game jobs added by this pass
T-L5b (docs/046 §4.12); the P3 queue with `levelMiss` 0 and one level compared (docs/048 §3a); a Bridgeport job with
`SeedShell=1` (docs/048 §4a). None written, none run.
