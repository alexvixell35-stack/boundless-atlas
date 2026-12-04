# Handoff: slide known-case refusals (2026-12-04)

Branch `feature/slide-real-fixes-1204`. Rule (Rodney 2026-12-04, slide work only): no refusal for a known case; refusals
stay only as safety nets for unknown or damaged state. Design and claims: docs/022 §8.8.27.

## Done (built, self-checks only, no game run)
- D-set page shift (`rebase-pageshift.inl`, `pagedlots.cpp` `ShiftWrite` / `ShiftRead`): `<page>.shift` sidecar, page-in
  moves the root transforms EA's lot load created by now - recorded before the scene add. I-022-107 [inferred].
- `r7-table-full`: the side table grows (pointer swap, size inside the table).
- Busy route / mono worker, born page-in in flight: wait (Drain poll + 2 s bounded wait in the gate).
- `dropped-column-occupied`: parking designed (docs/022 §8.8.27), not built.
- Build: `sims-3-modernization/game-copy/atlas-slidefix-1204/atlas.asi` sha256 480e3e93f73e32f1e7920dbc998a3ad2b9ee4e1df222b012080042984ff1e9ba; rebase self-check 744/744, every other Atlas self-check PASS.
- s3 queue (separate): `sims-3-modernization/.claude/worktrees/atlas-splitrender-rerun-1204: tools/harness/queues/atlas-splitrender-rerun-1204.json`
  (branch `bugfix/atlas-splitrender-rerun-1204`), pinned to the SplitRender asi e7bc33c7; repin to this asi after merge
  if the slide fixes should ride along (version line unchanged: rebase=13).

## Next, in order
1. Live check of the page shift: a job that pages a lot out, slides (-32, 0) and back is not enough (net 0); page out,
   slide one way (`rebase slide`), page in, compare object positions with the slid window (needs the one-way slide to
   pass first, so after items 3-5).
2. `dropped-column-occupied`: build the §8.8.27 parking (script half in `Rebase.cs` `SlideRefusal`, not PagedLots; the
   other-direction choice and the wait loop; non-household Sims through EA's reset-to-home; outside-lot objects to a
   sidecar list and back through the D-set rule). Household scope from `Scope.HouseholdExempt` only.
3. `grid-keys-in-dropped-column` (rebase.cpp precheck, code -13): find EA's shoreline-map and blocked-node erase
   (docs/022 §8.8.12; s3 docs/100) and call it for the dropped column's entries before the rotation; rollback re-adds.
4. `routing-rebuild-pending` (WM+0x46, code -12): run EA's whole-graph rebuild (0xC6BCCC -> 0xC6BE53) on the sim
   thread before the gate, then clear the flag check; static check of its callers first (it runs at save today).
5. `one-way-unmapped` (code -10): list `kUnmapped` holders (precheck line names them: terrain tables etc.) and map each;
   R-8 TerrainSlide covers terrain tables on whole-cell steps only.
6. R-7 cells skipped while the run continues (`r7-no-owner`): read the cell owner in the gate (owner vector at the
   terrain manager, `EnumCells`) instead of waiting for a key build to report it.
7. S items unproven: effects (UH-6), fog (UH-5), the camera in-view proxy +0x650 (static read of the camera controller).

## Risks
- Page shift: anything that caches an object position between EA's lot load and scene add (not seen; inferred none).
- Worker wait: a route or mono job that itself waits on the sim thread makes the 2 s wait end in the refusal.
- R-7 growth: the old table is freed at the next growth; a reader suspended for that long would read freed memory
  (inferred impossible: key builds do not block).
