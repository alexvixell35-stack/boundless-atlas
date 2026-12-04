# 068. SelfCheckScope: startup self-checks leave live state as the ini set it (2026-12-04)

Tooling and native scaffolding, no game run. Tags: **[verified]** = shown by a build and a run named here;
**[inferred]** = reasoned, not run.

## 0. Short answer

- **The bug class [verified]:** the self-checks of `atlas.asi` run after the ini is read (`Install` -> `SelfCheck()`),
  so a global a check changes and does not put back stays changed in the live game. It bit three times on 2026-12-04:
  PR #36 `g_split` (SplitRender), PR #39 `g_rFromSim` (not restored after `SelfCheckSplit`), PR #53 `g_forceFb` and
  the "from sim" counter (not restored after `SelfCheckHoldFallback` case 6).
- **The guard:** `native/atlas/selfscope.h`, `SelfCheckScope`. A self-check opens a scope first and lists the live
  globals it may touch (`SC_KEEP` = strict, `SC_DRIVEN` = telemetry it drives on purpose). The scope snapshots them (the
  ini's values), and `Finish()` compares each with its snapshot before the verdict: a **strict** difference is logged by
  name (`atlas:selfscope <module> LEAK ... <global>`), restored, and fails that self-check (`FAIL <global>`; the feature
  stands down as for any failed self-check); a **driven** difference is put back quietly. The destructor calls `Finish()`
  too, so every return path restores.
- **The meta check:** `rundll32 atlas.asi,AtlasSelfCheckScope [fast]` (atlas.cpp). It unit-tests the guard (a strict
  leak is reported by name and put back, a driven one is put back without a failure, the destructor restores on an
  early return), then runs every self-check export of the asi in one process (`fast` skips the four-run rebase check)
  and fails on any leak in the shared tally, naming the first global. `tools/asi-selfcheck.ts <build> --export
  AtlasSelfCheckScope --timeout 1000` runs it. The two `atlas:selfscope meta LEAK ... strictV` lines in its log are the
  guard's own unit test (a deliberate leak); the verdict line is `atlas:selfscope meta: PASS (... 0 leaks)`.
- **The rebase check runs four times** (`AtlasRebaseSelfCheck`): the defaults, then as a StripPack + StripProve job's
  ini, a SplitRender=1 job's ini, and a ForceFallback=3 job's ini (run 4, new), so a restore that puts a value back to
  the default instead of to the ini value is seen.

## 1. Where each self-check stands

| self-check | scope | live state it guards |
|---|---|---|
| rebase `SelfCheck` (rebase.cpp, 3 .inl groups) | yes | `RbScopeKeep`: ~60 strict (switches, fakes' pointers, gate state, seam counters, `g_r9Pack`, events) and ~120 driven (counters, caches, tables) |
| rings `SelfCheck` | yes | strict: ring config, hook and fake pointers, viewer list, set counts, `g_liftWhy`, `g_droppedClear`; driven: rate-limit and tally counters |
| loadA `LaSelfCheck` | yes | strict: the whole `la` struct |
| born `BornSelfCheck` | yes | strict: set and skip counts, request, held count, test hooks, `bc`; driven: path buffers |
| w8192 `SelfCheck` (world8192.cpp) | yes | strict: hook pointers (`g_readByte`...), `g_caw`, routing world; driven: tile counters |
| reader `SrSelfCheck` | yes | strict: stream bytes and length, class-init tallies |
| houseboat `HbSelfCheck`, multiwindow `MwSelfCheck` | yes | driven: the switches the checks set to read them back (5 and 3) |
| oop D6 | read-back only | oop.cpp also builds without atlas.cpp (`ATLAS_OOP_TEST`): `g_state` and `g_scriptGate` are read back with a `ck` |
| p1 format, oop D2, physics, scene box, config probe, ready | none | audited with an image diff: they write only scratch they own (`g_fake*`, static test buffers, `g_sawObjects`) |

Not listed on purpose: test bookkeeping (`g_checks`, `g_fails`, `g_firstFail`), scratch the checks own, and EA entry
pointers (`g_seaTileBuild`, `g_r9Dtor`, `g_r9GetRes`, `g_wrRef`, `g_wrSurface`) that the checks leave at EA's own
functions as the install sets them: no caller runs before the install [inferred], so a NULL would only turn a harmless
pointer into a crash.

## 2. Leaks found beyond the three known ones [verified: image diff of the data sections around each export]

Real leaks, now fixed in the checks (the scope named each one, then the check was changed to restore it):
`g_liftWhy` (rings: last commit reason, so the first live commit logged nothing), `g_droppedClear` (rings: a pending
"world quit" clear), the `g_build` set count (rings), `la.foreign` / `la.foreignIdLo/Hi` (loadA), `g_r9Pack` bytes
past the terminator (rebase), the events `g_ev`, `g_holdKick`, `g_holdIn` (rebase: created by the drive checks, then
overwritten by `Install` without a close; now closed at the end of the check). Counters the checks drive through the real
code and never reset (driven, now put back by the scope): rebase `g_uh*`, `g_tt*`, `g_r7*`, `g_r9*`, `g_gs*`,
`g_sh*`, `g_sb*`, `g_wr*` tallies and tables (they printed on the live result lines as if the game had run them), rings
tallies, w8192 `g_pt*` / `g_rt*`, houseboat switches.

## 3. How to use it

1. New self-check or new global the check can touch: add it to the check's scope list (`SC_KEEP` if the check restores it
   itself, `SC_DRIVEN` if it only runs through the real code). A new rebase global goes into `RbScopeKeep` at the end of
   rebase.cpp (it names globals of every `.inl`).
2. Run `AtlasSelfCheckScope` (the meta check) before every commit that touches a self-check.
3. Mutation proof of the guard (2026-12-04): remove a restore, run `AtlasRebaseSelfCheck`, expect `FAIL <global>`.
   Removed in three scratch copies: the `g_split` restore (#36), the `g_forceFb` restore in `SelfCheckHoldFallback` (#53),
   the `g_rFromSim` restore in `SelfCheckSplit` (#39). Results (each run of `AtlasSelfCheckScope`, build `selfscope-1204` plus three scratch mutants): `FAIL g_split`, `FAIL g_forceFb`,
   `FAIL g_rFromSim`, each with `atlas:selfscope meta: FAIL`; the unmutated build: `PASS ... 0 leaks`, 912 guarded globals over 4 rebase ini states, 15 self-checks (final tree, build `selfscope-1204`).
