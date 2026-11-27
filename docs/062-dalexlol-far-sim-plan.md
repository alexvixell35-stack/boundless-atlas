# 062. Build plan for Dalexlol's agent: the far machine in Boundless Atlas, FM-2 .. FM-19 (2026-11-27)

Plan only: nothing here is built or run. Written for a coding agent that works for the contributor Dalexlol
(GitHub `alexvixell35-stack`) in this repository. Decision of the maintainer, 2026-11-27: he builds the far-Sim
state machine. This file is the Atlas half. The other half is in sims-3-modernization ("s3"): its
`docs/366-dalexlol-atlas-prep-plan.md` §7 (FX-1, the far call surface, then the far-Sim and far-object models).

Claims are marked [verified] (read in the named file on 2026-11-27), [inferred] or [decision].
"Rodney decides" marks a question only the maintainer answers; do not pick an answer yourself.

## Order of work (read this first)

Decision of the maintainer, 2026-11-27: this week all sims-3-modernization build work is the contributor's, and the
maintainers focus on Atlas loading, paging and rebase. The contributor's order, across both repositories:

1. **Far-Sim first.** s3 AP-0 (preflight), then s3 FX-1 (interface doc, review, build), then the s3 far-Sim and
   far-object models (s3 docs/366 §7) together with FM-2 .. FM-19 here (§5), in the order those sections give.
2. **Then** s3 AP-1 .. AP-9 (s3 docs/366 §4).
3. **Last, lowest priority:** s3 phase G, GC options 1-4 (s3 docs/366 §8).

Nothing of groups 2 and 3 is built in this repository.

## 0. Short answer

- **What you build here:** the 18 packages FM-2 .. FM-19 of docs/060: one record, one scope test, one viewer set
  and one catch-up rule for every far entity (Sim, household, lot, object, vehicle), replacing seven pieces that
  each decide "far" on their own. All of it behind a new `[Far]` section of `atlas.ini`, every key default 0.
- **Start from** Atlas main `58e0535` (0.3.21). Pull requests to `main` only; `main` is protected; never push it.
- **Order across both repos:** (1) s3 FX-1 interface doc, reviewed by the maintainers; (2) FM-2, FM-3, FM-4 here
  (static and library work, they do not call FX-1 yet, except FM-3's switch to the s3 scope answer, which waits);
  (3) s3 FX-1 build; (4) FM-5, FM-6; then the order of §5. No FM package that calls s3 starts before the FX-1
  interface is approved.
- **Effort [from docs/060 §7]:** 80-105 h of agent work, 77 new game jobs and two reruns, about 18 h of game time,
  one job at a time.
- **The first Atlas build ships without the far machine** [decision]. Nothing you merge may change behaviour
  with `[Far] Machine=0`.
- **Read docs/060 first.** It is the specification (census §2, record format §3, transitions §4, household
  exemption and exactness §5, reuse map §6, risks §8). It is on branch `design/far-state-machine-1127`; if that
  branch is not on `origin` when you start, ask for it before FM-2. This file does not replace it.

## 1. Before you build anything

1. Read `AGENTS.md`, `README.md`, `PLAN.md` ("Where things stand", "Plan sync 2026-11-27", "Next tasks"),
   `docs/index.md`. Then s3 `AGENTS.md`, `CONTRIBUTING.md`, `CLAUDE.md`: this repo follows them, and what is
   written here is in addition.
2. Read for this plan: docs/060 (all), docs/061 (who owns what, the overlaps), docs/025 (out-of-process store and
   the dependency gate), docs/045 (far description store), docs/048 (seed Sims), docs/042 and docs/022 §11
   (freeze), docs/046 (long routes), docs/050 (predict), docs/057 §6.2 (far boat), docs/020 and docs/036 (paged
   and born-paged lots), docs/031 §16 (what is on main and how it was merged), docs/052 §4 (the script-half
   lesson, §3 below). In s3: docs/340, 343, 345, 350, 351, 353, 355, 361, 365, 366.
3. Branch from `main` at `58e0535` or later: `feature/fm<N>-kebab-summary`, `research/...`, `bugfix/...`.
   One package = one branch = one pull request to `main`.
4. Doc numbers: the next free number here is 063 (059 is used on two branches and one of them renumbers at merge;
   060 is on its design branch; 061 and 062 are on `docs/plan-sync-1127`). Say the number you take in the PR
   description before you write the file. Gap ids (`G-nnn`) are given at merge by the maintainers: write "G-new".
   Claim ids are per doc (`V-063-1`, `I-063-1`).
5. Every package ends with a handoff in `docs/handoffs/` (scope done, files, switch read-back line, self-test
   count, queue name, open items), an index line and a `PLAN.md` line in the same PR.

## 2. Rules of this repository

- **Pull requests only.** Never push `main`, never force-push a branch someone else works on. The maintainers
  merge. A PR is reviewed against the rules below before merge.
- **No EA content:** no game or Create a World binaries, packages, worlds, decompiled code or saves. Never read,
  use or link leaked EA source. Copies for analysis stay in `game-copy/` and `caw-copy/` (ignored). Quote at most
  an address, a method name or a few instructions, in your own words.
- **Scrub before every push.** The diff must contain no personal path (`C:\Users\<name>`), no machine name, no
  email, no Steam or account id, no name of a player or of a player's Sim, no token or key. Use `<SteamLibrary>`,
  `<Documents>`, `<repo>`. Check with `git diff main...HEAD` and a search for your own user name and machine name.
  This repository is private, but it follows the same rule as the public one, because text moves between them.
- **Nothing from this repository goes into the public s3 repository** beyond what its docs already say: no Atlas
  addresses, no Atlas file contents. A queue file in s3 may name Atlas switches and log lines.
- **Household Sims untouched** (s3 `CLAUDE.md`, quoted in s3 docs/366 §2.1). In the machine (docs/060 §5):
  household Sims, the selected Sim and anything of unknown scope never get a far record; a household Sim left
  behind is `Held` (frozen, exact), never far; `[Experimental] HouseholdToo` is read at no site of the machine.
  Scope comes from s3 through FX-1 (`ScopeOfSim` / `ScopeOfLot` / `ScopeOfObject`); a missing, stale or
  "not available" answer means the entity is exempt. The shared lift predicates of s3 (`HhExempt`,
  `Fixes.HouseholdExempt`) are not called from Atlas: no site of the machine is a realistic-only site.
  Every "must be 0" counter of docs/060 §5.1 is a gate in every game job.
- **Sidecar-only saves.** Records are never in the `.sims3` and never in a field EA persists. They live in the
  native table, the host store and `ts3native\atlas\fm\<guid>\{work,save}\<world key>.fmr` (docs/060 §3). Under
  the relaxed-save rule [decision, 2026-11-26] records of tiers `Stored` and `Generated` are save data like the
  page files; a lost one costs only unobserved far history. A stale or damaged file is ignored whole.
- **Dependency gate: Atlas requires Apex Radiance and sims-3-modernization. There are no fallbacks.** The gate is
  D1-D8 of docs/025 (Apex loaded and its host ready, the Atlas plugin loaded, protocol and page-core hash equal,
  `ts3native.asi` and `ts3fixes` present in the supported version range, channel self-test). A missing or old
  dependency means Atlas stands down for the session with one notice line; it never runs a reduced copy of the
  missing part. FM-6 adds the FX-1 version check to this gate: missing or old s3 surface = the machine stands
  down. Do not write a private fallback for anything s3 answers.
- **Both edition rows for every native site.** Atlas targets Steam 1.67 and EA app 1.69.47 [decision]. A new
  `TS3W.exe` site (hook, patch, read of a game address) gets a Steam row and an EA row in the site table
  (`native/atlas/sites-ea169.json` and the generated header, tools `tools/ea169-sites.ts`,
  `tools/ea169-port-check.ts`; today on branch `feature/atlas-ea169-port-1127`, model in its docs/059
  "One atlas.asi for Steam 1.67 and EA app 1.69"). Until that branch is on `main`, put a table "sites for the
  port" in the PR: Steam address, expected bytes, what the site does. A site with no EA row stays off on EA; it
  never guesses an address. Name the expected bytes at every site and refuse to patch (log and skip) when they
  differ.
- **Switches default 0.** New keys go in `[Far]` of `native/atlas/atlas.ini`. `Machine` is the master: 0 off,
  1 on, 2 shadow (compute and compare, change nothing). With `Machine=0` every piece behaves as on main today.
- **Mark claims**, measure before build, no world-size constants, no gaps, no leaks (tables 0 after quit, size
  counters, a queue job that checks it), pause gating (no sim-state work while paused, in Create a Sim, build or
  buy mode or a menu), regex cases for every regex, light logging with ids and counters: as in s3.
- **Mods without a licence** (NRaas and others) are read for behaviour only: a spec in your own words, a
  citation, never copied code.
- **Commits:** `<gitmoji> <summary>`, a body, last line `Assisted with AI`. No tool-specific trailer.
- **Times** in docs and commits: dates are enough; where a time is needed, UTC.

## 3. Build and stage

### 3.1 Script half

- `node tools/build-mod.ts` builds `mods/atlas/src` into `mods/atlas/out/atlas.package`. It needs the s3 checkout
  beside this one (`../sims-3-modernization`, or `S3M_ROOT`), the reference assemblies in the s3
  `game-copy/assemblies` (`TS3_REF_DIR` overrides) and the .NET Framework C# compiler (`TS3_CSC` overrides).
  Nothing of EA's is copied into this repository.
- The build id is the first 8 hex of a hash over the sources and is logged in the game as
  `atlas:script pkg=<id>`. A queue pins that id.
- `build-mod.ts` **refuses to build without `[assembly: Tunable]`** in `mods/atlas/src` (it is in
  `AssemblyInfo.cs`). Never remove that file or that check.

> **Warning, the main20d lesson (docs/052 §4.3, docs/031 §16.10).** Until 0.3.21 the script half of Atlas never
> ran in the game, in any version. `AtlasMod` had no `[assembly: Tunable]`, so EA's tuning pass skipped the
> assembly and never ran `Atlas.Instantiator` [verified, decompiled]. Every build before that was "built, offline
> self-checks PASS", and all of that was true and said nothing about the game. What follows for you:
>
> 1. **Offline self-checks do not prove that code runs.** A package is not done until a game job shows its
>    read-back line.
> 2. The first job of every queue requires the script line `atlas:script pkg=<id>` with your build id, requires
>    your feature's own ready line, forbids `^atlas:script init failed: `, and forbids
>    `tuning: broken script mod AtlasMod` in `ts3native.log`.
> 3. A smoke may wait on `AtlasNative.Groups()` with `stage` = `load-finished`. `stage` = `""` means the static
>    constructor never ran: that is a build or packaging fault, not a feature fault.
> 4. Run with `[IlPatch] Enabled=1` and `ilp_tuneisolate=1` in the s3 ini, so that a type-load failure in
>    `AtlasMod` cannot stop tuning for every script mod after it.
> 5. Every piece listed in docs/060 §6 was built before 0.3.21. Treat each one as never run: its own queue passes
>    before the machine builds on it (docs/060 K8), and a piece that fails its queue is left out of the machine,
>    not patched inside it.

### 3.2 Native half

- `native\atlas\build.cmd` builds `atlas.asi` (32-bit, static CRT) into `native\atlas\out\` (or `%ATLAS_OUT%`).
  It needs Visual Studio with the x86 C++ tools and Node. Warnings are errors. The out-of-process plugin is in
  `native/atlas-oop`; the page-core hash is compiled into both and compared by the store's `Hello`, so build both
  from the same tree.
- A new internal-call group takes the next free number (docs/060 names group 15 `Far`); the script half asks
  `AtlasNative.Has(15)` and waits for the native Ready state. Protocol numbers and op numbers only grow
  (docs/060: ops 34-39, protocol 7).
- Self-checks: the node self-tests under `tools/selftest/<name>/`, the native self-checks run through `rundll32`
  as docs/031 §16 lists them, and the host unit tests of `native/atlas-oop`. A PR lists each with its count.
  New logic gets a self-test with at least two mutants that must fail.

### 3.3 Staging for a game run

Game runs use the s3 harness; this repository has none. A staged set is two folders in the s3 `game-copy/`
(ignored there), laid out like the existing sets `atlas-main20c-1127` and `atlas-main20d-1127`
(docs/031 §16.9, §16.10):

- `game-copy/<set>/atlas.asi` (and `atlas-oop.dll` when it changed), with the SHA-256 that the queue names;
- `game-copy/mod-sets/<set>/atlas.package` with a `set.json` (set name, file, bytes, SHA-256, a note naming the
  Atlas commit and the script build id).

Name a set `atlas-fm<N>-<mmdd>`. Never overwrite a staged set: a new build is a new set.

## 4. Game queues, run through s3

- Queue files live in s3 `tools/harness/queues/atlas-*.json` and are run with the s3 `tools/harness/queue.ts`.
  A new or changed queue is an s3 pull request; harness and queue changes merge there only between game runs.
- Keys an Atlas job uses [verified: `atlas-lotseam-1127.json`]: queue level `note`, `stopQueueOnFail`,
  `regexCases`; job level `id`, `note`, `asi`, `iniBase`, `fixesPackage`, `modSet` (the staged package set),
  `extraAsi` (`asi`, `sha256` (required), `ini` (the `atlas.ini` keys of the job, written as `Section.Key`),
  `logRequire`, `logForbid` for `atlas.log`), `ini` (s3 keys), `save`, `run`, `rewind`, `noiseCheck`,
  `scriptErrorsMax` (0), `timeoutMin`, `pinReason`.
- Every regex gets one real line it must match and one it must not, in `regexCases`.
- The first job pins the start line of the build (`^atlas 0\.3\.<n> ... `), the script line with the build id,
  and reads every `[Far]` switch back from the log.
- Baseline of every run: the s3 current build pair plus Apex Radiance with its bridge (Bin state `apex`). Never
  test without it. One game job at a time.
- Worlds: the generated Atlas test worlds and the EA worlds. No judgment about a realistic big world yet
  [decision]: say what a job proves on its world and nothing more.
- A failed or hollow job: read the log, fix, rerun the smallest job. A crash or hang on a build of yours is your
  code's fault until the fault address says otherwise.

Queues named by docs/060 §7, one per package: `atlas-fm-scope`, `atlas-fm-store`, `atlas-fm-upkeep`,
`atlas-fm-objects-a`, `atlas-fm-objects-b`, `atlas-fm-pins`, `atlas-fm-golive`, `atlas-fm-transit`,
`atlas-fm-twin`; reruns of `atlas-seed2-p3p4-1127`, `atlas-far-desc-1126`, `atlas-frozen-park-1126`. Add the date
suffix `-<mmdd>` when you write them.

## 5. Packages FM-2 .. FM-19

All switches are keys of `[Far]` in `atlas.ini`, default 0. Hours are agent time; game time is listed apart.
"s3 needs" names what must exist in s3 first (docs/061 §3, §4, §5). For each package the PR contains: the files,
the switch read-back line, self-test counts with mutants, the queue digest, the "must be 0" counters, the sites
for the port, the handoff.

| Id | Build exactly this | Files | Switch | s3 needs | Self-test | Game queue | Hours |
|---|---|---|---|---|---|---|---|
| FM-2 | Census as data: the 155 rows of docs/060 §2 as a CSV with class, source, tag, pin. Read the bodies behind the 63 rows that have an inferred or unread part. Place the `StateMachine` tasks and the three household scheduler entries. Scan the compat-set mods for own-thread objects | `docs/data/fm-census.csv`, `tools/fm-census.ts`, docs/060 §2 | none | - | `--self-check`: one class per row, source and tag present, counts equal docs/060 §2.3, every "must stay live" row has a reason of §2.4 | none | 5-7 |
| FM-3 | One scope predicate and one viewer set; shadow compare against the seven private copies. The scope answer comes from s3 FX-1; until FX-1 is built, only the viewer set and the shadow compare of the old tests against each other | new `FarScope.cs`, `native/atlas/farscope.inl`; callers in `SeedHouse`, `FarDesc`, `PagedLots`, `Rings`, `Predict`, `Born`, `SeedSims`, `LongRoute` | `Scope` (0 old tests, 2 compare and log, 1 new) | FX-1 scope calls | truth table incl. unknown scope, stale native set = all exempt, mutants | `atlas-fm-scope`: 2 jobs, ~25 min; `fmScopeDiff` must be 0 | 3-4 |
| FM-4 | Record core and codec on both sides: the `FMR1` container of docs/060 §3.2-§3.3, little endian, no float, CRC-32, version rules equal to s3 docs/343 §4 | new `FarRecCore.cs`, `native/atlas/farrec.h` | none (library) | - | golden vectors equal on both sides, version and model-version discard, CRC, caps, sorted order | none | 3-4 |
| FM-5 | Record table (group 15), host ops 34-39 and protocol 7, sidecar, save bracket entry `fm` at order 42, load and stale rules, quit reset, size counters | new `native/atlas/farrec.cpp`, `native/atlas-oop/fmstore.inl`, `atlas_oop.h`, `SaveBracket.cs` header, new `FarStore.cs` | `Store` | FX-1 `SaveOrderRegister` (docs/061 §3.4) | host unit and x86-x64 round trip, save bracket self-test with the new order list, leak check (tables 0 after quit) | `atlas-fm-store`: off, save, load, Save As, quit, travel; 6 jobs, ~75 min | 5-7 |
| FM-6 | Bridge to the s3 models: evaluate a Sim's `F(t)` from a record with no Sim object; advance an object model; the FX-1 version check in the dependency gate | new `FarEval.cs` | `Machine` | FX-1 built | stub-assembly test: version check, missing or old s3 = stand-down with a notice, same answers as the s3 golden vectors | none of its own | 2-3 |
| FM-7 | Household and description upkeep by closed form (the 16 closed-form rows of docs/060 §2.1), replacing `FarDesc` MH-7 | new `FarUpkeep.cs`, `FarDescRules*.cs` | `Upkeep` | FX-1 | golden cases per row: n days, the edge of an age transition (must pin, not compute), a pair with a household Sim (must skip) | `atlas-fm-upkeep`: twin runs, stored arm against live arm over 3 and 14 sim days; 4 jobs, ~60 min | 4-6 |
| FM-8 | Lot record; the 16 closed-form object rows applied at page-in **by calling the s3 models**; travelled alarms (G-137); "parked before paged" | new `FarLot.cs`, `FarObjModels.cs` (an adapter, no model code), `PagedLots.cs`, `Born.cs` | `Lots` | s3 FO-6; FX-1 park calls | fake-clock test per model call, missed-period rule, a timer applied by a model is not fired again | `atlas-fm-objects-a`: twin runs on one lot per model; 6 jobs, ~90 min | 6-8 |
| FM-9 | The 21 computed object rows through the s3 models: seeded schedules, exposure tables, recorded fires replayed through EA's callbacks; fire promotion; Seasons from the world-history ring | `FarObjModels.cs`, new `FarEvents.cs` | `LotEvents` | s3 FO-7, FO-9, FO-11, FO-12 | determinism vectors (same seed = same event list, order independent), replay order | `atlas-fm-objects-b`: 8 jobs, ~2 h | 8-12 |
| FM-10 | Pins of docs/060 §2.5 as guards with counters; shadow report of the pinned share, far population per tier and bytes per tier; static read for the N-03 and S-53 proposals | new `FarPins.cs` | `Machine=2` | - | truth table per pin, counter names | `atlas-fm-pins`: one EA world and one Atlas test world; 2 jobs, ~30 min | 3-4 |
| FM-11 | Transition engine: due queue, spread queue and budget, the order of docs/060 §4.3, pause / Create a Sim / build gating, fallbacks; shadow first. The last three steps (Sim object out of view, alarms released, idle start) are s3's go-live contract (s3 docs/355) and are called, not rebuilt | new `FarMachine.cs`, `farrec.cpp` | `Machine` | s3 FS-7; every piece of docs/060 §6 has passed its own queue | order test (a step never runs before its precondition), paused = queue only, forced events outside the budget, failure = fallback | `atlas-fm-golive`: one repro per step and per fallback; 8 jobs, ~2 h | 8-10 |
| FM-12 | Seed onto the machine (tier `Generated`): `F(t)` for virtual Sims, the `Virtual(id)` caller, pool hash, evict test on records | `SeedSims.cs`, `SeedHouse.cs`, `SeedRules.cs` | `Seed` | FX-1 `EvalSim`, `FindMissRegister`, `WorldSeed` (D1) | existing `seedsims` self-test plus virtual lookup and evict cases | rerun `atlas-seed2-p3p4-1127` plus 3 jobs, ~45 min | 4-5 |
| FM-13 | Far descriptions onto the machine (tier `Stored`): facet = record view, home-lot rule with lot tiers, generated ids, picks for S-40, S-61, S-62, S-64 | `FarDesc*.cs`, `FarDescSites*.cs` | `Sims` | FX-1 `FindMissRegister` | existing `fardesc` self-test plus group refusal by lot tier | rerun `atlas-far-desc-1126` plus 4 jobs, ~60 min | 5-6 |
| FM-14 | Vehicles: far boat trips as records with a version; deck Sims handed to the Sim machine | `FarDock.cs`, `HouseboatCore.cs` | `Vehicles` | - | existing `houseboat` self-test plus record round trip | docs/057 §6.3 job spec: 5 scenarios x 2 arms, ~90 min | 3-4 |
| FM-15 | Long routes: an NPC with a far goal becomes `FarTransit` with `arrive` from the tile graph (LR-7, LR-8); far places into `Predict`; a demotion actuator | `LongRoute.cs`, `Predict.cs`, `PredictCore.cs` | `Transit` | - | `test-longroute` plus arrival vectors; predict self-test with Sim candidates | `atlas-fm-transit`: 4 jobs, ~60 min | 5-6 |
| FM-16 | `Held` in the store and under the `fm` gate. No retarget of FZ-1 (that is docs/042 §15) | `Freeze.cs`, `Park.cs`, `ParkCore.cs` | `Held` | - | `freeze` and `park` self-tests plus store round trip | reuse `atlas-frozen-park-1126`, when FZ-1 has a target | 3-4 |
| FM-17 | Save matrix: save, load, Save As, quit, travel out and back, crash between EA's save and Post, load without the mod, lost sidecar, other model version; `CleanOnLoad` | `FarStore.cs`, `SaveBracket.cs`, `tools/atlas-save.ts` | all | FX-1 save order | save bracket self-test with failure injection | full save matrix: 12 jobs, ~3 h | 5-6 |
| FM-18 | Determinism and exactness tools: trace hash, offline replay, twin-run compare of the household-observable set (X1-X3). Trace hash and recorded-input file are the s3 DT-1 format, extended with record and tier events | new `tools/fm-replay.ts`, `tools/fm-twin.ts` | `Trace` | s3 DT-1 | replay of a recorded input file gives the same hash; mutant inputs change it | `atlas-fm-twin`: 4 jobs, ~60 min | 3-4 |
| FM-19 | Mod compatibility: NRaas StoryProgression, Overwatch, Register, Traveler rows as stand-down or pin rules, from the one rule table in s3; then retire the per-feature triggers and sidecars that the machine replaced | pieces of docs/060 §6, docs/027 compat rows | - | s3 FS-14 | compat rule table test | compat set arm: 4 jobs, ~60 min | 5-6 |

**Order.** FM-2, FM-3, FM-4 in parallel; then FM-5 and FM-6; then FM-7, FM-8, FM-10 in parallel; FM-9 and FM-11;
FM-12 .. FM-16 in parallel, two at a time; FM-17 and FM-18 before any switch goes on; FM-19 last.

**Measure before build.** FM-10's shadow report is the gain path. If it shows that the tiers below `Parked` hold
little (pinned share of far Sims or lots above about 50%, docs/060 K7), stop after FM-11 and report: FM-12 ..
FM-15 then keep only what their piece already had.

**Kill criteria** (docs/060 §8) are binding: a household Sim, lot or object touched (K1) stands the feature down
and stops the lane until fixed; a tier whose records cannot be proven clean against the `.sims3` (K3) stays off;
a mod's push is always a forced go-live, never refused (K4).

**Acceptance of every package:** self-tests pass with their mutants failing; the queue passes on the staged set
with the read-back lines of §3.1; every "must be 0" counter is 0; script errors 0; with `Machine=0` the log
equals the build before the PR apart from the version line; table sizes 0 after quit; the handoff is written.

## 6. Leads moved here from the s3 plan (AP-5, overrun scan round 2)

s3 docs/366 package AP-5 scans `TS3W.exe` for readers of world-size tables that lack a bounds or null test. Its
lead L1 is written there without addresses. The addresses, Steam 1.67 [inferred from the large-world load tests;
verify each]:

- terrain cell lookup `0xC2A470` returns null for a cell outside the built grid; about 14 callers; uniform-grid
  null cells are the same class (gap D-003 of docs/059, G-004, G-009, G-255, G-257, G-259, G-261);
- one fault of this class: `0xC2C1B5`, on generated thin worlds of 4096 m and 8192 m, where the paint header kept
  the template's cell records (docs/017 §2). It was not seen again in the 2026-11-27 loads.

The scan tool and the guards (`[EaCrashFixes]` keys) are s3 work and go in s3 pull requests. Write these two
addresses in the s3 scan result only as rows of its site table, like any other site you verified yourself.

## 7. Resolved conflicts and open questions

Resolved (docs/061 §3; do not reopen in a build package):

1. **Model code home.** docs/060 §7 lists a new `FarObjModels.cs` for FM-8 and FM-9. It is an adapter. The object
   and Sim models are s3 code; Atlas calls them through FX-1. One model version constant per kind, in s3.
2. **Sim without an object.** s3 tier `Desc` (its FS-16 .. FS-19) and Atlas tier `Stored` (FM-13) are different
   tiers; an entity is in one at a time; FM-13 does not wait for FS-16.
3. **Park API.** s3 package LZ-9 is parked; its API (`FarParkLot`, `FarIsLotParked`, `FarReleaseLot`) is part of
   FX-1. A lot is `Parked` by s3 before Atlas pages it.
4. **Save hook.** One site, the s3 `FarSave` hub. `SaveBracket` registers with it through FX-1. Sequence: Atlas
   gate, s3 flush of `Parked` entities, EA's save, Atlas Post, s3 release [inferred; FM-5 confirms it in code and
   reports if it must differ].
5. **Scope.** One source, s3's household table through FX-1; FM-3 retires the seven private tests.
6. **Trace format and StoryProgression rules.** Defined in s3 (DT-1, FS-14); FM-18 and FM-19 extend them.
7. **Test world.** Built and generated here; s3 measures on it.
8. **FX-1 size.** docs/060 put the s3 part of FM-6 at about 1 h. It is a package of its own, 3-4 h with its
   interface review (s3 docs/366 §7.3).

Open, **Rodney decides** (docs/061 §6; build nothing that depends on an answer you assume):

| # | Question | Proposal on the table | What waits for it |
|---|---|---|---|
| D1 | The world seed has two homes: the s3 far sidecar header and the `W` line of the seed file here | s3 owns it; Atlas reads it through FX-1 `WorldSeed()` and keeps the `W` line as a copy it checks at load | FM-12; the `WorldSeed()` call of FX-1 |
| D2 | Sidecar keys: save name in s3, game guid here | leave both; the stamp check catches a wrong binding; revisit if the FM-17 matrix shows a case where one file is accepted and the other refused | FM-5, FM-17 (build as today until decided) |
| D3 | EA 1.69: every static read behind FM and s3 docs/361 was done on Steam 1.67 only | FM-2, FM-3, FM-4 start on Steam; each package lists its sites for the port; no `[Far]` switch goes on for 1.69 before the port has mapped them | every package with a native site (FM-3, FM-5, FM-11) |
| D4 | Gap D-075: `atlas.asi` hook sites are not in the s3 hook table, so the Apex conflict scan cannot see them; s3 is public | keep the site list here and let the scan read a second, local table; no Atlas addresses in the public repository | none of FM; do not add Atlas sites to s3 files |

Also open from docs/060 §9: the order of attack on the eight world loops that scale with world size (item 3,
Rodney decides after FM-11), and the missing s3 ledger entries for V-060-1 .. V-060-5 (the maintainers add them).

## 8. Reporting

Comment on the package's issue or PR when you start, when a static check says "do not build" (with the reason),
and when the PR is up. "Do not build" is a valid result: put the finding in the doc and open a research PR.
