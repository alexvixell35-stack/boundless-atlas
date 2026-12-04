# 069. Multi-window MW-1 (slot packer) and MW-3 (location tracker), logging only, and a small-scale test mode (2026-12-04)

Build, offline only: no game run, no CAW run. Packages MW-1 and MW-3 of docs/049 §11, behind `[MultiWindow] Track=0`
(default off). Multi-window ships after the 12-10 release; nothing here changes the single-window behaviour: the tracker
reads positions and writes one log line per change, it never moves or changes a Sim, a lot, a route or a slot.

Tags: **[verified]** = read in code or counted by the self-test; **[inferred]** = reasoned, with the check that settles it.

## 1. What was built

| Piece | File | What it does |
|---|---|---|
| MW-1 packer | `mods/atlas/src/MwSlotsCore.cs` (pure) | Q from the world extents at use; square slots on the 256 m cell grid; guard bands; keep prior slots, else re-pack; the §6.5 policy |
| MW-3 tracker | `mods/atlas/src/MwTrackCore.cs` (pure) | clustering with hysteresis, rabbit-hole and empty-home pockets, tier per location (free memory or TestTier), dwell |
| Live log | `mods/atlas/src/MultiWindow.cs` | every 2 s of live, unpaused play (not CAS, build, menus or a running slide): sample, track, plan, one `atlas:mw` line per change (10 s apart at most, 300 per world), counters at quit |
| Native half | `native/atlas/multiwindow.cpp`, group 15 | `[MultiWindow] Track`, `TestTier`, `[Kit] Release` read-back, largest free block (VirtualQuery walk), log; Steam 1.67 only; no game memory written |
| Self-tests | `tools/selftest/multiwindow` (65 checks), `rundll32 atlas.asi,AtlasSelfCheckMultiWindow` (6 checks) | below |

Start and stop: the load-finished and quit steps of `PagedLots.cs` and the fallback start (`ReadyCore.kFallback`,
now 6 entries).

### 1.1 MW-1 rules

- **Q** on each axis = `[p, min(2p, size))`, p the largest power of two below the world's max coordinate (docs/049
  fact 1): 8192 -> [4096, 8192), 16 cells; 4096 -> [2048, 4096), 8 cells; 2048 -> [1024, 2048), 4 cells; 65536 ->
  128 cells [verified, self-test]. No world-size constant; the 256 m cell and the 256 m guard are EA grid and
  docs/049 §3.2 numbers, not world sizes.
- **Slot side** = tier / 256 m (512 -> 2 cells, 1024 -> 4, 2048 -> 8); a pocket takes 2 x 2 cells (a 64 m lot at any
  offset). A lone location takes at most the whole Q (the single window of docs/022).
- **Guard between slots only:** each slot takes side + 1 cell on +x / +z and the grid grows by 1 cell, so any two
  slots' contents are >= 256 m apart on one axis and stay inside Q. The low edge of Q borders filler, the high edge
  the world edge: neither needs a guard. docs/049 §3.1 counted slot + guard per slot (9 x 9 for 2048), which is safe
  but wastes a cell row per Q edge.
- **Prior slots stay** when they still fit (a split does not move the camera slot); else a fresh pack (a re-pack by
  exact moves, §3.1).
- **Refusal = §6.5 policy:** over the cap of 8 locations, or slots that do not fit: merge the two nearest locations
  when the merged window fits 2048 m (members' extent + one 256 m lot disc each side), then try again; else a world
  switch. Pockets never merge and never count toward the cap.
- **Correction to docs/049 §3.1** [verified, self-test]: "2048 + 2 x 2048 = 243 cells, fits" holds by area only. As
  squares with a guard, two 2048 m slots need 8 + 1 + 8 = 17 cells > 16 on one axis: in an 8192 world only **one**
  2048 window fits with anything else, and two 2048 secondaries never do. 2048 + 4 x 1024 and 2048 + 4 x 1024 + 2
  pockets fit as the table says.

### 1.2 MW-3 rules

- **Who:** `Scope.HouseholdExempt` over every Sim object (the shared predicate): the active household including pets,
  babies and toddlers, the selected Sim, and every Sim of unknown scope. A Sim with no position (not in the world) is
  counted `unplaced`, never guessed.
- **Locations:** single linkage. Two Sims link within R (the secondary tier radius: 512 m normally, 256 m under
  pressure or with TestTier=512); a pair that was in one location stays linked up to R + 512 m (2 x guard, §6.2 /
  §6.3). So a split happens past R + 512 m, a merge inside R. Location ids follow most of their Sims.
- **Pockets:** a Sim in a rabbit hole (`SimInRabbitHolePosture`) is a pocket at its lot, one per rabbit-hole lot; the
  home lot is a pocket when no location's disc covers it (§2.1).
- **Tier:** TestTier (if honoured) for every location; else the selected Sim's location 2048, the others 1024, 512
  under memory pressure (largest free block < 900 MB: §5's 800 MB growth line + 100 MB margin; unknown = normal). A
  location never gets less than the tier its own extent needs. Up at once; down after a dwell of 30 sim-minutes from
  2048, 120 otherwise (§2.3). shortcut: the budget is free block only; MW-5 adds growth since load, Boehm and the
  high-water model.

### 1.3 Self-test coverage (65 + 6 checks, PASS)

Q for 7 world sizes; packings for 1-8 locations (2048 + k x 512, k x 1024 on 8192); the §3.1 table rows; 3 x 2048 and
2 x 2048 refused; 9 locations -> nearest pair merged -> 8 pack; 9 far apart -> world switch; 4096 with 2048 + 1024
600 m apart -> merged, 3 km apart -> world switch; lone location clamps to Q; prior slots kept, re-pack when not;
**fuzz of 3000 random plans** (6 world sizes, 1-11 locations, pockets): every fitted plan inside Q with the guard,
every refusal a world switch; tracker: link distance, hysteresis split / no-merge / merge, pressure tier with dwell,
camera dwell, unknown free memory, pockets, inputs unchanged, TestTier gate, the test-mode scenario. Native: switch
names, version, free-block walk on a reserved and released range.

## 2. Small-scale test mode: do two 512 m windows fit?

512 m window = 2 cells; with the 256 m guard between windows, k windows per axis need 3k - 1 cells.

| EA world | Q | 512 windows that fit (k per axis) | 1024 windows | Two 512 windows? |
|---|---|---|---|---|
| 2048 m | [1024, 2048)², 4 x 4 cells | **1** (2 + 1 + 2 = 5 > 4) | 1 (alone, clamped) | **no** |
| 4096 m | [2048, 4096)², 8 x 8 cells | **9** (3 per axis: 2 + 1 + 2 + 1 + 2 = 8) | 1 (4 + 1 + 4 = 9 > 8) | **yes**, 7 spare |
| 8192 m | [4096, 8192)², 16 x 16 cells | 25 (5 per axis) | 9 | yes |

[verified, self-test `fit:` line]. With docs/049's per-slot guard (3 x 3 each) the 4096 count would be 4; still two.
Without TestTier the same two Sims on a 4096 world plan as camera 2048 (all of Q) + 1024: no fit, and 1.5-3 km apart
no merge fits 2048, so the plan is a world switch [verified, self-test]. That is why the test mode forces 512.

**`[MultiWindow] TestTier`** (default 0; 512, 1024 or 2048): forces every location's tier, which the tracker uses for
the link radius and the tier, and the packer for the slot side. Honoured only when the world file name starts with
`Atlas` (our generated worlds: `AtlasCawStitchedWN_4096`, `AtlasWB_4096`) and `[Kit] Release=0`; refused (logged
with the reason) otherwise. Today it changes only log lines.

## 3. Live repro plan (not run)

- **Stack:** Apex latest + bridge (Bin state `apex`), s3 current builds, this branch's `atlas.asi` + `atlas.package`
  (stage `mw13-1204`), the 4096 RC1 test ini plus `[MultiWindow] Track=1 TestTier=512`.
- **World:** `AtlasCawStitchedWN_4096.world` (docs/063 run g: loads, 461 named lots, point plans past 2048 m work).
- **Steps** (existing harness steps): load; `make_household` with two YA Sims a and b on `325OakGBLFNoSim` (x 2949,
  z 1221; run e); `switch_household`; wait 15 s; **A**: one location. `place_sim` b on a lot centre 1.5-2.5 km from
  325Oak taken from the set's `lots.csv` (offline pick, land side of the seam); wait 15 s; **B**: two locations.
  `place_sim` b on 42_vacant (x 437, z 2968; 3.07 km); wait 15 s; **C**: still two, same slots. `place_sim` b 100 m
  from a; wait 15 s; **D**: merged. Save once at the end (the tracker writes nothing to it).
- **Expected lines:** start `atlas:mw on track 1 slots 1 world '...AtlasCawStitchedWN_4096.world' TestTier=512
  (honoured: every location 512 m); logging only`; A `locations 1, pockets 0; L1* tier 512 sims 2 ...` with `plan fits
  Q lo (2048, 2048) 8x8 cells; L1@(0,0)x2`; B `locations 2 ...; L2 tier 512 sims 1 ...` with two slots `x2` and
  `splits 1`; C no new line (same key: positions are not in the key); D `locations 1` and `merges 1`; quit line with
  `faults=0`.
- **Control arms:** TestTier=0 (B logs `world-switch (slots do not fit Q 8x8; nearest pair L1+L2 needs 4096 m >
  2048)`); TestTier=512 on Sunset Valley (start line `REFUSED (world '...' is not an Atlas generated test world)`);
  Track=0 (no `atlas:mw` line but the native `atlas:mw native 1 (Track=0, ...)`).
- **Pass:** expected lines, `scriptErrorsMax: 0`, household untouched (`sim_at` of a and b equal to the harness's
  placed points at each check, no slide or page-in line caused by `atlas:mw`), quit counters present.
- **Rabbit-hole pocket** (optional): send a to work; expect `pocket hole lot <id> sims 1` and, with b away, a home
  pocket.

## 4. What the test mode unlocks before 8192 loads

| Package | Testable on a filled 4096 world with TestTier=512 | Still needs 8192 |
|---|---|---|
| MW-2 masked slide | the rect mask in every pass, sub-grid rotation of a 512 m slot rect, round-trip hashes, exactness in Q [inferred: same passes as docs/022, smaller rect] | moving a location into an empty slot: a filled 4096 Q has no filler cells to move into (one-way moves also need R-9) |
| MW-4 pager per 64 m square | disc union of two 256 m-radius locations at their real positions, hysteresis, corridor order, loader A budget (P1 paging runs at 4096) | the 2048 camera window's content rates and the floor |
| MW-6 render isolation | cull hook, on-screen test, fog marker skip, audio drop, ray clip, lot scoring and camera clamp per slot rect, camera cut between two 512 slots | none for correctness; memory effect at scale |
| MW-3 / MW-1 | the whole live loop above | the 2048 camera + secondaries mix (only one 1024 fits a 4096 Q) |

Still 8192-only: HS-MW-1 (the 8192 floor), MW-5 budget numbers with a 2048 camera, MW-7 split cut / merge into slots
in filler, T-MW2 (five locations), MW-11 memory per sim-only slot at scale.

## 5. Claims and open points

- V-069-1 [verified, self-test]: two 2048 m square slots with a 256 m guard do not fit an 8192 world's Q.
- V-069-2 [verified, self-test]: a 4096 world's Q holds 9 slots of 512 m, a 2048 world's 1.
- I-069-1 [inferred]: `GetTerrainExtents` Width / Height equal the max coordinate (EA worlds start at 0). Check: the
  start line of the live repro (Q lo 2048 on `AtlasCawStitchedWN_4096`).
- I-069-2 [inferred]: `SimInRabbitHolePosture` is true for the whole stay (docs/049 §2.2). Check: the optional pocket
  step.
- Open: merge-fit uses members' extent + one lot disc each side; MW-9 may want the routing-tile rule of §3.1 instead.
