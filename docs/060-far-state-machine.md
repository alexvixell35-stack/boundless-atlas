# 060. Far machine: one state machine for far Sims, households, lots, objects and vehicles (package 1, 2026-11-27)

Design and static census only. Nothing built, nothing run, no game job. Branch `design/far-state-machine-1127` (from
main 7ed0c75, Atlas 0.3.20). Rodney's goal of 2026-11-26: far Sims and objects are deterministic state machines, their
timers and the classes with no closed form are computed and not left live, and they are created lazily, only when the
camera or a household Sim gets near. One machine replaces the per-feature far fixes (FarDock, seed-only Sims, FZ frozen
descriptions, the long-route predict).

Reading notes:

- `docs/NNN` with three digits and a leading zero is an Atlas doc. Every other `docs/N` (22 .. 855) is a
  sims-3-modernization doc ("s3"). In the census tables of §2 every doc reference is an s3 doc.
- `file:line` in §2 is the local decompile of the Steam 1.67 script assemblies (s3 `game-copy/decompiled`, never
  committed). Names and lines only.
- [verified] = read in the decompile or in the disassembly, by this package or by the doc named. [inferred] = not read
  to the end. Claims of this doc are listed in §10.
- Prior design this doc builds on and does not repeat: s3 docs/345 (far-Sim states, transitions T1-T24, PRNG, entry
  points EP1-EP9), docs/355 (boundary and go-live contract), docs/331 (far-object models), docs/346 (alarm hold hook),
  docs/343 (sidecar rules), docs/344 (lazy instantiation verdicts), docs/361 (seed-only Sims).

## 0. Short answer

- **One ladder of tiers, one record, one evaluator.** Today seven Atlas pieces each decide "far" with their own
  distance test, keep their own state file and catch up with their own rule (§6). The machine gives every far entity
  (Sim, household, lot, object, vehicle) one record, one scope test, one viewer set and one catch-up rule: the state
  at sim time t is a pure function `F(seed, snapshot, recorded inputs, t)`.
- **Tier says where EA's state lives; state says what the entity is doing.** Tiers: `Live`, `Parked` (object kept,
  inert; s3 docs/345), `Desc` (no Sim object), `Stored` (out of the Mono heap or paged to a file), `Generated`
  (nothing stored, regenerated from a seed), plus `Held` for a left-behind household Sim (frozen, exact, not far).
  The behaviour states are the 11 states of s3 docs/345 for Sims and the model rows of §2 for objects.
- **Census: 155 updates** that run while far or unseen (79 per Sim or household, 59 per object or lot, 17 native).
  32 closed form, 34 computed, 39 drop, 50 must stay live. Of the 50, 18 mean "this entity is not eligible and stays
  live", 11 are household-facing and pass through by rule, 8 are render work that follows the camera, and 13 are
  world loops. 8 of those 13 scale with world size and get a later compute proposal (§2.4).
- **Lazy instantiation order** (far to live): terrain and routing, lot page-in, object fast-forward, household
  description, household upkeep, Sim object out of view, alarms released, idle start (§4.3).
- **Household Sims, the selected Sim and unknown scope never get a far record.** `[Experimental] HouseholdToo` is read
  at no site of the machine (§5.3).
- **Records are never in the `.sims3`.** They sit in a native table, in the 64-bit host store and in a sidecar under
  `ts3native\atlas\fm\` (§3). For tiers `Stored` and `Generated` the record is save data in the same sense as the
  page files (relaxed-save rule of 2026-11-26); losing it loses only unobserved far history (§3.5).
- **18 follow-up packages** FM-2 .. FM-19, all default off, about 80-105 h of agent work and about 77 new game
  jobs (about 18 h of game time), listed in §7.
- **Repo split kept:** the behaviour models (what a far Sim does, how a plant grows) stay in sims-3-modernization.
  Atlas owns the tiers below `Parked`, the record store, the transitions of paged lots and stored households, and the
  merge of its own far pieces. The bridge is package FM-6.

## 1. Model

### 1.1 Entities and keys

| Kind | Key | Notes |
|---|---|---|
| Sim | `SimDescriptionId` | generated ids keep bit 0 set (docs/048) |
| Household | `HouseholdId` | group id of the far description store is a second key |
| Lot | lot id | the page unit already (docs/058) |
| Object | object id inside its lot record | only objects whose class has a model row in §2.2 |
| Vehicle | object id | houseboat hulls today; ambient cars stay with s3 `unseentraffic` |

### 1.2 Tiers

| Tier | Sim | Lot and objects | EA state lives in | Built today as |
|---|---|---|---|---|
| `Live` | EA runs it | EA runs it | EA | - |
| `Parked` | Sim object kept, hidden, both scheduler entries asleep, alarms held | lot parked, all its timers held | EA objects in the heap | s3 `farsim` / `farhold` (stage 2a, built in shadow, not run) |
| `Desc` | no Sim object, `SimDescription` resident | - | Mono heap | EA's own state for a Sim that is not instantiated; s3 `farsimt4` (off) |
| `Stored` | household group out of `sHouseholdList` and the heap, mini left | objects paged to a page file, or never created (born-paged) | host store `fd`, `lw\` pages, the `.world` file | `[FarDesc]`, `[PagedLots] LoaderA`, `BornPaged` |
| `Generated` | virtual household, nothing stored | (its lot is a slot) | `G(world seed, lot, t, pg)` | `[Regions] SeedSims` |
| `Held` | household Sim left behind in another region: frozen, exact | - | EA objects | `[Regions] FreezeLeftBehind` (stood down in code, docs/042 §15) |

Rules:

- A step goes one tier at a time, down or up, at a tick boundary, and only on the sim thread.
- The tier never changes the behaviour state. A Sim in `FarWork` computes the same shift at `Parked`, `Desc`,
  `Stored` and `Generated`. This is what makes the pieces interchangeable.
- `Held` is not a far tier. It is in the table because the machine stores it and gates it (§6 row FZ). No model runs
  for a `Held` Sim: its clock is stopped and shifted at release (docs/022 §11, rule R).
- Lots have no `Desc` tier. A lot is `Live`, `Parked` or `Stored`.
- A tier is reachable only when every row of §2 that touches the entity allows it (§2.5 pins).

### 1.3 Behaviour states

- Sims: the 11 states and 24 transitions of s3 docs/345 §4-5, unchanged. The Atlas tiers add no state.
- Households: `Resident` (at least one member not far), `Far` (all members far, upkeep by closed form), `Virtual`
  (generated, never created), `Transient` (generated and created, not yet promoted; docs/048 §3).
- Lots: `Live`, `Parked`, `Paged` (was live, page written), `Born` (never created since load).
- Objects: no explicit state. An object entry holds a model id and a phase; its state is `model(phase, t)`.
- Vehicles: `Docked`, `Trip(origin, dest, depart, arrive, path)`.

### 1.4 Time

- The only clock is the world's `SimClock` tick count (54,000 ticks per day, 2,250 per hour; today repeated as a
  constant in `FreezeCore.cs:13`, `SeedCore.cs:25`, `FarDescCore.cs:25`). No wall clock anywhere in the machine.
- Each world of a save has its own tick line. A travel leaves the home world's records at the departure tick; they
  are evaluated again from that tick on return [inferred: EA restores the home world clock on return; FM-17 checks].
- EA's own catch-up for a late repeating alarm is one fire, with the phase kept and the missed periods lost
  [verified, V-060-1: `AlarmManager.cs:575-581`]. A closed-form model therefore never relies on the alarm firing
  once per period: it gets `n = whole periods between due and now` and applies all of them (§4.3 step 3).

## 2. Census

155 rows: 79 for Sims and households (§2.1), 59 for lots and objects and 17 native (§2.2). Each row has exactly one
class:

- **closed form**: the state at go-live is a formula of elapsed sim time. Nothing runs while far.
- **computed**: needs a cheap stepped or seeded model (a seeded schedule, an exposure table, or a recorded list of
  fires replayed through EA's own callback in time order). Evaluated lazily at a read or at go-live, or batched off
  the sim thread where the inputs are pure data.
- **must stay live**: with the reason. §2.4 splits the reasons.
- **drop**: no observable effect while far. At `Parked` its driver is stopped; below `Parked` it does not exist.

Tier names inside the tables are the s3 ones: "T3" = `Parked`, "T4" = `Desc`.

### 2.1 Per Sim and per household (S-01 .. S-79)

Scope: S = per Sim, H = per household, G = global driver that iterates Sims, descriptions or households. Needs:
Sim = needs the Sim object; SD = runs on the `SimDescription` or `Household` alone. "reg" = the alarm registration
line (from s3 `docs/data/alarm-callback-census.csv`, 1,339 rows). NRaas columns come from a symbol search of the local
read-only clone (file names only; the kind of hook was read only where docs/347 or docs/324 say so).

| id | Update | Scope | Driver (EA class.method, file:line) | Needs | Class | Tag / source | Mods that hook or replace |
|---|---|---|---|---|---|---|---|
| S-01 | Sim idle loop (self-queue for autonomy every 2-20 ticks) | S | Threaded task `Sim.Simulate` -> `DoInteraction`, Sim.cs:56647, 56141-56246 | Sim | drop | [verified] docs/341 §1.3 | ErrorTrap/ErrorTrap; Overwatch/StuckCheck (resets idle Sims) |
| S-02 | `SimUpdate` low-LOD pass (hide test, every tick) | S | ScriptTask `SimUpdate.Simulate`, SimUpdate.cs:118-316; created Sim.cs:52975 | Sim | drop | [verified] docs/341 §1.5; "no effect" is I-611-2 [inferred] | StoryProgressionExtra/CurfewScenario |
| S-03 | Running-interaction timer | S | `InteractionQueue.UpdateTimer` from `SimUpdate`, InteractionQueue.cs:1433 | Sim | must stay live (an interaction is running; go-far needs an empty queue) | [verified] docs/341 §1.5 | - |
| S-04 | High-LOD-only work: hair growth, body shape, environment score, look-ats, fairy aura | S | `SimUpdate.Simulate` high-LOD branch, SimUpdate.cs:42-44, 135-316 | Sim | drop (EA itself skips it at low LOD) | [verified] docs/341 §1.5 | - |
| S-05 | Autonomy decision, local + meta (what the Sim does next, go home) | G per Sim | `AutonomyManager.Simulate`, AutonomyManager.cs:138-182; `Autonomy.RunAutonomy`, Autonomy.cs:1070-1145 | Sim | computed (seeded day plan and position) | [verified] docs/341 §1.4; plan docs/324 §2.3-2.4 | Tagger/MetaAutonomySettingKey; Overwatch/CleanupAutonomy; ErrorTrap/DerefAutonomy; StoryProgression/ManagerSim |
| S-06 | Heartbeat shell (low LOD: only inside a decision) | S | `Autonomy.Update`, Autonomy.cs:990-1021 | Sim | drop (parts are S-07..S-16) | [verified] docs/341 §1.6 | - |
| S-07 | Motives at low LOD (auto-satisfy curve + phase) | S | `Motives.UpdateMotives`, Motives.cs:642-667; `Motive.AutoSatisfyMotive`, Motive.cs:902-938 | Sim | closed form | [verified] docs/341 §0, §9.4 | StoryProgression/RestoreDecayScenario; StoryProgressionExtra/UpdateMotivesScenario; Hybrid/MotivesControl; Relativity/TuningAlterations |
| S-08 | Motive buffs and distress (failure, social worker trigger) | S | `Motive.UpdateMotiveBuffs` :1909, `MotiveDistress` :2110, `TriggerSocialWorker` :2077 | Sim | closed form (derived from S-07 by EA's own update at go-live) | [verified] docs/347 §1.1; first-tick failure is I-616-2 [inferred] | - |
| S-09 | Timed buffs, plain countdown | S | `BuffManager.UpdateBuffs`, BuffManager.cs:1563-1625 | Sim | closed form (remaining = start - far minutes; one EA call at go-live) | [verified] docs/341 §9.3; the one-call catch-up is I-619-2 [inferred] | Ani/DrunkBuff (own buffs only) |
| S-10 | Timed buffs with an effect at timeout (40 classes: death, occult change, chains) | S | `Buff*.OnTimeout`, list in docs/341 §9.3 | Sim | must stay live (effect cannot be modelled; Sim not eligible) | [verified] docs/341 §9.3 | - |
| S-11 | Buff-owned alarms that change state (on fire, plague stage, mummy's curse, vampire bite, haunted, wedding gifts) | S | Sim-owned global alarms, reg BuffOnFire.cs:277-291, BuffPestilencePlague.cs:66-166, BuffMummysCurse.cs:71-143, BuffVampireBite.cs:86-136, BuffHaunted.cs:128, BuffJustMarried.cs:129 | Sim | must stay live (rare states; Sim not eligible while the buff is on) | [verified] reg; rule [inferred] from docs/341 §9.3 | - |
| S-12 | Buff-owned idle alarms (giggle, blink, scratch, cough, faint, vomit, lick lips) | S | Sim-owned one-shots, reg BuffGiddy.cs:50, BuffCottonMouth.cs:47, BuffCreepyCrawlies.cs:52, BuffGiggleFits.cs:50 and ~20 more | Sim | drop | [verified] reg; "cosmetic only" [inferred] from callback names | - |
| S-13 | Mood (and lifetime happiness tick) | S | `MoodManager.UpdateMood`, MoodManager.cs:496-639 | Sim | closed form (function of buffs; rebuilt by EA at go-live) | [verified] docs/341 §2; happiness for NPCs unused [inferred] | - |
| S-14 | Skill tick and decay | S | `SkillManager.UpdateSkills`, SkillManager.cs:887-893; decay gate Skill.cs:648-664 (selectable only) | Sim (tick); SD (data) | computed (seeded skill drift, EA setter `Skill.AddPoints`) | [verified] docs/347 §1.1, §1.3 | StoryProgressionSkill/SkillControl; StoryProgression/ManagerSkill; Overwatch/CleanupSkillModifiers |
| S-15 | Career performance / promotion tick | S | `CareerManager.UpdateCareers`, CareerManager.cs:608-618; `Career.UpdateCareer`, Career.cs:2845-2870 | Sim | computed (seeded performance drift in T4; EA's own in T3 work blocks) | [verified] docs/349 §2.2, docs/347 §1.1 | StoryProgression/JobPerformanceScenario (every 10 min, body only); StoryProgression/UpdateCareerScenario; Career/OmniCareer |
| S-16 | Queued relationship increments from socials | S | `SocialComponent.UpdateRelationships`, SocialComponent.cs:2818 | Sim | computed (seeded NPC-NPC drift, `LongTermRelationship.SetLiking`, inside the current state) | [verified] docs/341 §1.6, docs/347 §1.1-1.2 | StoryProgression/RelationshipScenario, ManagerRomance, ManagerFlirt; Woohooer/CommonSocials |
| S-17 | Work-day alarms (2 h before, go to work, start, hour after, fast walk, run, end) | S | SD-owned global weekly alarms, never persisted: Occupation.cs:3364, 3413; Career.cs:4322-4369 | SD (null-safe; push needs Sim) | computed (schedule edge -> FarWork; pay and performance by S-15) | [verified] docs/349 §2.2, docs/324 §3.4 | StoryProgressionCareer/StartTwoHourCommuteScenario; Career/OmniCareer; StoryProgression/CareerSimData |
| S-18 | Career end-of-day overrides, beeper and game-day events | S | LawEnforcement.cs:584-598, 951-952; Medical.cs:795, 1047-1071; ProSports.cs:897-899 | Sim (C-a, C-c fault with none) | must stay live (hazard sites; beeper careers not T4 eligible) | [verified] docs/349 §2.3 | - |
| S-19 | Skipping-work and hunger-solver alarms | S | Sim-owned, Career.cs:2934, 3064, 3197 | Sim | drop (die with the Sim; EA does not recreate them) | [verified] reg, docs/349 §1.5; effect size [inferred] | - |
| S-20 | Retirement pension, weekly stipend | S -> H funds | SD-owned weekly: Occupation.cs:3871 -> `RetirementAlarmCallback` :3827-3839; CareerManager.cs:1102; SkillBasedCareer.cs:214; ActiveCareer.cs:1822 | SD | closed form (weeks x amount; EA alarm may simply stay) | [verified] docs/349 §2.2 (pension); stipend [inferred] | StoryProgression/ManagerMoney |
| S-21 | Random job / course spawn | S | SD-owned: Occupation.cs:1293 (-> :52-58, selectable gate); AcademicCareer.cs:1206 (-> :1209-1247, has an NPC branch) | SD | drop | [verified] reg + callee names; NPC branch effect [inferred] | Career/AcademicHelper |
| S-22 | School day alarms, grades, homework, detention | S | SD-owned: School.cs:1311-1436, 1361 | SD (handlers return with no Sim) | computed (school drift; until built, children and teens stay T3) | [verified] docs/349 §2.2 | Career/SchoolBooter; StoryProgressionCareer/SchoolTwoHourCommuteScenario; MasterController/ChooseSchool |
| S-23 | Graduation | G per SD | inside `AgingManager.DayPassedCallback` (`School.GraduateSim`), AgingManager.cs:1682-1811; School.cs:2034, 2451 | SD | closed form (age driven) | [verified] callee list; outcome for NPC [inferred] | StoryProgressionCareer/GraduationScenario |
| S-24 | Boarding school pick-up and daily update | S | BoardingSchool.cs:396, 435 | SD (Sim absent by design) | closed form | [verified] reg; body [inferred] | Overwatch/RecoverMissingSims (skips the group, docs/324 §4) |
| S-25 | Carpool / school bus pick-up | S | global `AddAlarmDay` per carpool data: CarpoolManager.cs:525, 583 (`PickupSims`) | Sim (rides the car) | drop (work arrival comes from the plan) | [verified] reg; effect [inferred] | ErrorTrap/DerefCarpoolData |
| S-26 | Aging day counter | G per SD | one daily global alarm: `AgingManager.DayPassedCallback`, AgingManager.cs:1193, 1682-1811 | SD | closed form (days = elapsed days; EA writes it, the model does not) | [verified] docs/347 §1.1, docs/349 §2.2 | Overwatch/AgingManagerEx, CleanupAging; Traveler/AgingCheckTask; MasterController/DaysUntilAgeUp |
| S-27 | Age transition (alarms, NPC age-up situation, deferred outfit) | S | AgingManager.cs:1737-1769; AgingState.cs:54-60, 182; `AgeUpNpcSituation`, AgeUpNpcSituation.cs:15-125 | Sim or placeholder | must stay live (promote first; second instantiate during a deferred age-up is a known bug) | [verified] docs/349 §1.1, docs/324 §4 | Overwatch/ResetCheck (forces overdue age-ups); NRaas shared AgeTransitionTask |
| S-28 | Death by old age | S | `AgingManager.AgeTransitionWithoutCake`, AgingManager.cs:2230-2274 | Sim (no Sim = never dies) | must stay live (or call EA's description-level kill, KillSim.cs:157-187) | [verified] docs/349 §2.2 | StoryProgression/ManagerDeath, KillScenario |
| S-29 | Pregnancy (hourly stage, contractions, birth) | S | Sim-owned: Pregnancy.cs:1776-1877; `HourlyCallback` :1992-2073; `HaveTheBaby` :459, 798, 943 | Sim (alarms die with it) | must stay live (pregnant Sims excluded) | [verified] docs/349 P7 | Woohooer/CommonPregnancy; StoryProgression/ManagerPregnancy, PregnancyCheckScenario; ErrorTrap/DerefPregnancy |
| S-30 | Pet pregnancy | S | PetPregnancy.cs:402 (hourly), `HourlyCallback` :335-380, :422 | Sim | must stay live (same rule as S-29) | [verified] reg + callee names; rule [inferred] | Woohooer/CommonSocials |
| S-31 | Relationship decay, daily | G per pair | global daily alarm SocialComponent.cs:2381 -> `Relationship.DecayAll`, Relationship.cs:1142-1250 (NPC-NPC x 0.001) | SD | closed form (EA keeps running it; the drift adds to it) | [verified] docs/347 §1.2, docs/349 §2.2 | none found by grep |
| S-32 | Attraction NPC behaviour (date call, gift, love letter) | per relationship | controller-owned alarms: AttractionNPCBehaviorController.cs:128, 179, 217 (`AttractionDateAlarm` :141-175 calls the phone service) | SD + a selectable Sim | must stay live (aims at a household Sim) | [verified] reg + callee names | Woohooer/CommonSocials [inferred] |
| S-33 | Romance reputation tracking, daily | G | RomanceVisibilityState.cs:1211 -> `DoReputationTracking` :1223-1238 | SD | closed form | [verified] reg; body [inferred] | Woohooer/RelationshipEx [inferred] |
| S-34 | Teen snub pick, daily | G | SnubManager.cs:119 -> `OnDailyAlarm` :128-185 (game RNG) | SD | drop | [verified] reg; "household teens only" [inferred] | - |
| S-35 | Celebrity per-Sim timers (paparazzi reset, false accusation, free stuff, disgrace) | S | Sim-owned: CelebrityManager.cs:695, 696, 2072 (`GiveFreeStuff` :2076-2132), 2187, 2268 (`FalselyAccuseCheck` :2246-2270) | Sim | computed (seeded; disgrace is visible NPC state) | [verified] reg + callee names; NPC reach [inferred] | StoryProgressionRelationship/CelebrityDisgraceScenario, DisableEADisgraceScenario; Overwatch/CleanupCelebrityLevel |
| S-36 | Vampire sunrise / sunset buffs (thirst itself is a motive, S-07) | S | Sim-owned daily, never persisted: OccultVampire.cs:465-466; `SunsetCallback` :623-644 | Sim | closed form (function of the hour; re-armed at startup) | [verified] reg + callee names | Hybrid/OccultTypeHelper; Traveler/VampireTransfer |
| S-37 | Werewolf full-moon check and sunrise | S | Sim-owned, never persisted: OccultWerewolf.cs:1210-1216, 1351-1388; `OnFullMoon` :1361-1397 | Sim | closed form (lunar phase is a function of the day; transform at go-live) | [verified] reg + callee names | Overwatch/HandleLunarCycle; ErrorTrap/DerefOccult* |
| S-38 | Fairy alarms (moonlight buffs, hovering fairies) | S | OccultFairy.cs:2255, 2559 | Sim | drop | [verified] reg; cosmetic [inferred] | ErrorTrap/DerefOccultFairy |
| S-39 | Magic power restore (witch, genie, fairy, unicorn) | S | one-shot: OccultMagicPointSystem.cs:61 -> `RestorePoints` :79-88; OccultGenie.cs:836 | Sim | closed form (due time) | [verified] reg + callee names | Hybrid (several files) |
| S-40 | Lunar events (full-moon zombies, lunacy buff) | G per Sim | LunarCycleManager.cs:91-94, 138; `TriggerLunarEvents` :115-147; full-moon buff in `Autonomy.OnceADayCallback`, Autonomy.cs:680-705 | Sim (reads `CreatedSim`) | must stay live (global random pick; a picked far Sim is promoted or skipped) | [verified] reg + callee names; pick rule [inferred] | Overwatch/HandleLunarCycle, DisableFullMoonLightingSetting |
| S-41 | Alien visit / abduction, NPC mermaid refresh | G | household-owned daily, never persisted: AlienUtils.cs:1136, 1140 (`AlienVisitationCallBack` :1173-1254); NPCMermaidManager.cs:300, 364 | builds Sims | must stay live (spawner; builds go through the one-instance guard) | [verified] reg + callee names | Woohooer/MaleHaveBabyHomeEx; Hybrid/OccultManagerEx |
| S-42 | Sickness checks (Seasons) | S | Sim-owned: HealthManager.cs:339, 390 (`TimedSickCheck` :371-392), 448 | Sim (no alarm with none) | drop | [verified] docs/349 §2.2 | ErrorTrap/DerefHealthManager; Vector/Vaccinate |
| S-43 | Trait alarms and idle logic (absent-minded, anxious to advance, desired item, pet traits) | S | Sim-owned: Sim.cs:52844-52942, 60329-60333 (`RunIdleLogic` :60338-60387); TraitManager.cs:394, 1113 | Sim | drop (re-drawn by `AddTraitAlarms` at startup) | [verified] docs/341 §2; reg | - |
| S-44 | Lottery check, daily | S -> H funds | Sim-owned daily: Sim.cs:61222 -> `CheckForLotto` :50988-51067 (`Household.ModifyFamilyFunds`) | Sim | computed (seeded draw at go-live) | [verified] reg + callee names; who holds the alarm [inferred] | - |
| S-45 | Curfew (warnings, enforcement, police check, NPCs go inside) | G + S | static daily: Sim.cs:53188-53200; SimUpdate.cs:162-187; `MakeWorldNpcSimsGoInHouse`, Sim.cs:53280-53292 | Sim | drop (the plan keeps children home at night) | [verified] reg; plan rule docs/324 §2.3 | StoryProgressionExtra/CurfewScenario; ErrorTrap/DerefSimScriptAdaptorTeenCurfewSneakOutHelper |
| S-46 | Midlife crisis day step | per SD | `MidlifeCrisisManager.OnDayPassed`, MidlifeCrisisManager.cs:324, 810 (caller not read) | SD | drop | [inferred] (wish-driven, NPC effect not read) | ErrorTrap/DerefMidlifeCrisisManager; Overwatch/AgingManagerEx |
| S-47 | Wishes (dreams and promises) | S | `DreamsAndPromisesManager.Update` :826; retest alarm :3224 -> :546-549; refresh in S-06 | Sim (wish owner is a household Sim) | drop | [verified] docs/342 §2.6 O1; "NPCs have none" [inferred] | Dreamer/DreamsAndPromisesManagerEx; NRaas shared DreamCatcher; StoryProgression/ChooseLifetimeWishScenario |
| S-48 | Opportunities (timers, phone turn-in, forced coworker / target) | S | Lot.cs:185, 201; Sim.cs:58428; `Opportunity.TryForceRequirements`, Opportunity.cs:2871-2880, :3056-3065 | Sim (target is built) | must stay live (target of an open opportunity stays T1) | [verified] docs/342 §2.6 O2-O4 | Career/OpportunityBooter; NRaas shared OpportunityEx; ErrorTrap/DerefOpportunity |
| S-49 | Life events (memories) queue | G | task `LifeEventManagerTask`, LifeEventManager.cs:736-757, 1146 | - | drop | [verified] task body names; NPC use [inferred] | - |
| S-50 | Pet-only timers (fleas, pee sniff, untrained horse, starving-pet relationship loss) | S | Sim-owned: Sim.cs:54095, 13075; HorseManager.cs:545; BuffStarvingPet.cs:50 | Sim | drop | [verified] reg; household pets are exempt anyway | - |
| S-51 | Situations a Sim is in (visit, party, wedding, protest, grouping ...) | S | global alarms, 122 reg sites (49 Sim-owned), e.g. VisitSituation.cs:60, InviteToLotSituation.cs:45 | Sim | must stay live (excluded while in a situation) | [verified] docs/341 §2, docs/346 §4.2 | ErrorTrap/DerefNpcParty; Overwatch/CleanupSituations; GoHere/GoHomeEx |
| S-52 | Autonomous visits (who visits whom, cooldowns) | S + lot | meta autonomy `VisitLot`: Lot.cs:2796, 4462-4621; VisitLot.cs:24, 157-390; `VisitSituation.Create`, VisitSituation.cs:1522 | Sim (arrival is EA's) | computed (model proposes inside EA's three cooldowns) | [verified] docs/347 §2; rate I-616-4 [inferred] | StoryProgression/ManagerSituation (`PushVisit`); GoHere/VisitCommunityLotEx |
| S-53 | Meta-autonomy lot demand, hot spots, teen hangout, location opportunities | G per lot | Autonomy.cs:716 (hourly); LotManager.cs:429, 646; `DecideTodaysHotSpotsAndDeadZones`, MetaAutonomyManager.cs:578 | - | must stay live (global, cheap, feeds live Sims) | [verified] reg | Tagger/MetaAutonomySettingKey; OverwatchExpanded/ExtendBarHours |
| S-54 | Once-a-day global pass (minimum funds per household, distant genealogy purge, opportunity call limit, life-event purge) | G per H | Autonomy.cs:677 -> `OnceADayCallback` :680-705; `Household.EnsureMinimumFunds`, Household.cs:3817; SimDescription.cs:6362 | SD / H | closed form (idempotent floors and purges; EA may keep running it) | [verified] callee names; bodies [inferred] | Overwatch/CleanupGenealogy; StoryProgression/ManagerMoney |
| S-55 | NPC parties, seasonal parties | H (host) | NpcParty.cs:56-345 (one-shots), :64; NpcSeasonalPartyManager.cs:48 -> :57-80 | Sims are placed | must stay live (host and guests promoted) | [verified] docs/349 §2.2 | StoryProgressionRelationship/NPCPartyArrivedScenario; StoryProgression/HousePartySituation; ErrorTrap/DerefNpcParty |
| S-56 | Prom, trick-or-treat, holidays | G per teen / H | PromSituation.cs:538, 1025-1056 (builds every teen); HolidayManager.cs:278-347 | builds Sims | must stay live (guard site M1) | [verified] docs/349 §2.3 | StoryProgressionCareer/PromScenario; Tempest/HolidayManagerEx; ErrorTrap/DerefPromSituation |
| S-57 | Roles (start / end, fill in world) | S (role Sim) | Role-owned daily: Role.cs:278-295 (`StartRoleAlarmHandler` :300-307); task at RoleManager.cs:67 | Sim | must stay live (role Sims are never far) | [verified] docs/342 §2.7, docs/324 §5.1 | Register/RoleManagerTaskEx; ErrorTrap/CheckRoleManagerTask; GoHere/RoleSimsIgnoreAllDoorOptions |
| S-58 | Services (spawn loop and service situations) | G per service | task `Services.Simulate`, Services.cs:62-88 -> `Service.Simulate`, Service.cs:170; 82 situation reg sites (74 Sim-owned) | Sim | must stay live (service Sims are never far) | [verified] reg + callee names; docs/324 §3.5 | Register/Register, ServiceSettingKey; Overwatch/CleanupServicePools |
| S-59 | Repo man / social worker for a household | H | Household-owned: Household.cs:3634, 3770 (`TriggerRepoman` :3774-3782) | service Sim | must stay live (service call to a lot) | [verified] reg; T4 residents case open (docs/349 Q3) | Register/Register |
| S-60 | Homeless townie leaving the world | S | `GoToVirtualHome`, Sim.cs:4436-4447, 48161; FakeMetaAutonomySituation.cs:65, 144 | none after | drop (EA already ends with a description only) | [verified] docs/341 §3-4, docs/324 §5.1 | Overwatch/CleanupFakeMetaAutonomy, KillAllHomeless; ErrorTrap/DerefFakeMetaAutonomy |
| S-61 | EA story progression (jobs, promote / demote, relationships, fitness, celebrity, offspring, elder death, occult counts) | G per H / SD | global alarm + task: StoryProgressionService.cs:325-330, 445; `TryOneAction` :359-438; actions in `Sims3.Gameplay.StoryProgression` (PromoteDemote, GetJob, ChangeRelationship, GenerateOffspring, KillElderSim ...) | SD (body actions build one) | must stay live (works on descriptions; body actions promote first; `PromoteDemote` hits hazard C-b) | [verified] docs/324 §4, docs/342 §2.3, docs/349 §2.3 | NRaas StoryProgression replaces it (StoryProgression/Main; shared StoryProgressionServiceEx); MasterControllerProgression |
| S-62 | Household moves by story progression (move in / out, merge, split, emigrate, create) | H | same task; MoveInHousehold, MoveOutHousehold, MergeHouseholds, SplitHousehold (SplitHousehold.cs:191), EmigrateHousehold, CreateHousehold | builds / destroys Sims | must stay live (rebuild the plan after) | [verified] docs/342 §2.3, docs/347 §2.1 | StoryProgression/ManagerHousehold, MoveInScenario; Mover/GameplayMovingModelEx |
| S-63 | Roommate upkeep, daily | H (active) | RoommateManager.cs:503 -> `RoommateValidation` :642-773 | builds Sims | must stay live (household-facing, pays rent to the active household) | [verified] reg + callee names | MasterController/AddRoommate |
| S-64 | Pet pools, strays, wild horses, unicorns, adoption refresh | G | PetPoolManager.cs:250 (`AlarmCallBack` :170-187); PetAdoption.cs:431, 806, 814; StrayPets.cs:71 (`StrayPetHelper` :126-176); WildHorsePool.cs:67; UnicornPool.cs:282, 286 | builds Sims | must stay live (pool spawners; pool pets are not residents) | [verified] reg + callee names | StoryProgression/PetAdoptionScenario; Overwatch/CleanupPetAdoption, StopPetAdoptionSetting; Traveler/WildHorsePoolEx, UnicornPoolEx |
| S-65 | Household scheduler entries (household, shared family inventory, shared fridge) | H | `Simulator.AddObject`: Household.cs:1897; SharedFamilyInventory.cs:112; SharedFridgeInventory.cs:68 | H | drop | [verified] docs/341 §9.8 (entries); no `Simulate` in Household.cs by grep, so "inert" is [inferred] | - |
| S-66 | Bills, weekly | G (active H) | static weekly, never persisted: Mailbox.cs:2380 -> `CreateRegularBillForHousehold` :2570-2647; `Household.UnpaidBills`, Household.cs:469, 712 | H | drop for NPC households | [verified] reg; active household only read here, `Mailbox.cs:2570-2581` (V-060-5) | StoryProgressionMoney/UnifiedBillingScenario (bills NPC households); Ani/ApartmentController |
| S-67 | NPC household funds (pay, pension, floor) | H | `Occupation.PayOwnerSim`, Occupation.cs:3429; `Household.ModifyFamilyFunds`, Household.cs:1210-1260; S-20, S-54 | H | computed (pay per modelled shift in T4; EA's own in T3) | [verified] docs/347 §1.1; docs/324 §3.10 says no model income today, so the class is a proposal [inferred] | StoryProgression/ManagerMoney (`AdjustFunds`); StoryProgressionMoney (module) |
| S-68 | Other weekly mail (book club, blog donation / buyout), evil gnome | G | Mailbox.cs:2381-2385; EvilMagicGnomeUtil.cs:63 | H | drop | [verified] reg; active-only [inferred] | - |
| S-69 | NPC home chores (check mail, empty trash, garden outside) | H lot | lot-owned, never persisted: Lot.cs:8797-8916 | Sim (pushes an interaction) | drop | [verified] reg; effect [inferred] | - |
| S-70 | Nightly lot and NPC clean-up (magic clean, NPC inventory re-seed, vampire fruit, EA stuck check) | G per lot / actor | LotManager.cs:523 -> `CleanUpLotsAndInventories` :600-640; `Sim.SeedNpcInventoryIfNeeded`, Sim.cs:52782; :52610 | Sim (actor loop) | closed form (idempotent reset; re-seed draws at go-live) | [verified] callee names; docs/349 §1.5 for the re-seed | Overwatch/StuckCheck (own stuck check) |
| S-71 | Caregiver monitor (child placeholders when no carer is home) | H | Household-owned repeat: CaregiverRoutingMonitor.cs:134 (-> :144-157); child placeholder 5-min alarm :41; `DematerializeChildren` :340-372 | Sim / placeholder | must stay live (decides EA's own placeholders; adults going far may trigger it, docs/349 Q5) | [verified] docs/349 §1.2 | GoHere/CaregiverMonitorHelper; ErrorTrap/DerefCaregiverRoutingMonitor; Overwatch/RecoverStrandedToddlers |
| S-72 | Vacation / university / future trip timers and term events | H (travelling = active) | Household-owned: Household.cs:3889 (`OneDayPassed` :3919-3938), 3891, 3950-4107; `GameStates.TripLength`, GameStates.cs:631 | H | must stay live (household) | [verified] reg + callee names | Traveler/GameStatesEx, TravelUtilEx, HouseholdEx; DebugEnabler/VacationLength |
| S-73 | Parents away / free vacation | H | Household.cs:3566; ParentsLeavingTownSituation.cs:129 (12 reg) | SD (adults absent) | must stay live (household-facing) | [verified] reg | Overwatch/RecoverMissingSims (skips the group) |
| S-74 | Passport (SimPort) return | S | SD-owned: SimDescription.cs:5316; Passport.cs:107, 110 | SD | closed form (return time; inventory kept in the passport list, docs/341 §9.2) | [verified] reg; docs/341 §9.2 | Overwatch/RecoverMissingSims (skips the group) |
| S-75 | University NPC upkeep (professors, enrolment, social group influence) | G | AcademicCareer.cs:1027 (daily); EA story actions EnrollAcademics, DropOutAcademics, ChangeSocialGroupInfluence | SD | must stay live (own world, description level) | [verified] reg; bodies [inferred] | StoryProgressionCareer/AssignUniversityProfessorsScenario; Career/AcademicHelper; Traveler/ComputerEnrollForUniversityTermEx |
| S-76 | Ghosts from graves (spawn, return to grave) | S (dead) | urnstone-owned + ghost-owned: Urnstone.cs:2247, 2260, 2274 | builds the ghost | computed (seeded schedule; belongs to the far-object side) | [verified] reg; class [inferred] | Overwatch/CleanseTheDead |
| S-77 | Anniversaries (work, wedding), daily | G | Anniversary.cs:37; WeddingAnniversary.cs:39 | SD | drop | [verified] reg; NPC effect [inferred] | - |
| S-78 | Daycare, play dates | H (active) | Daycare.cs:2240-2266, 2864; PlayDateManager.cs:110-129 | Sim | must stay live (active career / household) | [verified] reg; scope [inferred] | Career (module) |
| S-79 | Online dating | S | event listener only, OnlineDatingManager.cs:144, 444 | Sim | drop | [verified] no alarm or task by grep | - |

### 2.2 Per lot, per object and native (O-01 .. O-59, N-01 .. N-17)

"L" = alarm on the owner's lot `AlarmManager` (held when the lot parks), "G" = `AlarmManager.Global`. The tag is about
the driver; where the model itself is a guess the cell says so. Native addresses are quoted from the s3 docs named; no
new disassembly was done in this package. NRaas names are files whose text mentions the EA class (keyword scan, not a
read of each hook). OW = Overwatch, ET = ErrorTrap, SP = StoryProgression.

| Id | Name | Scope | Driver (EA class.method, file:line / address / doc) | Class | Tag | Mods |
|---|---|---|---|---|---|---|
| O-01 | Lot script loop | per-lot | `Lot.Simulate`, threaded, `Lot.cs:8309-8355`; inactive lots sleep 30 ticks (`Lot.cs:784`), commercial lots loop every tick (`ShouldSimulate` `Lot.cs:1985-1994`) | drop | [verified: docs/348 §2.1] | S3PP stage profiler on the walk (N-01) |
| O-02 | Lot alarm dispatch | per-lot | `AlarmManager.Simulate` `AlarmManager.cs:543-625`, one caller (`Lot.Simulate`); late repeat fires once | computed | [verified: docs/346 §1] | OW `YieldAllAlarms`, `CleanupTimers`; ts3fixes `AlarmKillLog` |
| O-03 | Reaction broadcaster pulses (commercial lots too) | per-lot | `Lot.Simulate` -> reactions when `ShouldSimulate` or broadcasters with Sims; `ReactionBroadcaster.Simulate` `ReactionBroadcaster.cs:225` | computed | [verified: docs/331 §3, §4.1] | OW `CleanupReactionBroadcasters` |
| O-04 | Door / portal privacy | per-lot | `Lot.UpdateDoorPrivacy` `Lot.cs:4770`, each loop pass | drop | [verified: docs/331 §3]; recompute at promotion [inferred, I-585-3] | - |
| O-05 | Lot detail priority / display level | per-lot | `Lot.UpdateDetailPriority` `Lot.cs:8357`; 6-11 ms/s (docs/331 §2.1) | must stay live (render-facing LOD request by camera; docs/331 keeps it) | [verified: docs/331 §2.1] | - |
| O-06 | Zombie count and dance stereo (EP7) | per-lot | `Lot.UpdateNumZombiesOnLot` `Lot.cs:8406`; `Stereo.cs:3441` end alarm (G) | closed form | [verified: docs/331 §4.10] | - |
| O-07 | Lot opportunity start / timeout | per-lot | `Lot.cs:185`, `:201` (L, persisted) | must stay live (E1: household-facing, passes through at its real time) | [verified: census; docs/331 §5 E1] | - |
| O-08 | Season change, festival layout, searchlights | per-lot | `Lot.ChangeSeason` `Lot.cs:7864`, yielding alarms `:7838-7888` (G); `SeasonalLotMarker.cs:354`, `:355`, `:1128`; ends in `World.RegenImposter` | computed | [verified: docs/44 §6.1]; "apply once at promotion" model inferred | ts3fixes `seasonimposter`; SP `CleanupLotScenario`; Tempest `SeasonWatch` |
| O-09 | 03:00 lot and inventory cleanup | world, per lot | `LotManager.cs:523` daily (G, not persisted) -> `CleanUpLotsAndInventories` `:600` -> `Lot.MagicallyCleanUp` `Lot.cs:7719` | closed form | [verified: read + docs/44 §6.1]; model inferred | SP Extra `AutoCleanScenario`; SP `CleanupLotScenario`; Register `ServiceCleanup` |
| O-10 | Venue, resort, bar managers | world | `VenueFlowUtility.cs:115-119`, `ResortManager.cs:793`, `:1454` (G) | must stay live (global timers with no object owner are never held, docs/346 §4.3; they act through Sims) | [verified: census]; reason inferred | - |
| O-11 | Plant growth, water, weeds, dormancy | per-object | `Plant.cs:2915` daily 05:00 (L) -> `EvaluatePlantGrowth` `:3731`; dormancy field `:2578` | computed | [verified: docs/346 §4.4, docs/331 §4.5] | ET `CheckHarvestPlantFrostable`, `DerefHarvest*`; OW `HarvestPlantEx`, `CleanupHarvestPlant`; SP Skill `HarvestEx`; Tempest `WeatherWatch` |
| O-12 | Harvestable fade / delete | per-object | `HarvestPlant.cs:704`, `:1128` one-shots (L) | computed | [verified: docs/346 §4.4] | as O-11 |
| O-13 | Auto water: sprinklers, garden station | per-object | `Sprinkler.cs:866`, `:870` daily (L), `:901` repeat (G); `GardenStation.cs:593-595` daily (L) | closed form | [verified: census]; model inferred | Tempest `SprinklerEx`; ET `DerefGardenStation` |
| O-14 | Object spawners (gem, rock, metal, insect, seed) | per-object | `ObjectSpawner.cs:515`, `:530` re-armed one-shots (L, not persisted); subclasses `InsectSpawner.cs:17`, `RockGemMetalSpawner.cs:14` | computed | [verified: docs/346 §4.4, docs/331 §4.4] | ET `DerefObjectSpawner`, `DerefSeedSpawnerRarity`; OW `CleanupCollecting`; Tempest `SeasonWatch` |
| O-15 | Fishing spots | per-object | `FishingSpot.cs:172`, `:174`, `:177` daily (L, not persisted) | closed form | [verified: docs/346 §4.4] | - |
| O-16 | Wildflowers | per-object + world | lifespan `Wildflower.cs:291`, `:491` (L); hourly grow pass `:439` (G, no owner) -> `:447` | closed form | [verified: docs/346 §4.4]; the global pass is not held and must skip parked lots (docs/346 Q4) | none found |
| O-17 | Food spoilage | per-object | `PreparedFood.cs:266`, `:288` one-shot chain (L; G when in an inventory) | closed form | [verified: docs/346 §4.4] | ET `DerefPreparedFood`; ts3fixes `spoilbroadcast` (docs/615) |
| O-18 | Dirty dishes | per-object | `ServingContainer.cs:2489`, `:2501`; group `:690`; single `:672` (L) | closed form | [verified: docs/346 §4.4] | ET `DerefServingContainer`; SP Extra `AutoCleanScenario` |
| O-19 | Trash, litter and vomit piles; outdoor bin rummage; junk pile | per-object | `TrashPile.cs:983`, `:1049`; `LitterPile.cs:78`; `VomitPile.cs:155`; `TrashcanOutside.cs:625` daily; `JunkPile.cs:268` daily roll (L) | closed form | [verified: docs/346 §4.4 for the piles; census for the rest]; the two daily rolls need a seed | ET `DerefPlantDisposeDeadPlant` (same scan group) |
| O-20 | Puddles | per-lot | `PuddleManager.cs:199` repeat, `:491` one-shot with no owner (L); rain removal `SeasonsManager.cs:2838` | computed | [verified: docs/346 §4.4, docs/331 §4.7] | ET `DerefPuddleManager`, `DerefTerrainMopPuddle` |
| O-21 | Cooking appliances mid-cook | per-object | `Stove.cs:754` 1-min repeat `Cook`, `Grill.cs:128`, `Microwave.cs:630`, `ToyOven.cs:619`, `IndustrialOven.cs:2029` (L) | computed | [verified: census]; model inferred (step to done / burnt / fire start) | ET `DerefStove`, `DerefMicrowave` |
| O-22 | Fire: smolder, spread, burn, go out; fireplaces, fire pits, windows, burnt tiles | per-object | `Fire.cs:399`, `:567-579`, `:1067`, `TestSpread` `:703`; `Fireplace.cs:651`, `:1780`, `:1880`, `:2039`, `:2119`; `Windows.cs:1022`, `:1078`, `:1133`; `FirePit.cs:1638`; `BonFire.cs:918`; `FireManager.cs:39`; start gate `FireManager.AddFire` `:160-188` | computed | [verified: docs/331 §4.8, docs/346 §4.4] (E2: promote when the front can reach the household) | ET `DerefFire`, `DerefFireManager`; SP `ArsonScenario`; Tempest `FireplaceEx` |
| O-23 | Smoke detector, burglar alarm | per-object | `SmokeDetector.cs:21` stop one-shot; `BurglarAlarm.cs:88` 1-min repeat (L) | closed form | [verified: census]; handler body not read | - |
| O-24 | Dishwasher, washer, dryer, clothesline cycles | per-object | `Dishwasher.cs:756`, `:775`; `WashingMachine.cs:1427`, `:1429`, `:1430`; `Dryer.cs:394`; `Clothesline.cs:241`, `:242` (L) | closed form | [verified: census]; washer puddle and shake rolls need a seed | ET `DerefDishwasher`, `DerefWashingMachine`, `DerefDryer`; OW `CleanupLaundromat`; SP Skill `PushLaundryScenario` |
| O-25 | Global daily object passes (laundry piles, car headlights, holiday lights) | world | `LaundryManager.cs:79`, `Car.cs:123`, `:124`, `HolidayHouseLights.cs:563` (G, no owner) | must stay live (one world timer each, never held; effect on parked objects is idempotent) | [verified: census]; reason inferred | - |
| O-26 | TV, stereo, computer left on; pool, hot tub, elevator and door timers | per-object | no timer for the "on" state; Sim-session timers only: `TV.cs:1693`, `:4240`, `Stereo.cs:3174`, `Pool.cs:816`, `HotTubBase.cs:2119`, `Door.cs:2287`, `ElevatorDoors.cs:237` | drop | [verified: census lines]; "no state change without a Sim" inferred | OW `TurnOffStereos`, `TurnOffTelevisions`; ET `DerefStereo` |
| O-27 | Breakage, dirtiness, upgrades | per-object | rolled on use, no timer: `RepairableComponent.cs:739`, `UpdateBreakage` `:1184`; `CleanableComponent.cs:550`, `UpgradableComponent.cs:590` (Sim-started) | drop | [verified: read (no alarm in the file), census] | SP `BreakScenario`, `RepairScenario`; ET `DerefRepairableComponent`; Vector `BreakSymptom` |
| O-28 | Fish tanks and bowls | per-object | `FishTank.cs:1272-1274`, `:1332`, per fish `:180`, `:181`, `:325`, `:412`; `FishBowlBase.cs:935`, `:1264`, `:1272` (L) | computed | [verified: docs/346 §4.4, docs/331 §4.5] | ET `DerefFishTank`, `DerefFishBowlBase`; OW Expanded `MoreFishInTank` |
| O-29 | Minor pets and terrariums (EP5) | per-object | `MinorPet.Simulate` threaded `MinorPet.cs:1454-1482`, `SimulateBehavior` `:1682`, `DeathUpdate` `:2059`; `MinorPetTerrarium.cs:1128` dirt repeat | computed | [verified: docs/348 §2.1]; `DeathUpdate` body not read (age model inferred) | ET `DerefMinorPet`; SP Extra `StockTerrariumsScenario` |
| O-30 | Visual-only own-thread objects: bird cage, crowd monster, holo disc | per-object | `BirdCage.cs:1025-1046` (30 ticks); `CrowdMonsterUpdate.cs:21-46` (5 ticks); `HoloDiscManager.cs:129-152` -> `HoloDisc.Update` `HoloDisc.cs:1187` | drop | [verified: docs/348 §2.1, §2.2] | ET `DerefBirdCage` |
| O-31 | Pet feeder, hay pile | per-object | `PetFeedingStation.cs:1097` repeat; `HayPile.cs:276` 1-min repeat (L) | closed form | [verified: census]; bodies not read | - |
| O-32 | Beehive | per-object | `BeekeepingBox.cs:623`, `:624` (30-min state update, honey every N hours) (L) | computed | [verified: census]; state update body not read | ET `DereferenceGameObject` |
| O-33 | Chicken coop, cow plant | per-object | `ChickenCoopClassic.cs:724`, `:1059`, `:1064`, `:1070`; `CowPlant.cs:737`, `:818-829` (L) | closed form | [verified: census]; coop callbacks flagged "shows UI" (E1 check) | ET `DerefChickenCoopClassic` |
| O-34 | Nectar rack ageing | per-object | `NectarRack.cs:684` daily -> `GenerateDailyBottles` `:695` (L) | closed form | [verified: census]; body not read | ET `DerefNectarRackTasteNectar`; SP Money `SellNectarScenario` |
| O-35 | Crafting in progress (inventing, sculpting, alchemy, chemistry, baking, nectar making) | per-object | progress lives in the Sim's interaction; only finish timers such as `NectarMaker.cs:709`, `InventingSkill.cs:1413` (G) | drop | [inferred] (no per-object progress timer found in the census) | SP Skill `MakeInventionEx`, `ContinueSculptureEx`, `MakeNectarEx`; ET `DerefInventionWorkbench` |
| O-36 | Small timed objects: ice sculpture melt, ant farm, solar panel, weather stone, scarecrow | per-object | `SculptureComponent.cs:364`, `:368`, `:441`; `AntFarm.cs:133`; `SolarPanel.cs:133`, `:134`; `WeatherStone.cs:874`; `Scarecrow.cs:229` (L) | closed form | [verified: census]; models inferred | - |
| O-37 | Time machine, time portal | per-object | `TimeMachine.cs:199`, `:750` (G repeat); `TimePortal.cs:1145`, `:2100`, spawn loop `:2276` | must stay live (targets the active household's lot: exempt) | [verified: docs/348 §2.3 for the portal]; time machine inferred | SP `RepairScenario` |
| O-38 | Ghost spawn at graves | per-object | `Urnstone.cs:2247`, `:2260` daily (L), `:2274` (G) | computed | [verified: census]; Sim hand-off to the far-Sim model inferred | OW `CleanseTheDead`; ET `CheckUrnstone`; SP `ManagerSim` |
| O-39 | Magic gnomes | per-object | `MagicGnome.cs:326`, `:554`, `:562`, `:633` (L and G, day timers); seasonal gnome files (G, seeded) | computed | [verified: census]; model inferred | - |
| O-40 | Meteors and meteor showers | world + per-lot | random timers `Meteor.cs:734`, `MeteorShower.cs:649`, `:707` (G); strike steps `Meteor.cs:323-371`, `MeteorShower.cs:294-360` (L) | computed | [verified: census]; model inferred (global roll stays EA's, strike on a parked lot becomes pending events) | OW `CleanupTimers` |
| O-41 | Bills, book club, blog mail | world | `Mailbox.cs:2380-2385` weekly (G, not persisted) -> `:2570`; `Bill.cs:603` daily (L) | must stay live (E1: household money and UI) | [verified: census; docs/331 §5 E1] | OW `MailboxEx`, `GetMailEx`; SP Money `UnifiedBillingScenario`; ET `DerefMailbox` |
| O-42 | Service spawns (newspaper, maid, repo, burglar), roles, ice cream truck | world | `Services.Simulate` `Services.cs:62` (one loop per service, `Service.cs:170`); newspaper made at `Mailbox.cs:1690`, aged by `Newspaper.MakeOld` `Newspaper.cs:302` (no timer); `RoleManagerTask.cs:51-164`; `IceCreamTruckManager.cs:48-61` | must stay live (world loops; their Sims belong to the far-Sim model) | [verified: docs/348 §2.2 + read] | Register `ServiceCleanup`, `RoleManagerEx`; ET `CheckRoleManagerTask`; Traffic `IceCreamTruckManagerEx` |
| O-43 | Tomb objects | per-object | `TombTrap.cs:1795`, `:1799`, `:1807`, `:2094` (L, dropped on reset); `HiddenRoomMarker.cs:268`; `Sarcophagus.cs:1851` | closed form | [verified: census]; phase model inferred | ET `DerefSarcophagus`; SP Extra `AutoCleanScenario` |
| O-44 | Seasons world loop (weather, snow level, lightning) | world | `SeasonsManager.Simulate` threaded `SeasonsManager.cs:4506-4535`; `UpdateSnow` `:2702`; loops over all lots `:1875`, `:2347` | must stay live (E5: one loop per world, visible weather) | [verified: docs/331 §5 E5, docs/348 §2.2 + read] | Tempest `Tempest`, `PercipitationData`, `HolidayManagerEx`; Retuner `SeasonKey` |
| O-45 | Season objects: snowman, snow angel, carved pumpkin, leaf pile | per-object | snowman melts on the weather event (`Snowman.cs:1640`, no alarm); `SnowAngel.cs:528`, `:533`; `CarvedPumpkin.cs:849-916`; leaf pile has no timer | computed | [verified: read + census; docs/331 §4.7] | ET `DerefLeafPile` |
| O-46 | Ambient traffic spawn | world, per lot | `TrafficManager.UpdateTrafficTask.Simulate` `TrafficManager.cs:15-99` (spawn `:69`) | computed | [verified: docs/331 §4.6] | NRaas Traffic `UpdateTrafficTaskEx`; ts3fixes `unseentraffic` (docs/855) |
| O-47 | Ambient car driver | per-object | `LiteDriver` `ScriptTask`, `CarNpcWithNoDriver.cs:21-73`; destroy alarm `:141` | computed | [verified: docs/348 §2.1]; docs/348 says "stays live", docs/331 §4.6 models it: open | ts3fixes `unseentraffic`, `npccarexit` |
| O-48 | Service cars, taxis | per-object | `CarNpcManager.cs:113`, taxi `:393`; teleport helper `:555`, stop helper `:636` 1-min repeat (G) | must stay live (carries a Sim; follows that Sim's owner) | [verified: census + read]; reason inferred | OW `CleanupVehicles`; ET `CheckVehicle` |
| O-49 | Carpool, school bus | world | `CarpoolManager.cs:525`, `:583` weekly pickups (G, not persisted), `:248` honk; `CarBusSchool.cs` | must stay live (pushes Sims; household pickups are E1) | [verified: census] | ET `DerefCarpoolData`; SP Career `SchoolTwoHourCommuteScenario` |
| O-50 | Parked cars, bikes, moored boats | per-object | fade one-shots `ParkingSpace.cs:89`, `BikeRack.cs:86`, `MooringPost.cs:194`; `CarMotiveMobile.cs:90` repeat (L) | drop | [verified: census]; "no state evolves" inferred | OW `CleanupVehicles`; ET `DerefCarOwnable`, `DerefParkingSpace`, `DerefMooringPost` |
| O-51 | NPC houseboat port move | per-lot | `Houseboat.cs:2158` seeded one-shot (L, not persisted), chance `:1242` | computed | [verified: census + read]; a move raises lot event `0xF` (docs/348 §5.3) | - |
| O-52 | Boats, water taxi | per-object | `Boat.cs:832` one-shot (G); `BoatTaxi.cs`, `BoatRoutingComponent.cs`; no periodic driver found | drop | [inferred] | GoHere `AllowBoatRoutingSetting`; OW `CleanupVehicles` |
| O-53 | Horses as mounts, equestrian center | world | `HorseManager.cs:545` repeat (G); `EquestrianCenter.cs:1741`, `:1742`, `:1856` (L) | must stay live (a horse is a Sim: far-Sim model) | [verified: census]; reason inferred | ET `DerefBoxStall`, `DerefRidingPosture` |
| O-54 | Sea life: sharks, kraken, surface spawner (EP10) | per-object | `MarineLifeBase.Simulate` threaded every tick `MarineLifeBase.cs:259-273`; `Shark.cs:353`; `KrakenManager.cs:85`, `:224`; `MarineLifeSurfaceSpawner.cs:373` (G) | must stay live (on the world lot, which never parks) | [verified: docs/348 §2.1] | - |
| O-55 | Tree of Prosperity (Store) | per-object | one-shot loop `TreeOfProsperity.SimulateTree` `TreeOfProsperity.cs:767-857` (0.25 sim-min); alarms `:1049`, `:1151` | closed form | [verified: docs/331 §4.9, docs/348 §2.1] | ET `DerefTreeOfProsperitySimNearTree` |
| O-56 | Bounded one-shot loops (door close, casino dealers) | per-object | `NonAnimatedDoor.cs:632-650`; `BlackjackTable.cs:1624`, `PokerTable.cs:1932`, `RouletteTable.cs:1423` | must stay live (lot is not parked while one is pending) | [verified: docs/348 §2.3] | - |
| O-57 | Yielding alarms (`AlarmOneShot` tasks) | per-lot / world | `AlarmManager.InvokeYieldingAlarm` `AlarmManager.cs:616-625`; 8-13 ms/s (docs/331 §2.1) | computed | [verified: docs/331 §4.3, docs/348 §2.4] | OW `YieldAllAlarms` marks one-shots yielding |
| O-58 | Natural hazards: fallen rock, geyser, springs, island fade | per-object | `FallenRock.cs:53`, `:125`; `GeyserRift.cs:193`, `:203` (G, seeded); `BubblingSprings.cs:68`, `:89`; `UnchartedIslandMarker.cs:610` | computed | [verified: census]; models inferred | - |
| O-59 | Own-thread objects from mods | per-object | any non-EA class with its own scheduler entry | must stay live (E4: a foreign coroutine cannot be paused safely) | [inferred] (docs/348 §4: mod scan not done) | all script mods |
| N-01 | Script scheduler walk | native | ThreadedObjects `0xD7F8B0` (hash map walk, QPC deadline), `ScriptHost_RunTask` `0xD7F000`, TaskObjects `0xD7FC60`, OneShot `0xD74800`; from `0xD81840` | must stay live (it is the scheduler; a paused object still costs one wake per period) | [verified: docs/341 §1.1, §9.7] | S3PP detours `0xD7F8B0`; S3SS limiter `0xD81FDE`; ours `[RouteAsync] TaskServe` (docs/68) |
| N-02 | Native object block + script proxy kept for every object | native | `Object_Allocate` `0x9361D0`; object service update slots are a stub `0x861C50` | drop | [verified: docs/344 §2.1, §2.4; docs/45 §4] (memory, no per-frame work) | - |
| N-03 | Lot scoring and scene streaming | native, per lot per frame | `WorldManager::Update` `0xC6D570` (main) -> `0xC6C290` -> `Lot::SetActive` `0xAC20E0` -> `0xAC1130` / `0xAB4C00` | must stay live (camera-driven; it defines what is in the scene) | [verified: docs/38 §1, docs/348 §5.1] | S3SS object throttle `0xAC1130`; ours `[LotStream]` `0xABD3C0` / `0xABD3E0` |
| N-04 | Scene node and deferred LOD entry per object | native | `Lot_UpdateObjectSceneNode` `0xABFAC0`, `Lot_DeferredLodMap_GetOrInsert` `0xABE900`; read by `WorldService_Update` `0xC7E3C0` (main) | drop | [verified: docs/48 §3, docs/50 §2, docs/344 §2.4] (an inactive lot has no scene nodes) | S3SS lot streaming group |
| N-05 | Scene cull, sort, LOD choice | native, per frame | `Scene_Cull` `0x6E6530`, quadtree `0x6E4F90`, linear `0x6E5880`; `SceneObjMgr_FrameUpdate` `0x701270` | must stay live (render; walks scene objects only) | [verified: docs/48 §4] | - |
| N-06 | Sim-to-render interpolation per object | native, per frame | `FrameDb_ConsumeAndInterpolate` `0x693780`; per object `0x6931A0`, `0x693440`, `0x6934C0`; sim waits in `0x593590` | must stay live (render) | [verified: docs/41 §2.2]; far share not measured | - |
| N-07 | Animation pose pass | native, per tick | pass site `0xD81C73`, pose call `0x571C3C`, EA visibility cull `0x93F920` / `0x93EAF0`, drawn pose (main) `0x9420E0`; BP 55 / IP 42 ms/s | drop | [verified: docs/144, docs/22 §8]; share of far non-Sim objects not measured | ours `unseenanim` (Sims) |
| N-08 | Animation sound events | native | `TrackManager_OnEventSwitch` `0x583AB0` -> `0x583050` -> `0x9442D0` | drop | [verified: docs/35 §2.2] (follows N-07) | - |
| N-09 | Sound emitter position pass | native, per Simulate pass | audio `Update` `0x865E10`: walks the object-sound map, `0x939560` lookup, `0x9436A0` per object with sounds; ~4 ms/s all audio | drop | [verified: docs/35 §2.3]; stopping far looping sounds at park is inferred | - |
| N-10 | Swarm VFX on objects | native | `IC_Swarm_*` `0x7766E0`-`0x777490` post to the Swarm service; main thread renders | drop | [inferred] (docs/44 §7: tags verified, per-effect update not traced) | ts3fixes `cleanupvfx` |
| N-11 | Lights | native, per frame / per lot | `LightManager_FrameUpdate` `0x6B0500` (main); lot lighting `0xADD2C0`, `0xADD440` | must stay live (render, main thread) | [verified: docs/44 §2 callers]; role and far share inferred | - |
| N-12 | Lot imposters | native, per lot | `LotImposter_Build` `0xADAF60` at save (unchanged gate `0xAD9730`); `Lot_MarkImposterDirty` `0xAC3680` from `World.RegenImposter` | computed | [verified: docs/44 §6] (defer the rebuild to promotion or save) | ts3fixes `seasonimposter` |
| N-13 | Locomotion / steering per agent (cars included) | native, per tick | `Locomotion_UpdateAgent` `0x957210` from `0x83CF52`; cars = state 2; obstacle list `0x9573B7` -> `0x85FE10` for walking Sims only | computed | [verified: docs/143] (ambient cars: with O-46 / O-47) | ours `[UnseenThrottle]`, `unseentraffic` |
| N-14 | Routing footprints / obstacles of static objects | native | no periodic refresh found; written on placement and by routes (docs/82-84) | drop | [inferred] | - |
| N-15 | Terrain LOD and collision cells | native, per frame | `WorldTerrain_Update` `0xC845C0` (main), cell swap `0xC2A840` | must stay live (camera-driven, not per object) | [verified: docs/38 §4.2] | - |
| N-16 | Weather render state | native | settings icall `0x7846E0` per tick, consumer `0xD6E350` per frame; camera emitter volume `0xD669D0` + O(lots) effect checks | must stay live (camera-local) | [verified: docs/599, static, not run] | Tempest (script side) |
| N-17 | SpeedTree wind and render | native, per frame | wind `0x712F00`, render `0x7135B0` (main) | must stay live (render) | [verified: docs/34 §4]; cost not measured | - |

### 2.3 Counts

| Class | Sims and households | Lots and objects | Native | Total |
|---|---|---|---|---|
| closed form | 16 | 16 | 0 | 32 |
| computed | 11 | 21 | 2 | 34 |
| must stay live | 28 | 14 | 8 | 50 |
| drop | 24 | 8 | 7 | 39 |
| Total | 79 | 59 | 17 | 155 |

Tags: every driver is [verified] except S-46, O-35, O-52, O-59, N-10 and N-14 (driver [inferred]). The class of a
row is a design proposal in all cases. 63 rows (33 + 30) carry a part marked "inferred" or a body "not read"; FM-2 reads them.

### 2.4 Why 50 rows stay live, and which of them scale

| Reason | Rows | Count | Cost while far |
|---|---|---|---|
| a. The entity is not eligible: it stays `Live` (or is promoted first), so no far work exists | S-03, S-10, S-11, S-18, S-27, S-28, S-29, S-30, S-48, S-51, S-55, S-56, S-57, S-58, O-48, O-53, O-56, O-59 | 18 | none for far entities; counted as pins (§2.5) |
| b. Household-facing: passes through at its real time by rule (§5.2 X4) | S-32, S-59, S-63, S-71, S-72, S-73, S-78, O-07, O-37, O-41, O-49 | 11 | bounded by the household |
| c. World loop: one driver per world | S-40, S-41, S-53, S-61, S-62, S-64, S-75, O-10, O-25, O-42, O-44, O-54, N-01 | 13 | see below |
| d. Render work that follows the camera | O-05, N-03, N-05, N-06, N-11, N-15, N-16, N-17 | 8 | bounded by the view, except N-03 |

Rodney's rule (2026-11-23) is that an exception needs its reason and a later compute proposal, because anything left
live adds up on an unbounded world. Eight rows scale with world size and get one:

| Row | What scales | Later compute proposal | Package |
|---|---|---|---|
| S-53 meta-autonomy lot demand, hourly | lots | score only lots at `Live` or `Parked`; `Stored` and `Born` lots answer from a facet (lot type, open hours) | FM-10 |
| S-61, S-62 EA story progression | pool size per action | picks over the full pool by id with a superset facet and a rejection draw, only the chosen Sim materialises (docs/045 class b, built for 38 of 64 sites) | FM-13 |
| S-40 lunar events, S-64 pet pools | Sims and pools walked per fire | as S-61: pick by facet, promote the picked one | FM-13 |
| O-25 global daily object passes (laundry, headlights, holiday lights) | objects of a class | effect is idempotent: skip parked and paged lots in the pass, apply once at page-in | FM-8 |
| O-44 Seasons world loop | lots walked per pass (`SeasonsManager.cs:1875`, `:2347`) | walk only `Live` and `Parked` lots; a `Stored` lot gets the snow level and season from the world-history ring at page-in | FM-9 |
| N-01 scheduler walk | scheduler entries | none needed below `Parked`: a paged or born lot has no entries. At `Parked` one wake per sleep period remains (s3 docs/341 Q1) | - |
| N-03 lot scoring and streaming, per lot per frame | lot shells | a born or paged lot keeps its shell today; proposal: one coarse test per 512 m square before the per-lot score (docs/019 rings) | FM-10 static first |

### 2.5 Pins

A row of class "must stay live" with reason a or b becomes a pin: a guard that keeps the entity at a tier where EA
still runs the row.

- Sim pins (stay `Live` or `Parked`): running interaction, effect buffs and their alarms, beeper careers, age
  transition due inside the far window, elder near death, pregnancy, open opportunity target, situation, party host
  or guest, prom, role, service.
- Household pins (stay `Resident`): active household, a member selected or of unknown scope, any member pinned, a
  relationship edge to a household Sim (docs/045 related set), roommates, caregiver monitor active, special
  households.
- Lot pins (stay `Live` or `Parked`): active lot, household home and property, a lot a household Sim stands on,
  routes to or holds an interaction on, a pending one-shot loop (O-56), a fire whose front can reach the household
  (O-22, s3 docs/331 E2), a lot with an object of a mod class with its own thread (O-59), a lot opportunity (O-07).
- A pin is a counter with a reason (`fmPin.<reason>`). FM-10 measures the pinned share of the far population before
  any tier below `Parked` is switched on. A pinned share above about half means the lower tiers save little (§8 K7).

## 3. State format

### 3.1 Where records live

| Place | What | When |
|---|---|---|
| Native table in `atlas.asi` (not the Mono heap) | every record of the loaded world, sorted by (kind, key) | always, while the machine is on |
| Host store, new op range 34-39 (`FmHello`, `FmPut`, `FmGet`, `FmScan`, `FmDrop`, `FmCommit`), protocol 7 | write-behind copy, source of the save copy | with `[PagedLots] Oop=1`; file store as the fallback, as `[FarDesc] Host` does today |
| Sidecar `ts3native\atlas\fm\<guid>\{work,save}\<world key>.fmr` | the save copy | written in the save bracket (§4.4) |

Never in the `.sims3` and never in a Sim, lot or object field that EA persists. The work / save rotation, the guid
folder and the copy on Save As are the far description store's (docs/045 §8), reused as is. The host has no general
record op today, so the new range is needed (protocol numbers only grow, `atlas_oop.h:60-68`).

### 3.2 Container

`FMR1` file: header, blocks, trailer. All integers little endian, no float anywhere (distances in centimetres, sim
time in ticks, values in EA's own integer units or fixed point 1/1024).

| Part | Fields |
|---|---|
| Header (32 bytes) | magic `FMR1`, container version u16 (1), min reader version u16 (1), writer build u32, world key u64, stamp ticks i64, stamp Sim count u32, world seed u64 in the first block |
| Block | kind u8, model version u16 (per kind), record count u32, byte length u32, records sorted by key |
| Trailer | record count u32, CRC-32 of all preceding bytes |

Versioning, same rules as s3 docs/343 §4 so one reader rule covers both:

- A reader accepts a file when `min` <= its own container version. Unknown block kinds are skipped and counted.
- Model versions are per kind (`fs` Sim, `fh` household, `fl` lot, `fo` object models, `fv` vehicle, `pg` generator).
  A mismatch discards the blocks of that kind only. Discarded records are derived again (§3.5). There is no migration
  of model state.
- Container migrations are native functions "version n to n + 1", chained, each with a self-test vector. Version 1
  has none.
- The stamp (ticks and Sim count of the world) binds the file to the save it was written with. A file whose stamp
  does not match the loaded world is `stale` and ignored whole.

### 3.3 Records

Sim record, 96 bytes fixed plus extensions:

| Field | Type | Meaning |
|---|---|---|
| `id` | u64 | `SimDescriptionId` |
| `kind`, `tier`, `state`, `why` | 4 x u8 | kind 1; tier of §1.2; state ordinal of s3 docs/345 §4.1; reason of the last transition |
| `flags` | u16 | generated, transient, has snapshot, has ledger, pinned-by-mod |
| `mv` | u16 | model version the record was written with |
| `enteredAt`, `nextDue`, `farSince` | 3 x i64 | ticks: last transition, next scheduled edge (or none), go-far of this episode |
| `ep`, `rev`, `ti` | 3 x u32 | episode, plan revision, trace count (s3 docs/345 §3.1; `ep` and `rev` are PRNG inputs, `ti` is not) |
| `tuneHash` | u32 | hash of the tuning tables read at world load; a change inside an episode promotes the Sim |
| `place` | u8 kind + u64 id | home lot, rabbit hole, venue lot, or transit |
| `to`, `arrive` | u64, i64 | transit only: destination and arrival tick |
| `household` | u64 | owning household record |

Extensions, present by flag:

- Snapshot (48 bytes): per motive a phase in sim minutes (8 x i16) and a had-phase mask; occupation id and level;
  home lot id; school id; outfit category shown. At `Parked` the snapshot is memory only, as s3 docs/345 §9.1 says.
  At `Desc` and below it is part of the record, because EA's state of that Sim stops changing.
- Drift ledger (16 bytes per entry): ledger name u8, other Sim id u64, value i32, spare. Never an entry whose other
  Sim is household, selected or of unknown scope.

Household record, 48 bytes: `id`, kind 2, `tier`, `state`, `flags`, `mv`, `enteredAt`, far description group id u64,
home lot id u64, generator `gen` u32 and `pg` u16 (generated households only), funds baseline i32.

Lot record, 64 bytes plus object entries: lot id u64, kind 3, `tier`, `state`, `flags`, `mv`, `enteredAt` (the tick
the page was written, or the load tick for a born lot), `nextDue`, page generation u32, object entry count u32,
pending event count u16, season and snow level at entry (2 x u8), index into the world-history ring u32.

Object entry, 32 bytes, only for an object whose class has a model row: object id u64, class hash u32 (FNV of the
full type name; the model table maps it to a model id), model u8, phase u8, flags u16, `t0` i64 (tick the phase
started), two model words u32. A held or travelled alarm is not stored here: at `Parked` it is in the hold hook's side
list (s3 docs/346), at `Stored` it travels with the page as the extra root of gap G-137 (docs/016 §6.4).

Vehicle record: the `HouseboatCore.Trip` fields as they are today (hull, origin, dest, depart, arrive, saved
position, up to 64 path points), kind 5, with a version, which `<guid>.boats.txt` lacks.

World block: world seed, world-history ring (weather, season, holiday per day; s3 docs/343 `H` lines), per-world
keys.

### 3.4 Size

[inferred, arithmetic only; FM-5 measures]

| Population | Records | Bytes |
|---|---|---|
| EA world: about 150 far Sims, 60 households, 120 lots with about 15 modelled objects each | 330 + 1,800 entries | about 90 KB |
| Filled 4096 m: 5,000 Sims, 1,500 households, 1,500 lots | 8,000 + 22,500 entries | about 1.5 MB |
| Filled 8192 m: 20,000 Sims, 6,000 households, 6,000 lots | 32,000 + 90,000 entries | about 6 MB |

A generated household that was never created has no record at all (0 bytes, docs/048): its state is `G` plus `F(t)`
with an empty snapshot. Caps: 16 MB per world file and 64 MB per save, then the oldest drift ledgers are folded into
their records and the trace is dropped. Counter `fmBytes`, checked by every queue.

### 3.5 What a lost or refused record costs

| Tier | EA state is in | Record lost, stale or other model version | Player-visible |
|---|---|---|---|
| `Parked`, `Desc` | the `.sims3` (every save flushes these tiers to EA state, s3 docs/345 §9.4) | derived again from EA state after load, new episode | nothing; vanilla load |
| `Stored` Sims | far description group blob + minis in the `.sims3` | derived from the blob with `farSince` = blob stamp; far history since then is re-drawn with a new episode | nothing a household Sim observed (§5.2 X2); unobserved NPC history differs |
| `Stored` lots | page file or `.world` file | fast-forward runs from the page stamp with model defaults | none beyond the page rules of docs/036 |
| `Generated` | nothing | regenerated from the world seed in the `W` block of the seed sidecar; if that is lost too, a new seed | a never-observed population differs (docs/361 §2.4 loss table) |
| `Held` | the `.sims3` (released before every save) | re-held only when world, save id and clock match (docs/042) | none |

Rule that makes this safe: **anything a household Sim observed is in EA state, never only in a record.** §5.2 X2
turns it into a test.

## 4. Transitions

### 4.1 One far test, one viewer set

Today: seed 200 m hourly, houseboat 80 m plus on-screen per minute, paged lots and born lots `FarM=250` plus a
reference walk, rings of 512 m squares, far descriptions by relation graph, long routes by "goal outside the window",
predict by time-to-need within 30 s. The machine has one input for all of them:

- **Viewer set** `V`: camera target and position, every household Sim, the selected Sim, every Sim of unknown scope,
  and the predicted position of each of them along its current route within `HorizonS` (the predict planner of
  docs/050, which already computes it for lots).
- **Near** for an entity = inside the live radius of a viewer, or needed by a viewer within `HorizonS` (time to
  view), or referred to by a household Sim (interaction target, route goal, relationship read by a UI path that
  forces go-live, s3 docs/342).
- **Far** = not near for the dwell time, with the gap of s3 docs/355 between the two radii so that a go-live can
  never be followed at once by a go-far.
- Per tier a larger radius: `Parked` beyond the live radius, `Desc` beyond the far radius, `Stored` beyond the ring
  of 512 m squares that the terrain and lot pagers already use (`[Rings] D1Rings`), `Generated` by the evict test.
  All radii are ini values in metres, none a world-size constant.

The seven private far tests stay as extra guards of their piece (a reference walk, an evict test) and stop being the
trigger.

### 4.2 Live to far

| Step | When | Captured | Destroyed or stopped |
|---|---|---|---|
| `Live` to `Parked` (Sim) | far for the dwell time, at a safe point: empty queue, standing, no situation, no pin (s3 docs/355 GF1-GF7) | snapshot (§3.3), drift baselines | nothing destroyed. Both scheduler entries asleep, removed from the autonomy queue, hidden with EA's low-LOD flags, alarms held |
| `Parked` to `Desc` (Sim) | beyond the far radius, no reader that needs the object (s3 docs/349 P1-P8) | snapshot becomes part of the record; position | the Sim object, through EA's own destroy. Sim-owned alarms die with it by EA's design (S-19, S-29, S-42) |
| `Desc` to `Stored` (household group) | every member at `Desc`, no household pin, group closed under the relation rule (docs/045), home lot `Stored` or none | EA's household export blob, 64-byte facet per Sim, upkeep baselines | the group leaves `sHouseholdList` as EA's emigration does; minis stay |
| `Stored` to `Generated` | generated household only, evict test passes: nothing outside refers to it and its durable state equals the generator (docs/361 §1.3) | nothing | the blob and the record |
| `Live` to `Parked` (lot) | no Sim that EA owns on it, no lot pin | season, snow level, object entries of modelled classes | nothing destroyed; `AlarmManager.Simulate` of the lot is skipped (s3 docs/346 Hook A) |
| `Parked` to `Stored` (lot) | beyond the page radius, reference walk clean (`PagedLots.cs:10-14`) | page of the lot's objects, travelled alarms (G-137), lot record | the lot's objects. The lot shell and `Lot.mSavedData` stay resident (docs/016 §6.4) |
| Hull to `Trip` | unseen NPC houseboat that is sailing (`HouseboatCore.FarGo`) | EA's route points and travel estimate | EA's route; the hull leaves the world |

Three facts the lot steps rest on:

- A timer keeps an absolute due time (`Timer.AlarmDateAndTime`) [verified, V-060-2: `AlarmManager.cs:18-30`], so a
  held or travelled timer needs no re-basing, only a decision at release.
- `AlarmManager.Simulate` drops, without firing, any due timer whose callback target is a script object with no
  proxy [verified, V-060-3: `AlarmManager.cs:565`]. A lot whose objects were paged while its manager kept running
  would lose their timers silently. Hence: a lot is `Parked` (manager skipped) before it is `Stored`, and the paged
  objects' timers travel with the page. Skipping the `Parked` step is not allowed.
- The lot's alarm manager is in `Lot.mSavedData` (`Lot.cs:69`, created at `Lot.cs:3786`) [verified, V-060-4] and
  stays with the lot shell.

### 4.3 Far to live (lazy instantiation)

Trigger: the entity is near (§4.1), or a forced event names it: an EA or mod push, a by-id lookup, a pick, a scope
change, a save flush, a stand-down. Everything runs on the sim thread through one spread queue with a per-frame
budget; priority = time to view; forced events at priority 0 and outside the budget. No go-live while paused
(Rodney 2026-11-26): requests queue by id and drain in (tick, id) order on the first running tick. The one exception
already decided is a by-id lookup of a `Stored` Sim, which loads the EA object back inline also while paused,
because no sim time passes and the answer is then vanilla (Rodney 2026-11-27, docs/045 §8).

Order, each step a precondition of the next:

1. **Ground.** Terrain tiles, heights, paint and the routing tile of the place are resident (existing pagers; the
   long-route tile store for the 512 m tile). Nothing is placed on ground that is not there.
2. **Lot.** `Stored` to `Parked`: page-in through loader A, all or nothing; ids come back as they were (lot load
   restores ids, s3 docs/344). The lot's alarm manager stays skipped.
3. **Objects fast-forward**, before any timer of the lot can fire. For each object entry, in object id order:
   closed-form rows set their fields through EA's own setters from `(phase, t0, now)` with the whole missed periods
   (§1.4); computed rows produce their event list for `(t0, now]` from the seed and replay it through EA's callbacks
   in time order; travelled timers whose effect a model has already applied are re-armed at their next due time and
   not fired again; timers with no model are released and EA fires each once (the generic fallback, O-02).
4. **Lot live.** `Parked` to `Live`: the manager is simulated again. From here EA owns the lot.
5. **Household.** `Generated` to `Stored` is a no-op (the record is the generator's output). `Stored` to `Desc`:
   the group blob is imported with ids kept (EA's travel import), one-step add to the household list.
6. **Household upkeep.** Closed forms on the descriptions: aging days (EA's daily pass keeps running for resident
   descriptions; the model adds only the days spent `Stored`), relationship decay for NPC-NPC pairs, pension and
   floor funds, passport return, career and school drift from the ledger. Every write through the EA setter of
   s3 docs/347 §1. A Sim whose upkeep says "age transition due" or "elder death due" is handed to EA's own path
   live (pin S-27, S-28), not computed.
7. **Sim object.** `Desc` to `Parked`: `SimDescription.Instantiate` at the place of `F(now)`, taken from EA's own
   placement (home lot spawn, rabbit hole slot, venue arrival point), never inside the camera frustum; a Sim whose
   place is in view appears at the nearest out-of-view point and routes in.
8. **Sim live.** `Parked` to `Live`: scheduler entries restored, hide flags cleared, held alarms released so that EA
   dispatches them before the Sim's first live tick, drift applied, contract lines of s3 docs/355 checked (standing,
   empty queue, valid outfit, not at work). The Sim starts from idle and EA's autonomy picks the next action. No
   interaction is forged.
9. **Trace.** One line per step with ids and ticks; counters `fmGoLive.<tier>`.

Failure at any step: the entity goes to EA through EA's own fallback (`Sim.AttemptToPutInSafeLocation(sendHome:
true)`, then EA's reset; a lot that fails page-in follows the damaged-page rule of docs/036) and is counted
(`fmGoLiveFallback`). It is never left half built.

Exact match for what a household Sim can observe is §5.2. In short: the evaluator used by a read while far and by
go-live is the same call at the same tick, so a value shown while far (relationship panel, phone list, map tag) is
the value the Sim arrives with.

### 4.4 Save and load in the middle of far

One save bracket entry, gate and handler `fm`, order 42. This also removes the equal order 40 of `seed` and `fd`
(§6, conflict 1): the machine registers once and calls the pieces in a fixed order.

| Phase | Tiers `Parked`, `Desc`, `Held` | Tiers `Stored`, `Generated` |
|---|---|---|
| Gate | refuse while a transition is in flight, a page-in is running or an evicted household's dispose is pending (docs/048 C6); a travel save cannot be refused and takes the forced path of docs/042 §13 | same |
| Pre | flush: evaluate `F(now)`, objects of `Parked` lots fast-forwarded and their held timers put back for the write (s3 docs/346 Hook B), hide and park marks cleared, `Held` Sims released; EA then writes plain EA state | no flush and no materialise. Transient generated households are promoted or evicted first. Records and page manifests are written to `work\` |
| EA save | vanilla content | far lots saved empty, far groups as minis (relaxed-save rule) |
| Post, only after result 0 | marks set again through the spread queue; `Held` re-held | `work\` copied to `save\`, born manifest committed, copy to the new guid on Save As |
| Failure | a failed step promotes that entity (`fmFlushFailed`), the save goes on | a failed copy refuses the save and loads the groups back (as `FarDesc` does today) |

Load: tables empty; `Begin` makes `work\` = `save\`; the file is checked (CRC, min version, stamp, model versions);
`Parked` and `Desc` records are never read back (every Sim is `Live` or `Desc` after a load and goes far by the
normal rules, with the loaded EA state as the new snapshot); `Stored`, `Generated` and vehicle records are read;
trips are replanned with EA's planner; `Held` re-holds one sim minute after load when world, save id and clock
match. `CleanOnLoad` (s3 docs/343 §7) removes any mark of ours that a crash left in EA state.

A save made with the machine and loaded without Atlas: `Parked`, `Desc` and `Held` entities are plain EA state.
`Stored` lots are empty and `Stored` Sims are missing as far relations (minis only). That is the accepted loss of
the relaxed-save rule, unchanged by this design; the no-mod contract of docs/361 §2.4 (every Sim of the `.sims3` at
a place EA can load, no relationship to a Sim that is not in the save) is checked by the Pre step.

### 4.5 Quit and travel

- Quit to menu and world shutdown: every `Parked` and `Held` entity is restored at once (no budget), then every
  table, index, host store entry (`FmDrop` all, as ops 6, 27 and 32 do today) and hold list is dropped. Counters must
  read 0 at the main menu (`fmRecords`, `fmBytes`, `fmHeld`).
- Travel start: same as quit for `Parked`, `Desc` and `Held`, then EA's travel save through the bracket (kind
  `travel-save`, cannot be refused). `Stored` and `Generated` records of the home world are written with the home
  world's stamp and wait.
- A household Sim never travels as a far entity. A `Held` household Sim left behind stays frozen until fetched
  (Rodney 2026-11-26) and is released before the travel save writes it.
- Arrival in another world: that world's block is read; a world with no block starts with a new seed.

## 5. Household exemption and exactness

### 5.1 Scope

The household rule of AGENTS.md, stated for the machine:

- A household Sim, the selected Sim, the active actor and any Sim whose scope cannot be read never get a far record,
  never change tier and never appear as the other id of a drift entry. No active household known = nothing goes far.
- Their lots (home, property, the lot they stand on, route to or hold an interaction on) and the objects on them are
  never `Parked` or `Stored`.
- A household Sim is a viewer (§4.1). Its only state in the machine is `Held`, which is the freeze Rodney decided
  for a Sim left behind in another region: nothing is computed for it, and it is released exactly (docs/022 §11).
- One predicate, `FarScope.Exempt`, with overloads for `Sim`, `SimDescription`, `Household` and `Lot`, built on
  today's `Scope.HouseholdExempt(Sim)` (`AtlasNative.cs:184-197`). It replaces the private copies in `SeedHouse`,
  `FarDesc`, `PagedLots`, `Rings`, `Predict`, `Born` and `SeedSims` (FM-3). Native code has no predicate of its own:
  it gets the exempt id set pushed from script with a staleness limit, as the long-route guard does; a stale set
  means everything is exempt.

Entry points, each with its own check and counter (the nine of s3 docs/345 §10 plus the Atlas tiers):

| # | Entry point | If the check fails |
|---|---|---|
| A1 | far test, before any go-far | entity excluded; `fmExcl.household` / `selected` / `unknownScope` |
| A2 | each tier step down, on its tick | step refused; `fmHhBlocked` |
| A3 | due-queue drain and each lazy evaluation | promote at priority 0; `fmHhCaughtFar` (must be 0) |
| A4 | scope change hooks: household change, move-in, marriage, selection, active household switch, travel start | promote every record the change touches, then exclude |
| A5 | household group move to `Stored` | group refused if any member, or any Sim related to a member, is exempt |
| A6 | lot park and lot page-out | refused if any exempt Sim is on, lives on, routes to or refers to the lot |
| A7 | drift write and upkeep write, both ids of a pair | pair skipped; `fmDriftHousehold` (must be 0) |
| A8 | alarm hold and travelled alarms | an alarm with an exempt owner, no owner or a household-facing callback is never held |
| A9 | record writer and reader | record refused; `fmRecordHouseholdRefused` (must be 0) |
| A10 | generated household create, evict, promote | exempt = promote, never evict (as `SeedHouse` does today) |

Any of the "must be 0" counters above 0 stands the machine down for the session: every record promoted, no new
go-far until the next world load.

### 5.2 Exactness rules

- **X1 Vanilla for the household.** With the machine on or off, every value of a household Sim, its lot and its
  objects is the same. Tested by twin runs from one rewind snapshot (FM-18).
- **X2 Witness rule.** A fact a household Sim observed is never changed after the fact. Observed = the entity was
  `Live` near a viewer, or a UI path showed it (relationship panel, phone list, map tag, Sim picker; the 37 read
  rows of s3 docs/342). Far evolution starts from the go-far snapshot and must be a continuation EA itself could
  have produced.
- **X3 Read equals go-live.** A read of a far entity at tick t returns exactly what go-live at t would install. One
  evaluator serves both. No second, cheaper approximation for the UI.
- **X4 Household-facing effects pass through.** A timer or event whose effect reaches the household (bills, lot
  opportunities, attraction calls, invitations, parties with a household guest, carpool for a household Sim,
  services called to a household lot) runs live at its real time. Its far owner is pinned or promoted first.
- **X5 Household relationships are EA's.** The model never writes a relationship that has a household Sim on either
  side. EA's daily decay keeps running on it because such a pair keeps both descriptions resident (docs/045).
- **X6 Legal continuation.** Age in days never goes back; a career level changes only through EA's promote and
  demote path; nobody dies or is born while far (elders near death and pregnant Sims are pinned); funds change only
  by modelled pay and EA's floors.
- **X7 Places.** A household lot is never the `place` of a far Sim. Nothing appears or disappears inside the camera
  frustum. A far Sim whose place comes into view while paused appears on the first running tick, out of view, and
  routes in.
- **X8 Determinism.** Same seed, same snapshot, same recorded inputs, same tick = same state, independent of frame
  rate, thread, evaluation order and of how often it was read. Counter-based PRNG keyed by (world seed, id, model
  version, episode, day, revision, slot) as in s3 docs/345 §8.
- **X9 Relaxed only where unseen.** What may differ from a vanilla run is unobserved NPC history only (which
  townie got promoted, when a far plant was harvested). The bar is the one Rodney set for unseen Sims on
  2026-11-06: a change is fine if it does not show when the player looks, and the entity snaps back to EA's exact
  path when it becomes visible.

### 5.3 `[Experimental] HouseholdToo`

Read at **no** site of the machine, with the flag at 0 or 1. The flag lifts an exemption only where the visible
result stays realistic (a cached or worker-computed answer, the exact go-live path) and never on teleports, fakes,
skips, cuts or save changes. Every action of the machine is one of those:

| Action | Kind | `HouseholdToo` |
|---|---|---|
| park a Sim or a lot (stop its updates) | skip | never |
| destroy the Sim object, store the household, generate a household | fake | never |
| page a lot, save far lots empty, keep groups out of the `.sims3` | save change | never |
| place a Sim at the place of `F(t)`; put a hull at its trip point | teleport | never |
| drift, upkeep and fast-forward writes | computed result in place of EA's | never |
| hold or travel an alarm | skip | never |
| `Held` (left-behind household Sim) | freeze, by Rodney's own rule, independent of the flag | not read |
| viewer prediction and read-ahead for household routes (`[Stream] Predict`) | not an exemption: it only loads earlier | not read |

The household-exempt code of the machine therefore does not go through the flag-reading predicates (`HhExempt`,
`Fixes.HouseholdExempt`); it uses `FarScope.Exempt`, which has no flag. This is the same position as s3 docs/345
§10 and docs/346.

## 6. Reuse map

Status of every piece below: built, offline self-checks pass, never run in the game (PLAN.md).

| Piece | Becomes in the machine | Kept as is | Needs changed |
|---|---|---|---|
| Seed-only Sims (`SeedCore`, `SeedHouse`, `SeedRules`, `SeedSims`, `seedsims.cpp`, group 7; docs/048) | tier `Generated` and the household states `Virtual` / `Transient` | generator `G`, looks pool, evict verdicts, promote path, `<guid>.seed.jsonl` `W` line as the home of the world seed | far test from §4.1 instead of 200 m hourly; `F(t)` for a virtual Sim (today a virtual Sim has no behaviour at all); `SeedSims.Virtual` gets its caller (G-546, the `SimDescription.Find` miss path); pool hash into the record (G-542); private scope test replaced; gate order moved under `fm` |
| FZ-1 freeze, frozen park, placement file (`Freeze*`, `Park*`, `freeze.cpp`, groups 4 and 10; docs/022 §11, docs/042) | tier `Held`; its hold list and 96-field shift table are the model for stopping a clock exactly | rule R (shift by hold time), park hide mechanism, save handlers 15 / 20, placement file | stood down in code today (`Freeze.kStandDown`, `Freeze.cs:74`), so nothing changes at runtime until its target is decided. The machine stores `Held` entries and owns the gate; the six open items of docs/042 §15 stay with FZ. Not used for far NPCs: an NPC is computed, not frozen (far-model-compute-everything) |
| FarDock (`FarDock.cs`, `HouseboatCore`, group 14; docs/057 §6.2) | vehicle kind, state `Trip` | route capture, `At(path, depart, arrive, now)`, wake placement, EA docking steps | trip record into the store with a version (`<guid>.boats.txt` has none and is keyed by guid only, needing a 1 m position match); seen test from §4.1; deck Sims join the Sim machine (today they stay live); hide mechanism named in one place (`RemoveFromWorld` here, hidden flags in the park) |
| Long-route planner (`LongRoute.cs`, `longroute.cpp`, host `longroute.inl`, group 13; docs/046) | source of `arrive` for `FarTransit` and of the ground step of §4.3 | tile cut, host tile graph and route query (op 31), native guard `0x760DE1` | LR-7 (NPC hand-off at EA's off-screen exits) and LR-8 (arrival times) were waiting for this machine (G-500): an NPC whose goal is far becomes `FarTransit` with `arrive` from the tile graph instead of a failed plan; pushed NPC set replaced by the exempt set of FM-3 |
| Predict (`Predict.cs`, `PredictCore`, `predict.inl`, group 12; docs/050) | the viewer set and the time-to-view of §4.1 | planner, budget, read-ahead worker | acts on born lots only today: candidates become every `Stored` entity (lots, then household groups); far Sims' places feed `Predict.AddSim`; a demotion actuator (today the retention gate only logs) |
| Far description store (`FarDesc*`, `fardesc.cpp`, `fdstore.inl`, group 11, host ops 19-27; docs/045) | tier `Stored` for Sims; its facet row is the read side of the Sim record | export and import by EA's own paths, group closure rule, by-id and pick hooks (36 / 64 sites), work / save rotation, lookup gate while paused | "near" is in effect "has a Sim object" and any household with a home lot is pinned: with lot tiers a household whose lot is `Stored` may move out; closed forms MH-7 move into the shared upkeep (§4.3 step 6); a rule for generated ids (bit 0); equal gate order 40 with seed removed; stands down with NRaas StoryProgression today (FM-19 decides) |
| Internal-call groups 11-14 | unchanged numbers | - | one new group 15 `Far` for the record table; the script half asks `AtlasNative.Has(15)` |
| Out-of-process host (`oop.cpp`, `atlas-oop`, protocol 6, ops 0-33; docs/025) | home of the write-behind record copy | dependency gate D1-D8, channel, worker thread | new op range 34-39 and protocol 7 (§3.1); host loss = file store, as far descriptions do |
| Paged lots, loader A, born-paged (`PagedLots.cs`, `Born.cs`, groups 2 and 8; docs/020, docs/036) | tier `Stored` for lots, states `Paged` / `Born` | page format, loader, manifest, skip list | page-in gains the fast-forward of §4.3 step 3; a lot must be `Parked` before it is paged (§4.2); born lots get a lot record at load so that their objects' models start at the load tick; G-137 travelled alarms must be built |
| Rings (`Rings.cs`, group 6) | the square grid for the `Stored` radius | imposter logic | viewer list from §4.1 |
| SaveBracket | one entry `fm` at order 42 that calls the pieces | gate / Pre / Post mechanics | order list in the file header lacks `fd` (40 / 50) and `houseboat` (45) |
| s3 `farsim`, `farhold`, `farobj` (ts3fixes, ts3native) | tiers `Live` and `Parked`, and the behaviour models for all tiers | everything | a call surface for Atlas (FM-6): evaluate `F(t)` from a snapshot without a Sim object, advance an object model from `(phase, t0)` to now |

Conflicts between the pieces that the machine removes (found in this pass):

1. Save gate order 40 is registered twice (`SeedSims.cs:101`, `FarDesc.cs:161`); seed's Pre promotes households
   after the far description gate has already copied `work\` to `save\`.
2. One far NPC household can be claimed three ways (far description blob, seed eviction with no mini, freeze of its
   Sim object). The split today is only "has a home lot" [inferred from `FarDesc.cs:465`, `SeedHouse.cs:5-8`].
3. Seven far tests, each rebuilding the viewer list.
4. Four sidecar formats with three key schemes; version fields in three of them.
5. Four catch-up rules: shift by hold time, closed forms at materialise, regenerate, interpolate on a path.
6. Two hide mechanisms and two answers to "is route state saved" (long routes: no; FarDock: yes).
7. NRaas StoryProgression stand-down in two pieces and no check in four.
8. Doc drift: docs/042 §5 calls the placement group 8 (code: 10); docs/045 §3.7 describes page-file storage and an
   order-10 entry (code: `fd\` store, orders 40 / 50).

## 7. Work packages

All switches are new keys in a new `[Far]` section of `atlas.ini`, default 0. `Machine` is the master: 0 off, 1 on,
2 shadow (compute and compare, change nothing). With `Machine=0` every piece behaves as on main today. Estimates are
wall-clock hours for an agent; game time is listed apart. Each package ends with a handoff in `docs/handoffs/`
(scope done, files, switch read-back line, self-test count, queue name, open items).

| Id | Scope | Files | Switch | Self-test | Game queue (written later) | Hours |
|---|---|---|---|---|---|---|
| FM-2 | Census as data. The 155 rows as a CSV with class, source, tag, pin; read the bodies behind the 63 rows with an inferred or unread part; place the `StateMachine` tasks and the three household scheduler entries; scan the compat-set mods for own-thread objects (O-59) | `docs/data/fm-census.csv`, `tools/fm-census.ts`, this doc §2 | none (static) | `--self-check`: one class per row, source and tag present, counts equal §2.3, every "must stay live" row has a reason of §2.4 | none | 5-7 |
| FM-3 | One scope predicate and one viewer set; shadow compare against the seven private copies | new `FarScope.cs`, `native/atlas/farscope.inl`; callers in `SeedHouse`, `FarDesc`, `PagedLots`, `Rings`, `Predict`, `Born`, `SeedSims`, `LongRoute` | `Scope` (0 old tests, 2 compare and log, 1 new) | `tools/selftest/farscope`: truth table incl. unknown scope, stale native set = all exempt, mutants | `atlas-fm-scope`: 2 jobs, about 25 min; `fmScopeDiff` must be 0 | 3-4 |
| FM-4 | Record core and codec, both sides | new `FarRecCore.cs`, `native/atlas/farrec.h` | none (library) | `tools/selftest/farrec` + native test: golden vectors equal on both sides, version and model-version discard, CRC, caps, sorted order | none | 3-4 |
| FM-5 | Record table, host ops 34-39, sidecar, save bracket entry `fm` (order 42), load / stale rules, quit reset, size counters | new `native/atlas/farrec.cpp` (group 15), `native/atlas-oop/fmstore.inl`, `atlas_oop.h`, `SaveBracket.cs` header, new `FarStore.cs` | `Store` | host unit + x86-x64 round trip, savebracket self-test with the new order list, leak check (tables 0 after quit) | `atlas-fm-store`: off, save, load, Save As, quit, travel; 6 jobs, about 75 min | 5-7 |
| FM-6 | Bridge to the s3 models: evaluate a Sim's `F(t)` from a record with no Sim object; advance an object model. Needs a small s3 package (public call surface in ts3fixes, about 1 h there) | new `FarEval.cs`; s3 side named in the handoff | `Machine` | stub-assembly test: version check, missing or old s3 = stand-down with a notice (atlas-requires-apex-modernization), same answers as the s3 golden vectors | none of its own | 2-3 (+1 in s3) |
| FM-7 | Household and description upkeep by closed form (the 16 closed-form rows of §2.1), replacing `FarDesc` MH-7 | new `FarUpkeep.cs`, `FarDescRules*.cs` | `Upkeep` | golden cases per row: n days, edge of an age transition (must pin, not compute), pair with a household Sim (must skip) | `atlas-fm-upkeep`: twin runs, stored arm vs live arm over 3 and 14 sim days; 4 jobs, about 60 min | 4-6 |
| FM-8 | Lot record and the 16 closed-form object rows at page-in; travelled alarms (G-137); "parked before paged" | new `FarLot.cs`, `FarObjModels.cs`, `PagedLots.cs`, `Born.cs` | `Lots` | fake-clock tests per model, missed-period rule, timer applied by a model is not fired again | `atlas-fm-objects-a`: twin runs on one lot per model; 6 jobs, about 90 min | 6-8 |
| FM-9 | The 21 computed object rows: seeded schedules, exposure tables, recorded fires replayed through EA callbacks; fire promotion (E2); Seasons from the world-history ring | `FarObjModels.cs`, new `FarEvents.cs` | `LotEvents` | determinism vectors (same seed = same event list, order independent), replay order | `atlas-fm-objects-b`: 8 jobs, about 2 h | 8-12 |
| FM-10 | Pins of §2.5 as guards with counters; shadow report of the pinned share; static read for the N-03 and S-53 proposals | new `FarPins.cs` | `Machine=2` | truth table per pin, counter names | `atlas-fm-pins`: one EA world and one Atlas test world; 2 jobs, about 30 min | 3-4 |
| FM-11 | Transition engine: due queue, spread queue and budget, the order of §4.3, pause / CAS / build gating, fallbacks; shadow first | new `FarMachine.cs`, `farrec.cpp` | `Machine` | order test (a step never runs before its precondition), paused = queue only, forced events outside the budget, failure = fallback | `atlas-fm-golive`: one repro per step and per fallback; 8 jobs, about 2 h | 8-10 |
| FM-12 | Seed onto the machine (tier `Generated`): `F(t)` for virtual Sims, `Virtual(id)` caller, pool hash, evict test on records | `SeedSims.cs`, `SeedHouse.cs`, `SeedRules.cs` | `Seed` | existing `seedsims` self-test + virtual lookup and evict cases | `atlas-seed2-p3p4-1127` rerun + 3 jobs, about 45 min | 4-5 |
| FM-13 | Far descriptions onto the machine (tier `Stored`): facet = record view, home-lot rule with lot tiers, generated ids, picks for S-40, S-61, S-62, S-64 | `FarDesc*.cs`, `FarDescSites*.cs` | `Sims` | existing `fardesc` self-test + group refusal by lot tier | `atlas-far-desc-1126` rerun + 4 jobs, about 60 min | 5-6 |
| FM-14 | Vehicles: FarDock trips as records with a version; deck Sims handed to the Sim machine | `FarDock.cs`, `HouseboatCore.cs` | `Vehicles` | existing `houseboat` self-test + record round trip | docs/057 §6.3 job spec: 5 scenarios x 2 arms, about 90 min | 3-4 |
| FM-15 | Long routes: NPC with a far goal becomes `FarTransit` with `arrive` from the tile graph (LR-7, LR-8); far places into `Predict`; demotion actuator | `LongRoute.cs`, `Predict.cs`, `PredictCore.cs` | `Transit` | `test-longroute` + arrival vectors; predict self-test with Sim candidates | `atlas-fm-transit`: 4 jobs, about 60 min | 5-6 |
| FM-16 | `Held` in the store and under the `fm` gate. No retarget of FZ-1 (that is docs/042 §15) | `Freeze.cs`, `Park.cs`, `ParkCore.cs` | `Held` | `freeze` and `park` self-tests + store round trip | reuse `atlas-frozen-park-1126`, when FZ-1 has a target | 3-4 |
| FM-17 | Save matrix: save, load, Save As, quit, travel out and back, crash between EA save and Post, no-mod load, lost sidecar, other model version; `CleanOnLoad` | `FarStore.cs`, `SaveBracket.cs`, `tools/atlas-save.ts` | all | savebracket self-test with failure injection | full save matrix (save-change-test-matrix): 12 jobs, about 3 h | 5-6 |
| FM-18 | Determinism and exactness tools: trace hash, offline replay, twin-run compare of the household-observable set (X1-X3) | new `tools/fm-replay.ts`, `tools/fm-twin.ts` | `Trace` | replay of a recorded input file gives the same hash; mutant inputs change it | `atlas-fm-twin`: 4 jobs, about 60 min | 3-4 |
| FM-19 | Mod compat: NRaas StoryProgression, Overwatch, Register, Traveler rows of §2 as stand-down or pin rules; then retire the per-feature triggers and sidecars that the machine replaced | pieces of §6, `docs/027` compat rows | - | compat rule table test | compat set arm: 4 jobs, about 60 min | 5-6 |

Order: FM-2, FM-3, FM-4 in parallel; then FM-5 and FM-6; then FM-7, FM-8, FM-10 in parallel; FM-9 and FM-11; FM-12
to FM-16 in parallel (two build lanes); FM-17 and FM-18 before any switch goes on; FM-19 last. Total 80-105 h of
agent work (plus 1 h in s3), 77 new game jobs and two reruns of existing queues, about 18 h of game time, one job at
a time, on the generated Atlas test worlds (no
judgment on a realistic big world yet).

Measure before build: FM-10's shadow report (pinned share, far population per tier, bytes per tier) is the gain
path. If it shows that the tiers below `Parked` hold little, FM-12 .. FM-15 keep only what their piece already had.

## 8. Risks and kill criteria

| # | Risk | Sign | Action |
|---|---|---|---|
| K1 | A household Sim, lot or object is touched | any "must be 0" counter of §5.1 above 0; twin-run diff in the X1 set | automatic stand-down for the session; lane stops until fixed; never shipped around |
| K2 | A read while far and the go-live disagree (X3), or an observed fact changes (X2) | twin-run diff in the X2 / X3 set; a panel value differing from the arrived Sim | the read site forces go-live instead of using a model value; after one fix round the state or model row is dropped (entity stays one tier up) |
| K3 | Record and `.sims3` drift apart: crash between EA's save and Post, Save As, copied saves, cloud restore | stamp mismatch counted at load; a `Stored` Sim or lot missing after load | stale = ignore whole file and derive (§3.5); if a `Stored` entity cannot be derived the tier stays off. No ON without a clean FM-17 matrix |
| K4 | Mods write, instantiate or reset far entities (NRaas StoryProgression pushes and drift writers, Overwatch `StuckCheck` / `ResetCheck`, Register, Traveler) | `ownerConflict` above 0; `fmGoLive` forced by mod above a few per sim day | stand-down per mod until FM-19; a mod push is always a forced go-live, never refused |
| K5 | Go-live hitches: page-in plus fast-forward plus import plus instantiate in one burst | p99.9 or max frame worse than `Machine=0` in the sweep jobs; `fmGoLiveLate` | budget and pre-expand ring first; object fast-forward sliced per lot; ON only when not worse than off |
| K6 | The census is incomplete: 40 unresolved alarm registrations, 548 object alarm sites under the generic fallback, mod classes, native per-object work not searched (water, physics) | fallback fires above the modelled fires; script error at go-live in a class with no row | unmodelled class = generic recorded-fire fallback, which is EA's own late behaviour; a class that errors is pinned live by class hash |
| K7 | Pins leave little to gain | FM-10: pinned share of far Sims or lots above about 50% | stop after FM-11 with tiers `Live` / `Parked` / `Stored` lots only; no Sim tiers below `Desc` |
| K8 | Built on parts that never ran: every piece of §6 and the s3 far-Sim build are offline only | first game jobs of the pieces fail | the pieces' own queues run before FM-11; a piece that fails its queue is left out of the machine, not patched inside it |
| K9 | No-mod load of a relaxed save | Sim outside the world, relation to a missing Sim, lot empty with residents | Pre-save audit of docs/361 §2.4; counters `saveSimOutsideWorld`, `seedRelStripped` must be 0 in the matrix |
| K10 | Memory: record table, host copy, traces | `fmBytes` above the cap; largest free block lower with the machine on | caps of §3.4; trace off by default; table native, not on the Mono heap |
| K11 | Determinism breaks through an unlisted input (EA random helper, hash order, wall clock, float order) | replay hash differs | no live switch until equal; the input goes on the recorded list or the row leaves the model |
| K12 | The model home is split across two repos | Atlas and s3 versions disagree at boot | FM-6 version check = stand-down with a notice; one model version constant per kind, in s3 |

Kill criteria for the whole design: K1 not fixable for a tier (that tier is dropped); K3 not provable clean (tiers
`Stored` and `Generated` stay opt-in and off); K7 (lower Sim tiers dropped).

## 9. Open questions

Answered 2026-11-27 by the coordinator from Rodney's standing decisions (not a new answer of his):

1. `Stored` and `Generated` records are save data, like the page files (relaxed-save rule of 2026-11-26). They are
   kept in sidecars and never in the `.sims3`. If one is lost, unobserved far history is drawn again (§3.5); they
   need not be recoverable from the `.sims3` alone.
2. Far NPCs are always computed, never frozen (compute-everything rule of 2026-11-23). `Held` stays for the
   left-behind household Sim only; FZ-1 keeps its own open items (docs/042 §15).

For Rodney:

3. The eight scaling rows of §2.4 stay live in the first build with a proposal each. Order of attack after FM-11?

For the orchestrator:

4. FM-6 needs a small s3 package (call surface for the models). It touches ts3fixes, so it merges in an s3 window.
5. Gap ids: this doc lists its gaps in §10 without G numbers; they get numbers in docs/030 at merge.
6. s3 docs/51 has no entry for V-060-1 .. V-060-5 yet (this package wrote in Atlas only).

## 10. Claims and gaps

Verified in this package (Steam 1.67 decompile):

- V-060-1: a late repeating alarm fires once and is re-armed at the first period boundary after now, keeping its
  phase (`AlarmManager.cs:575-581`). Also s3 docs/346 §1.
- V-060-2: a timer stores an absolute due time, callback, repeat length, handle and owner
  (`AlarmManager.cs:18-30`); persisted when its type is below `NeverPersisted` (`AlarmManager.cs:106`,
  `AlarmType.cs:3-8`).
- V-060-3: `AlarmManager.Simulate` removes a due timer without firing it when the callback target is a script object
  with no proxy (`AlarmManager.cs:565`).
- V-060-4: the lot's alarm manager is a field of `Lot.mSavedData` (`Lot.cs:69`), created in `Lot.cs:3786`, disposed
  in `Lot.cs:4096`.
- V-060-5: weekly bills are created for the active household only (`Mailbox.cs:2570-2581`; alarm at
  `Mailbox.cs:2380`). Row S-66 was [inferred] in the first pass.

Inferred:

- I-060-1: EA restores the home world's clock on return from a trip, so per-world tick lines are enough (§1.4).
- I-060-2: record sizes and totals of §3.4.
- I-060-3: a household whose home lot is `Stored` can move to the far description store without a new reader
  problem (§6); the 91 `sHouseholdList` sites of docs/045 were counted, not re-read for lot access.
- I-060-4: the object fast-forward before the lot's manager runs again (§4.3 step 3) leaves no timer that EA fires a
  second time; depends on G-137 as built.
- I-060-5: the pinned share is small enough for the lower tiers to matter (K7); no measurement exists.

Gaps (numbers at merge):

- 63 census rows with an inferred part or a body not read (FM-2); `StateMachine` tasks of 34-35 ms/s with unknown owners
  (s3 docs/331 §2.1); three scheduler entries per household (S-65).
- Native per-object work not searched in the exe: water and pool surfaces, object physics, routing obstacle refresh
  (N-14), animation of non-Sim objects (N-07), Swarm effect updates (N-10).
- Mod scan for own-thread objects not done (O-59); Awesomemod not checked (no source here); EA 1.69 not checked
  (deferred for Atlas).
- Service calls, bills and mail for a household with no Sim object (s3 docs/349 Q3).
- Ambient car driver: s3 docs/348 keeps it live, docs/331 §4.6 models it (O-47).
- Which hidden flags EA persists (s3 docs/345 Q6) decides step "marks cleared" of §4.4.
