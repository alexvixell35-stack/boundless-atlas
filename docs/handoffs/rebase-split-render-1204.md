# Handoff: rebase SplitRender (2026-12-04)

Branch `feature/rebase-split-render-1204` (worktree `../boundless-atlas-splitrender-1204`). Design, classification table,
timing line and refusal audit: docs/022 §8.8.26. Code: `native/atlas/rebase-split.inl` plus small hooks in `rebase.cpp`
(pass mask in `Slice`, `SplitDriveS` in `Session`, cost line, ini, frame-begin hook install in `Boot`).

## Done
- Build: `sims-3-modernization/game-copy/atlas-splitrender-1204/atlas.asi`, sha256 e7bc33c746585f17ee7047a3217cff19549fe4507f4b7287526649e0b17a2a44 (built on main 2761e2e + this branch); rebase self-check 735/735 (both runs), every other Atlas self-check PASS.
- Classification (S 18 / R 7 / D 1), timing (`cost classes:` line, hold ms), SplitRender S/R split with the frame-begin
  hook 0xECA9B4, self-checks, `hold-inline` and `snapshot-full` replaced.

## Next, in order
1. **s3 correctness queue** (sims-3-modernization, s3 bugfix branch in a worktree): copy the gate-cost rerun jobs
   (`.claude/worktrees/atlas-gatecost-1204: tools/harness/queues/atlas-gatecost-rerun-1204.json`, read only, do not edit)
   into a new queue with `[Rebase] SplitRender=1`, `HoldMain=0`, `Offload=4`, pkg 7dfc6ab2, mod set
   `game-copy/mod-sets/atlas-pageset-1204` plus this branch's atlas.asi (built into a new game-copy folder, never Bin).
   Require per job: `gate: ... SplitRender=1`, `SplitRender: frame-begin hook at 0x00ECA9B4`, `split R done: ok`,
   `cost classes: .* split 1 .* from sim 0\)`, `hold 0.00 ms`, the identity / slide `RESULT PASS`. Add regex cases for
   each. Dry-run 0 WARN, do not start.
2. **D-set page shift** (pages are world-absolute, I-022-102): record the window shift (`g_shift`, rebase.cpp) at page-out
   and add the difference at page-in. PageHeader has no spare field: either bump the page format (version 2, 64 bytes
   kept by reusing a field is not possible; grow to 72 and update pagecore-hash, atlas-oop's Hello compares it) or keep a
   sidecar `lot id -> shift at page-out` next to the page (no format change; preferred). At page-in, after EA's lot load
   (pagedlots.cpp `LoaderAPage` / born.inl), shift the lot's new objects by `now - recorded` through the same Apply rules
   (whole-cell step, Exact check; an inexact one is the safety net). Self-check: page out, slide, page in, positions equal
   the slid ones. Far-desc store holds no positions (check fardesc.cpp before closing it).
3. **Known-case refusals to replace** (Rodney: no refusal for a known case):
   - `r7-table-full` (rebase-r7.inl `R7Add`, `kR7Cap`): grow by building a bigger table and publishing it with one
     interlocked pointer swap; key-site readers (`R7Find`) read the pointer once; free the old table at the next gate
     (no reader can hold it across a gate: the sim thread is in the gate, main readers finish within a frame).
   - R-7 cells skipped while the run continues (`r7-no-owner` / walk errors in Session): find the owner at the gate
     instead of only from the key builds; then shift them.
   - `grid-keys-in-dropped-column`: call EA's shoreline / blocked-node erase for the entries in the dropped column
     before the rotation (find the erase in docs/022 §8.8.12 / s3 docs/100).
   - `routing-rebuild-pending` (WM+0x46): run EA's whole-graph rebuild (0xC6BCCC -> 0xC6BE53 path) first, then slide.
   - `dropped-column-occupied`: park the items (household, selected and unknown-scope Sims never; those make the slide
     wait for them to leave), design first.
   - `one-way-unmapped`: map each remaining holder (kUnmapped list).
   - route / mono worker busy, born page-in in flight: wait for idle (bounded) instead of refusing.
4. Rebase onto latest main, push, PR to boundless-atlas main, merge if protection allows (no release).

## Risks
- The in-view order uses distance to camera slot +0x650 [inferred proxy].
- R rows mean no direct sim call path; vtable readers not followed.
- No game run yet: the hook site is verified statically only.
