# Handoff: G-689 re-key, G-690 task locals, G-691 vacated scan (2026-12-04)

Branch `feature/rekey-locals-vacated-1204`, worktree `boundless-atlas-rekey-1204`, from origin/main `5bf2201`.

## Done (commit 1, managed only, not built into the ASI yet)
- G-689 in `mods/atlas/src/RebaseWalk.cs`: new `Kind.Rekey`. A key position inside an IDictionary or HashSet (the walk
  tracks the collection being walked in `mColl` / `Work.Coll`) is rekey, not refuse. Census snapshots the in-window keys
  per collection (`mColls`), `Validate` compares, `Refresh` (Delta) re-reads and blocks a new inexact or dropped-column
  key, `Apply` re-keys (take every entry out in enumeration order, shift the in-window keys, Clear, put back in order;
  collision = restore + error), `RoundTrip` / mode 2 do +d and back and compare the key sequence. HashSet elements now
  count as keys (their slot array is not named key). `Line()` ends with `, rekey N keys in C collections, re-keyed R`.
- `RebaseWalk.RekeyCells` + `Rebase.RekeyRouteCells`: `Route.AddDestinationLocationCallbacks` has 20 m cell keys, not
  positions (no script writes it in 1.67 [verified]; null in vanilla). Exact for a step that is a multiple of 20 m, else
  each cell covers two (counted `widened`; decision for Rodney). Rebase.cs one-way tail now says
  `re-keyed R of K keys in C collections, route cells re-keyed N (widened W)`; `Rekeyed != RekeyRecorded` = MISMATCH.
- Self-test `tools/selftest/rebasewalk` `Rekey()`: 14 new checks, all pass.

## Open
1. **Timing assert**: `delta: atomic shift of 997 holders under 5 ms` fails on this branch (5.4-8 ms) while origin/main
   ran 3.8-4.1 ms on the same loaded machine. Find the cost (Work struct grew by a field; Visit's collection test) and fix
   it; base exe for comparison: compile origin/main's three files with csc (see run.ts).
2. G-690: scan of paused Mono script task frames (docs/022 §8.2 task-locals row, §8.5; layout s3 doc 130 §1.6, §10.5:
   `state+0x3C + 4*depth`, arena `+0x20/+0x24`, this `+0x28`). All Sims. Provable world position: shift; else the hub
   waits for the task to step past it (ceiling: household 10 s, seen NPC 2 s), log task and frame. Never move household
   Sims. New native globals under SelfCheckScope (#65).
3. G-691: run the vacated-range scan after every live one-way slide, on budget in slack; log line; a hit = mismatch.
4. Docs 030 (G-689..691 rows), 070 rows, `docs/data/holder-kinds.json` + proof regexes, PLAN.md; build, stage
   (`node tools/stage-build.ts <name>`), `node tools/asi-selfcheck.ts <folder> --timeout 580`, PR, merge.

## Done (continuation, 2026-12-04)
- Timing assert: no G-689 cost found; interleaved A/B of origin/main vs branch exes: min 3.27 vs 3.47 ms, spread 3.3-8.2 ms
  under other agents' load. The timed path (Delta + Apply) only gains loops over an empty collection map. Assert kept at 5 ms.
- G-690 `[Rebase] TaskLocals` and G-691 `[Rebase] VacatedScan` built (both default 0), rebased onto origin/main (native
  rebase 22 after main's 21), docs 030 / 070 / holder-kinds covered. Game runs pending: correctness slide jobs set both to 1.
