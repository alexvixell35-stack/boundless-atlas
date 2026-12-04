# Handoff: Rd lazy touch gate (2026-12-04)

Branch `feature/rd-lazy-gate-1204` (worktree `boundless-atlas-rdlazygate-1204`). Design and proofs: docs/022 §8.8.49.

Done: code (rebase-rdgate.inl, rebase.cpp wiring RB_VERSION 23 / Window 28 / icall TaskGate; RebaseWalk.cs census order,
callback rule, TouchUse / TouchTask / PendingRoots; Rebase.cs LazyWanted conditions, GatePush / GateClear / LazyTaskHit /
LazyUse; Fog.cs RdUseHook), managed and native self-checks and their mutation proofs, docs/022 §8.8.49, PLAN row.

Open, in order:
1. Rebase onto origin/main (route-aware and G-687..691 merges moved rebase.cpp; RB_VERSION may need 22 if main took 21;
   keep `kGateVersion` in Rebase.cs equal; Window(28) may collide too).
2. docs/data/holder-kinds.json + docs/070: add the gate to the lazy rows (interaction start, task gate, statics/callbacks)
   with the proof log lines of §8.8.49 "Logs"; run the 070 coverage check.
3. `node tools/build-mod.ts`, native `build.cmd`, `node tools/stage-build.ts atlas-rdlazygate-1204 --from <worktree>`,
   `node tools/asi-selfcheck.ts <folder>` (main's asi-selfcheck fix f20ced0 is needed: before it the tool printed
   "no atlas.log written" for every build; a manual rundll32 run gave PASS 971 x 4).
4. PR, merge, then a note listing s3 queue jobs that should turn RdLazy=1 on (the atlas-rdgaps-1204 rdgaps-lazy-pond job
   needs the rebase 23 build; do not edit queues).
Risks: mono_runtime_invoke from the RunTask call site is unproven live; first live run should be a correctness job with
RdLazy=1, CrossGate=1, RdDirty=1 and the gate log lines checked.
