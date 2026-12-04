# Handoff: Rd unclassified fields + walk time (2026-12-04, branch `bugfix/rd-unclassified-fields-1204`)

Input: known-cases rerun2 (s3 queue `atlas-knowncases-rerun2-1204`, build 1204f): objects-park `unclassified 195 in 60
fields`; forcefallback-sv `RESULT FAIL rebase 0 0 ... unclassified 1556 in 69 fields, TRUNCATED, 60673 ms` (78 distinct
keys over both logs, every one listed with `Rd row: unclassified`).

## Done (committed on the branch)
- `RebaseWalk.kTable`: 29 EA/NRaas rows (writers and readers read in the 1.67 decompile and NRaas Overwatch, read only)
  and 104 rows for every Vector3 field of s3 `mods/ts3fixes` and `mods/ts3agent` (own state: world positions shift with
  zero-unset; lot records dropped by their own lot-moved check (SpotVerdicts, SemLot, UfLotGeo) are left because they also
  hold world-cell keys the walk cannot see). No s3 change needed.
- Rules: constant rule (a static readonly field read directly is leave, family `constant`; the 14 static readonly
  position fields of the EA scripts are constants or lot-local [verified]); family rule adds `Offset(s)` (8 EA fields,
  all offsets [verified]) and `Directions`.
- Walk time: leaf skip (§8.8.51): arrays of primitives/enums/strings and objects with no walkable field are never
  queued or kept in the visited set (exact: Visit reads nothing from them; self-check compares against `NoLeafSkip`).
  New log line `Rd leaves <what>: N leaf references not entered (§8.8.51), O objects walked in M ms`.
- Self-check `tools/selftest/rebasewalk`: 147 PASS (6 new: all 72 logged keys + 6 Vector3 constants classified, kinds,
  constant rule, offset family, Directions, leaves equal to the reference walk). Mutations: constant rule off FAIL;
  table row removed / leaf skip off: see the commit body.

## Open (next agent)
1. Walk time is NOT proven under the ceiling: SV forcefallback ran `RdRegistry=0` (full walk, 1.575M objects, ~38 us
   per object, 682 slices). How much the leaf skip and `RdRegistry=1` (registry prune, never run live) save is unknown.
   RUN FIRST queue (s3, bugfix branch): forcefallback-sv with `RdRegistry=2` (logs `Rd registry check: equal|DIFF
   (registry O1 objects, full O2)`) on this build; read the `Rd leaves` and `Rd cost` lines. If the registry walk is
   equal and well under 60 s, make `RdRegistry=1` the setting of the slide jobs. The 60 s `MaxTotalMs` stays as the
   crash guard.
2. docs/022 §8.8.51 section, docs/070 + `docs/data/holder-kinds.json` row, PLAN.md line, docs/index line.
3. Reserve the next RB version, stage (`node tools/stage-build.ts <name>`), `node tools/asi-selfcheck.ts <folder>`,
   rebase onto origin/main, PR, merge.
4. Open question [inferred]: `SocialGroupDiscourageRegion.mPoints[]` zero hits may be spare backing-array slots of a
   SortedList (the walk reads collection backing arrays past Count); zero-unset covers them.
