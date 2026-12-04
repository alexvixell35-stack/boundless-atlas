# Handoff: multi-window MW-4, MW-5, MW-8, MW-6, MW-10 (2026-12-04)

Branch `feature/mw-next-1204` from main `c282d1a`. Design: docs/049 (§11 package table); MW-1 and MW-3: docs/069.
**Offline only: no game run, no CAW run.** Every switch is default off and needs `[MultiWindow] Track=1`; with the
switches off the single window is unchanged. One commit per package.

Tags: **[verified]** = read in code, in the Steam 1.67 image or counted by a self-test; **[inferred]** = reasoned, with
the check that settles it.

## 1. Status per package

| Package | Status | Files | Switch | Offline checks |
|---|---|---|---|---|
| MW-4 content pager per 64 m square | built, logging only | `mods/atlas/src/MwPageCore.cs` (pure), `MultiWindow.cs` (`Page`, `BuildMap`, `AddRoute`), `multiwindow.cpp` | `[MultiWindow] Pager=0` | `tools/selftest/multiwindow` (`MwPageTest.cs`), 10 mutants |

## 2. MW-4: content pager per 64 m square (G-569 narrowed)

- **Square map** [verified, self-test]: a lot belongs to the square of its centre (docs/049 §4.3); a world-lot object
  to the square of its position. Sparse map keyed by signed square index, so no world size appears. The live half
  scans once at start: `LotManager.AllLots` (world lot skipped) and the world lot's `GameObject`s (Sims left out: the
  tracker owns them). This is the G-569 list: which objects page with a square although no lot page holds them.
- **Wanted set** [verified, self-test]: union over locations of the discs of radius R (tier / 2) around every
  household-scope Sim and, in the camera location, the camera target; clipped to the location's live rectangle (today
  its members' extent grown by R; the slot once MW-2 moves content). The circle counts equal docs/049 §4.1: 52 / 208
  / 448 / 812 / 3228 squares for 512 / 1024 / 1536 / 2048 / 4096 m. A pocket (R = 0) wants the one square of its lot.
- **Hysteresis**: load within R, drop past R + 64 m. A Sim pacing 40 m loads nothing and drops nothing.
- **Order**: class 0 the squares within 128 m of a household Sim (20 m local autonomy reach + 45 m lot half-diagonal +
  45 m square half-diagonal = 110 m); class 1 the squares within 64 m of a planned route (the 128 m corridor of §2.5),
  in route order; class 2 the rest, nearest first. Drops go farthest first, so no inner square is dropped while an
  outer one stays (§4.2).
- **Budget**: per step at most N lots in and N lots out, N = 1.3 lots/s x budget / 2 ms x step (docs/049 fact 19, low
  end; 3 lots per 2 s sample at the 3 ms sim budget of docs/050 §1.4). A square is whole, so the first one always goes.
- **Not built**: the pager pages nothing. `Loaded` is its own book. Acting on it needs (a) the P1 page-in / page-out
  entry per lot list (docs/020, re-cloud on demand of docs/071), (b) the street cloud for world-lot objects (docs/071
  layer 3; the map gives it the id list per square), (c) a cost for world-lot objects (they are counted, not costed),
  (d) a refresh of the map when objects are made or moved on the world lot (one scan at start today).
- **Owner question**: the class 0 radius (128 m) and the corridor half width (64 m) are derived, not measured.

## 3. Game jobs (none run)

All on Apex + bridge (Bin state `apex`), s3 current builds, world `AtlasCawStitchedWN_4096.world`, the docs/069 §3
steps (two household Sims, `place_sim` b far away, then back), ini `[MultiWindow] Track=1 TestTier=512` plus the
package's switch.

| Package | Job | Expected lines | Pass |
|---|---|---|---|
| MW-4 | `Pager=1`, docs/069 steps A-D, then a walk of a across 3 squares | `atlas:mw pager on core 1: map of N lots and M world-lot objects in S squares of 64 m (T ms); logging only`; `atlas:mw pager wanted W squares, loaded L, queue Q, drop queue D \| step +a -b \| lots in X out Y, world-lot objects Z`; `atlas:mw pager quit ...` | N = the world's lot count (461 named lots, docs/063); W near 52 per 512 m location (52 on a grid corner, self-test; the camera target adds its clipped disc), about double at step B; queue reaches 0; at step D drops follow; T under one frame budget is not expected (one scan, report it); `scriptErrorsMax: 0`; no page-in or slide line caused by the pager |
