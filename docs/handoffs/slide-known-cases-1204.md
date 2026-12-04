# Handoff: slide known cases (2026-12-04, final)

Branch `feature/slide-known-cases-1204` off main 9ed7596 (PR #18). Rule (Rodney): no refusal stopgaps for known cases;
refusals only as safety nets for unknown or damaged state. Household, selected and unknown-scope Sims and objects in
their scope are never moved.

## Done (built, self-checks only, no game run)
- 3a79812 dropped-column parking, Sim half (docs/022 §8.8.31).
- d66ee48 G entries of the dropped column erased (§8.8.32).
- 9cf4f4e EA whole-graph rebuild 0x8349C0 before the slide when RW+0x97C (§8.8.33).
- 14d6e3d HoldFallback: HoldMain as SplitRender's automatic fallback, test-only ForceFallback=1..5 (§8.8.30).
- f2ffeaf all six body vtables accepted, ponds mapped, road sticker angle bug fixed (§8.8.34).
- de58a6b R-7 cell owner read in the gate from [WM+0x58] with vtable 0x107A664; `r7-owner-vtable` is the safety net (§8.8.35).
- bfa5be8 SplitRender: UH-5 fog and UH-6 effects moved to the R-set's first chunk (verified render-only); R order uses
  EA's frustum 0x96B850 + sphere test 0x68D130 at gate and gate + step, then camera distance (§8.8.36).
- a6e8d64 objects outside lots in the dropped column: RemoveFromWorld + native exclusion by id, re-added on re-entry,
  parked ids in the window sidecar; in-use objects and vehicles held like household Sims (§8.8.37). RB_VERSION 14,
  script `rebase-5`.

Final build: `sims-3-modernization/game-copy/atlas-knowncases-1204/` atlas.asi sha256 4ecf7f16...47d9, atlas.package
sha256 63fc10d0...a679 (pkg=1cb8a8a3). Rebase self-check 812/812, slidepark 31/31, icall-guard PASS.

## Next
- s3 correctness rerun queue `atlas-knowncases-rerun-1204` (branch bugfix/atlas-knowncases-rerun-1204): run it, read the
  verdict, triage FAILs.
- If the live run shows a parked object's own script-held positions still refused in the dropped column (the script-side
  walk), that is a known case still answered by a refusal: fix it.

## Unproven (all live)
I-022-113/114 (parked Sim save, Destroy lands in the tick), I-022-125/126 (view radius, effects + fog cost in the first R
frame), I-022-127 (scene model key = object id), I-022-128 (EA saves an out-of-world object in no inventory),
I-022-129 (hidden objects outside the window cause no fault), the G maps' reverse-map reader, the rebuild's cost and its
interaction with R-6, the pond scene re-add and shader matrix.
