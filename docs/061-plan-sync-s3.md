# 061. Plan sync: Boundless Atlas and sims-3-modernization (2026-11-27)

Docs only: nothing built, nothing run. Same content as sims-3-modernization docs/365 (its branch
`docs/plan-sync-dalexlol-1127`); that copy is the one to edit first, this one follows it. Sources read: s3 `PLAN.md`
("Where things stand", "Next tasks"), s3 docs/331, 332, 340, 343, 344, 361; this repo's `PLAN.md` (main `7ed0c75`,
0.3.20), docs/031 §16, docs/059 (branch `docs/gap-sweep-1127`) and docs/060 (branch `design/far-state-machine-1127`).
"s3" means sims-3-modernization. Doc numbers without a repo name in the tables are in the column's repo; in running
text "docs/060", "docs/003", "docs/045", "docs/048", "docs/022", "docs/042" are this repo's and every other number is s3's.
s3 docs/366 (the outside contributor's build plan) is not copied here: it contains nothing about this repo.

Claims are marked [verified] (read in the named doc), [inferred] (my reading, not checked in code) or
[decision] (a standing decision of the maintainer).

## 0. Short answer

- **One rule decides every item.** s3 owns sim-thread, Mono, routing and script fixes and the native hooks that help
  every world. Atlas owns large-world loading, paging, rebase, regions and the far-state machine for big worlds.
  A shared interface is defined once, in the repo that owns the thing it describes, and the other repo calls it.
- **The far work splits by tier, not by entity.** s3 owns what a far Sim or object *does* (the behaviour models) and
  the tiers where EA's object still exists (`Live`, `Parked`) plus the Sim without an object (`Desc`, s3 T4).
  Atlas owns the tiers where EA's state has left the game (`Stored`, `Generated`), the left-behind household Sim
  (`Held`), the record store and the transition engine [verified: Atlas docs/060 §0; s3 docs/340 §1].
- **Seven overlaps found, six resolved by the rule (§3), three points need the maintainer (§6).**
- **Order [decision]:** the first Atlas build ships without the far-Sim machine. Atlas FM-2 onward start next week,
  after the usage reset. s3 builds GC options 1-4 in the week of 2026-11-30. Atlas now also targets EA 1.69; the
  port is building on the second machine.
- **One new s3 package comes out of this:** the far call surface (§4, id `FX-1`), which Atlas FM-3, FM-5, FM-6 and
  FM-8 all need. Atlas docs/060 sized it at about 1 h; with the surfaces listed in §4 it is 2-3 h [inferred].
- **Outside work:** docs/366 is a build plan for an outside contributor's agent. It takes world-level loops, crash
  guards, save-path cost and leaks that grow with world size, all in s3. Nothing in it needs the Atlas repo.

### 0.1 Updates, later on 2026-11-27

- **Who builds the far machines:** the outside contributor (Dalexlol). He has write access to this repository
  (pull requests only; `main` is protected). Ownership by repo in this doc is unchanged; only the builder changes.
  His plan here is docs/062 (FM-2 .. FM-19); the s3 half is s3 docs/366 §7 (FX-1 first, its interface reviewed by
  the maintainers before any FM package starts, then the FS and FO models).
- **Build work this week:** all s3 build work goes to him and the maintainers focus on Atlas. His order: far-Sim
  first, then s3 AP-1 .. AP-9, last GC options 1-4 (s3 docs/366 §8). In §5 step 2 the GC options are therefore no
  longer built by the maintainers; they run the timing A/B when the builds arrive.
- The sentence in §0 that s3 docs/366 needs nothing from this repository holds for its AP packages only.

## 1. Ownership rule

| Area | Owner | Examples |
|---|---|---|
| Sim thread, Mono (interpreter, JIT, GC), routing, script fixes, EA bug fixes, native hooks useful on any world | s3 | GC options 1-4, `simdescindex`, loop cost LC-1..7, caps CP-5..12, `[EaCrashFixes]`, far-Sim and far-object behaviour models |
| World size above 2048 m, paged lots, born-paged regions, region files, rebase, rings, terrain and paint pagers, long routes, houseboats across seams, CAW patches and harness, world generator | Atlas | P0/P1, loader A, `[World8192]`, `[Rebase]`, `[PagedLots]`, `[Stream]`, CAW B7 |
| Far-state machine for big worlds: record, store, tiers below `Parked`, transitions, pieces merged into it | Atlas | FM-2 .. FM-19 |
| Shared interfaces | defined once (§4) | scope predicates, far call surface, sidecar rules, save order, host store ops |
| Game test harness (`tools/harness`, queue files, also the `atlas-*` queues) | s3 | `queue.ts`, `extraAsi`, rewind |
| Renderer, bridge, allocator, launcher | Apex Radiance | unchanged |

## 2. Which item lives where

Status words: built = code exists, offline checks pass, no game run unless said.

| Item | s3 | Atlas | Owner | Status |
|---|---|---|---|---|
| Far-Sim behaviour model (11 states, `F(t)`) | docs/345, FS-1 .. FS-15; FS-1..4 built in shadow (docs/354) | used through FM-6 | s3 | shadow built, not run |
| Far-object models (parked lot, held timers, classes) | docs/331, docs/350, FO-1 .. FO-15; FarLight + FarHold core built (docs/358) | called at page-in by FM-8, FM-9 | s3 | core built, not run |
| Tier `Parked` (object kept, inert) | FS-6..9, FO-3..5 | precondition of paging (docs/060 §4.2) | s3 | partly built |
| Tier `Desc` (Sim as `SimDescription` only, s3 T4) | FS-16 .. FS-19, gated by RX-9 | not built there | s3 | planned |
| Tier `Stored` for Sims (description out of the Mono heap) | none | `[FarDesc]` (Atlas docs/045), FM-13 | Atlas | built, not run |
| Tier `Stored` for lots (paged, born paged) | none; LZ-2..7, LZ-9 parked | `[PagedLots]`, loader A, born-paged; FM-8 | Atlas | built, P1 probe awaiting a run |
| Tier `Generated` (seed-only Sims) | design docs/361, no package | Atlas docs/048 P2-P4, FM-12 | Atlas | built offline |
| Tier `Held` (left-behind household Sim; FZ) | none; `FarHold` is for far NPC timers only | FZ-1, frozen park (docs/022 §11, docs/042), FM-16 | Atlas | built, stood down in code |
| Record format, table, sidecar, save bracket entry | none | FM-4, FM-5 | Atlas | planned |
| Transition engine, far-to-live order | go-far / go-live contract docs/355 (SD-3) for `Live` and `Parked` | FM-11 | split by tier | planned |
| Scope predicate and viewer set | `HhExempt`, `Fixes.HouseholdExempt`, `IsPlayerSim`, the household table | FM-3 (replaces seven private tests) | s3 defines, Atlas calls (§4) | planned |
| Sidecar files | docs/343: `ts3native\far\<key>.far.jsonl` | `ts3native\atlas\fm\...fmr`, `ts3native\lw\`, seed, window and boat files | each its own folder; rules shared (§3.3) | designed |
| Determinism tools | DT-1 offline replay, DT-2 in-game replay | FM-18 replay and twin run | s3 defines the trace hash and input file; Atlas extends | planned |
| NRaas StoryProgression precedence | FS-14, FS-15 | FM-19 | s3 owns the rule table; Atlas reuses it | planned |
| World-level loops that stay live in both designs | docs/356 census; docs/366 packages AP-2 .. AP-4 | compute proposals of docs/060 §2.4 for `Stored` lots only | s3 for `Live` and `Parked`; Atlas for `Stored` at page-in | planned |
| Lazy instantiation of objects | LZ-1 probe and LZ-8 kept; rest parked (docs/344: no-go on EA worlds) | lot paging is the object answer for big worlds | Atlas | see left |
| Test world | WS-5, FS-20, FO-16 run on it | design sheet (its docs/003), generator, CAW build, generated test worlds | Atlas builds, s3 measures | generated worlds load (4096 m, 8192 m) |
| World-size caps, 8192 m patches, rebase, regions, rings, pagers, long routes, houseboat, CAW | none | all | Atlas | built, mostly not run |
| GC options 1-4 | docs/542, docs/290, docs/287 | none | s3 | not built |
| EA 1.69 | RC-3 parity port; `tools/port-run.ts`, `TS3A()` table | port of every Atlas hook (its gap D-015) | each ports its own; s3 owns the mapping tools | Atlas port building |
| Host store (out of process) | none (docs/364: nothing new passes) | `atlas-oop` protocol 6, ops 0-33; FM-5 adds 34-39, protocol 7 | Atlas | built |

## 3. Overlaps and how each is resolved

### 3.1 v0.4.0 far-loop packages against Atlas FM packages

| s3 (docs/340) | Atlas (docs/060) | Overlap | Resolution |
|---|---|---|---|
| FS-1 machine core, FS-6..9 ownership, go-far, held alarms | FM-6 bridge, FM-12 `F(t)` for virtual Sims | who evaluates a Sim's state | s3 only. Atlas calls `F(t)` from a record through FX-1. One model version constant per kind, in s3 (docs/060 K12) |
| FO-6 closed-form classes, FO-7 recorded fires, FO-9 spawners and exposure, FO-11 fire, FO-12 traffic and seasons | FM-8 (16 closed-form object rows), FM-9 (21 computed rows); file list names a new `FarObjModels.cs` in Atlas | the same models would be written twice | Model code lives in s3. The Atlas file is an adapter: lot record, fast-forward at page-in, travelled alarms. FM-8 waits for FO-6; FM-9 waits for FO-7, FO-9, FO-11, FO-12 |
| FS-16..19 tier T4 (description only) | FM-13 far descriptions onto the machine | two ways for a Sim to have no object | Different tiers. `Desc` keeps the description in EA's heap and changes no save: s3. `Stored` moves it out: Atlas. An entity is in one tier at a time; FM-13 does not wait for FS-16 |
| SD-3 go-live contract, FS-11 spread and pre-expand ring | FM-11 transition engine | two engines | SD-3 stays the contract for `Parked` to `Live` (steps 6-8 of docs/060 §4.3). FM-11 owns the steps before it (terrain, page-in, fast-forward, description, upkeep) and calls s3 for the last three |
| DT-1, DT-2 | FM-18 | two trace formats | s3 defines hash and recorded-input file in DT-1; FM-18 adds record and tier events to the same file |
| FS-14, FS-15 | FM-19 | two stand-down rule sets | One rule table in s3; FM-19 adds rows for the lower tiers and retires the per-piece checks |
| LZ-9 page-out precondition API (parked) | FM-8 "parked before paged" | Atlas needs an API that s3 parked | The API (`FarParkLot`, `FarIsLotParked`, `FarReleaseLot`, names from docs/351) becomes part of FX-1. LZ-9 stays parked as a package; FO-16 depends on FX-1 instead |
| FO-15 world-lot and lot-less objects | docs/060 §2.4 rows O-25, O-44, S-53 | world loops | s3 cuts the loop for `Live` and `Parked` lots (docs/366 AP-2..AP-4 first, FO-15 reads their results); Atlas answers for `Stored` lots at page-in |
| WS-0a, WS-0c (listed "Mod" in docs/340 §6.6) | docs/003 design sheet, generator, CAW build | listed in both | Atlas. s3 keeps WS-5, FS-20, FO-16 (runs on the world) |

### 3.2 Seed Sims

- Design: s3 docs/361 (go only for populations generated for Atlas regions; no-go for EA Sims) [verified].
- Build: Atlas docs/048 P2-P4, then FM-12. s3 has no seed package; docs/361 stays as the design reference.
- Touch point 1: a virtual Sim is evaluated by the s3 `F` from a record without a description (docs/361 §4): FX-1.
- Touch point 2: Atlas needs a caller for its virtual lookup on a `SimDescription.Find` miss. The `Find` hook is s3's
  (`simdescindex`, docs/359). FX-1 gives it one miss callback slot; Atlas registers, s3 never knows about seeds.

### 3.3 Sidecar formats

| | s3 (docs/343) | Atlas (docs/060 §3) |
|---|---|---|
| Path | `ts3native\far\<key>.far.jsonl` (+ `.far.repair.jsonl`) | `ts3native\atlas\fm\<guid>\{work,save}\<world key>.fmr`; page files under `ts3native\lw\` |
| Format | JSON Lines, CRC-32 end line | binary `FMR1`, CRC-32 trailer |
| Key | `PlayedKey` (save name, sanitized) | game guid folder |
| Holds | throw-away data: world seed, model versions, carry-over, drift ledgers, history ring, capped event log | records of tiers `Stored` and `Generated`: save data under the relaxed-save rule |
| Lost file | world gets a new seed, far state derived again | unobserved far history drawn again; page files are save data |

Shared rules, defined once in s3 docs/343 and already adopted by docs/060 §3.2 [verified]:
root is `ts3native\` under the game's user folder (lookup `UserSims3Dir`); nothing of ours inside the `.sims3`;
atomic write (temp file, then replace); a stamp binds the file to the save it was written with; missing, damaged,
stale or other-version files are ignored whole and never touch the game save; version rule "reader accepts when
`min` <= own version, unknown blocks skipped and counted, no migration of model state".

Resolution: two formats stay, because the data differs in kind (throw-away against save data). No fact has two
writers: an entity is in one tier at a time, s3 writes carry-over for `Live` and `Parked`, Atlas writes records for
the tiers below. Open: the world seed has two homes today (§6 D1), and the two key schemes differ (§6 D2).

### 3.4 Save order

s3 flushes far state to EA state before every save (`FarSave` hub on the `LoadSaveManager` forwarders, docs/353).
Atlas has `SaveBracket` (orders 10, 20, 40, 42 `fm`, 45, 50) and an open gap for mods that save below
`OptionsModel.SaveGame` (its D-084). Resolution: one save hook site, s3's hub, because s3 runs on every world.
`SaveBracket` registers with it through FX-1. Sequence: Atlas gate (what stays out of the `.sims3`), s3 flush of
`Parked` entities, EA's save, Atlas Post, s3 release [inferred order; FM-5 and FX-1 confirm it in code].

### 3.5 FZ (frozen left-behind household Sim)

Atlas only. It is household-facing, so it is exact (clock shift by hold time), is never a far record, and
`[Experimental] HouseholdToo` is read at no site. s3's `FarHold` holds timers of far NPC Sims and never a household
Sim; the two do not share state. FM-16 puts `Held` entries in the store without changing FZ-1's open target.

### 3.6 Scope predicates

s3's household table is the only source of "household, selected or unknown scope". Atlas FM-3 replaces its seven
private far tests with one `FarScope` that asks s3 through FX-1; a stale or missing answer means everything is
exempt. The lift predicates (`HhExempt`, `Fixes.HouseholdExempt`) are not used by either far design: every far site
is a skip, park, fake or store class site [verified: docs/340 §1.3, docs/060 §5.3].

### 3.7 Host store ops

Defined once in Atlas (`atlas_oop.h`); protocol numbers only grow. s3 has no op and adds none.

## 4. Shared interfaces, defined once

New s3 package **FX-1, far call surface** (ts3fixes public statics plus one ts3native export; no behaviour change,
no switch; 2-3 h agent, no game run; merges in an s3 window):

| Surface | Defined in | Used by |
|---|---|---|
| Scope: is this Sim, lot or object household, selected or unknown scope | s3 (`PlayerSims`, native household set) | FM-3 |
| Evaluate a Sim's `F(t)` from a snapshot without a Sim object; advance an object model from `(phase, t0)` to now | s3 (`FarSimModel`, `FarObj*`) | FM-6, FM-7, FM-8, FM-9, FM-12 |
| Park state: `FarParkLot`, `FarIsLotParked`, `FarReleaseLot`, `FarIsSimHeld` | s3 (`FarHold*`, docs/351) | FM-8, FM-11 |
| Model version constants per kind, surface version | s3 | FM-6 boot check: missing or old s3 = Atlas stands down with a notice |
| World seed read | s3 (pending D1) | FM-12 |
| Save order registration | s3 (`FarSave` hub) | FM-5, FM-17 |
| `SimDescription.Find` miss callback | s3 (`simdescindex`) | FM-12, FM-13 |
| Trace hash and recorded-input file format | s3 (DT-1) | FM-18 |
| Sidecar rules | s3 docs/343 | FM-4, FM-5 |
| Host store ops and protocol | Atlas `atlas_oop.h` | Atlas only |

## 5. Dependencies and order

Game jobs run one at a time on one machine; that is the real bound.

| Step | When | s3 | Atlas | Game machine |
|---|---|---|---|---|
| 0 | now, until the reset | RC verify, no build agents | queues of the built pieces (P0 reruns, P1 probe, loader A, 8192 patches, rebase, rings, born paged) | Atlas correctness jobs, serial |
| 1 | first Atlas build | harness keys it needs are on master | load above 2048 m, paging and regions as their queues pass; no `[Far]` section; seed, far descriptions, FarDock, FZ stay default off | - |
| 2 | week of 2026-11-30 | GC options 1-4 built behind `[GC]` switches (two build lanes); FX-1 | FM-2, FM-3, FM-4 in parallel (static and library work, no game run); EA 1.69 port continues | GC smokes, then GC A/B on clean nights |
| 3 | after FX-1 | far-Sim chain FS-5 .. FS-10 (critical path of docs/340 §6.8), FO-1 .. FO-6 | FM-5, FM-6; then FM-7, FM-10 | FS-4 calibration, FS-10 correctness; `atlas-fm-scope`, `atlas-fm-store` |
| 4 | after FO-6 | FO-7 .. FO-12, FS-11 .. FS-13 | FM-8 (needs FO-6), FM-9 (needs FO-7, FO-9, FO-11, FO-12), FM-11 (after every piece has passed its own queue, docs/060 K8) | timing nights FS-13, FO-14 |
| 5 | after FM-11 | FS-14, FS-15, FS-16 .. FS-19 | FM-12 .. FM-16 in two lanes | their queues |
| 6 | before any `[Far]` switch goes on | RC-1 .. RC-4 | FM-17 save matrix, FM-18 twin runs, then FM-19 (needs FS-14) | full save matrix |

Parallel to every step and outside our lanes: docs/366 (outside contributor).

What blocks what, in one line each:

- FX-1 blocks FM-3 (scope), FM-5 (save order), FM-6, FM-8 (park API). Nothing in s3 waits for Atlas.
- FM-8 and FM-9 are blocked by s3 FO packages; if FO slips, Atlas keeps `[Far] Lots` and `LotEvents` off and ships
  paging with EA's own late behaviour (generic recorded-fire fallback, docs/060 K6).
- v0.4.0 (s3) does not wait for any FM package. Its scope is unchanged: `Live`, `Parked`, `Desc`, default off.
- GC options do not touch far work. They compete only for game time and for the two s3 build lanes.

## 6. Open points for the maintainer

| # | Question | Proposal |
|---|---|---|
| D1 | The world seed has two homes: the s3 far sidecar header (docs/343) and the `W` line of Atlas's seed file (docs/060 §6). | s3 owns it, since far Sims on EA worlds need it without Atlas and Atlas requires s3. Atlas reads it through FX-1 and keeps its `W` line as a copy it checks at load |
| D2 | Sidecar keys: save name (`PlayedKey`) in s3, game guid in Atlas. A renamed or copied save binds differently in the two. | Leave both; the stamp check catches a wrong binding in either. Revisit only if the FM-17 matrix shows a case where one file is accepted and the other refused |
| D3 | EA 1.69: every static read behind FM-2 .. FM-19 and docs/361 was done on Steam 1.67 only. | FM-2, FM-3, FM-4 start on Steam 1.67 next week; each FM package that adds a native site lists it for the port, and no `[Far]` switch goes on for 1.69 before the port has mapped it |
| D4 | Atlas gap D-075: `atlas.asi` hook sites are not in s3 docs/68 or the hook table, so the Apex conflict scan cannot see them. The s3 repo is public, Atlas is private. | Keep the site list in Atlas and let the scan read a second, local table; no Atlas addresses in the public repo |
| D5 | docs/366 leaves out save-changing work for the contributor (`[SaveSlim]` follow-ups), because save changes stay opt-in and a contributor PR merges only when its switch can ship on. | Confirm, or allow one opt-in save-size package as an exception |

Resolved without a question, by the rule: model code home (§3.1 row 2), tier `Desc` against `Stored` (row 3),
LZ-9 (row 7), WS-0a / WS-0c ownership (row 9), FX-1 size (§0), the save hook site (§3.4).

Doc notes: Atlas uses the number 059 on two branches (`059-gap-status-1127`, `059-ea169-editions`); one renumbers
at merge. Atlas docs/060 §9 item 6 (no s3 ledger entry for V-060-1..5) is still open.

## 7. Behaviour on a 4x or streamed world

This doc changes no code. The split it records is the one that scales: s3 work stays proportional to what is near
the household, and everything proportional to world area sits in Atlas tiers that hold no EA object.
