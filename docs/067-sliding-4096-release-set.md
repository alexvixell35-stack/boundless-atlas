# 067. AtlasSlide4096: the world set for the sliding 4096 release (2026-12-04)

Build tooling and offline steps 2026-12-04 (branch `feature/sliding-4096-release-1204`); no CAW run, no game run. The
release (Thu 12-10) is the sliding 4096 m world of docs/022: a 2048 m loaded window slides over a set of four 2048 m
region world files, main world = region (0,0). This doc names the test set, how it is built, what it exercises and its
limits. Tags: **[verified]** = shown on our own files or by a tool run named here; **[inferred]** = reasoned, not run.

## 0. Short answer

- **Set:** `AtlasSlide4096`, split from the locally built WN2 4096 m world (docs/063, `tools/world-build.ts`) after a
  CAW job lays the source road networks again plus a seam road that ends in a **gate** (a junction exactly on the seam
  line, paired across it by the split, docs/022 §3.3).
- **One command:** `node tools/world-build.ts slide-set --root <dir> [--staging]`. Run it again after each CAW job it
  prints; it picks the next step from what is on disk. Two CAW jobs: the roads job (hours) and the per-region routing
  job (about 20-30 min).
- **WN2 has no roads** [verified]: its road resource 0x9063660E is 16 bytes, 0 junctions and 0 pieces. The carry it was
  built from holds 276 + 64 junctions and 721 + 311 pieces [verified], so the re-lay is the first time these roads
  exist in a CAW-built Atlas world.
- **No lot touches a seam** [verified]: 0 of 459 lots lie within 64 m of any seam; the nearest is 90 m away. The
  stitch's 96 m seam band dropped or kept lots clear of the seams. "Lots at seams" jobs use the nearest lots (§4).
- **Two land crossings** [verified, plan]: of the four seams, one gets a road connector and its gate
  (z = 2048, x 2048..4096, gate at 3169.22, 2048.00); x = 2048, z 0..2048 gets two walk corridors across the seam at
  (2048, 614) and (2048, 1434) (no road pair; each fills 29.6 m, allowed for this set only: Rodney 2026-12-04,
  `--walk-fill-max 30`, default 20 m); two are water seams.
- **Release risk:** routing in an entered column is count 0 after the Rt rotation until EA's whole-graph rebuild runs
  (PLAN.md, `routing-rebuild-pending`, unowned). Household Sims are never dropped.
- No world file, carry, job output or strip package is committed or shipped: they hold EA and community content and
  live under ignored `game-copy/`, `probe-out/` or the staging root.

## 1. How the set is built

Commands in order (run from the checkout that holds `caw-copy/`, because `caw-run.ts` writes its results under that
checkout's `probe-out/caw/` and `slide-set` reads them there). Set `S3M_ROOT` to the sims3-modernization checkout.

| # | Step | What runs | CAW | Time |
|---|---|---|---|---|
| 0 | stitch carry | `node tools/world-build.ts stitch` (once; skip when `game-copy/world-build/carry` exists) | no | minutes |
| 1 | plan | `seam-roads.ts plan <carry> --sea <from report.txt> --template stitched-4096-wn2 --id slide-4096-roads --gates --walk-fill-max 30`: carved heightmap, report, CAW job | no | 10 s [verified] |
| 2 | roads job | `node tools/caw/caw-run.ts <work>/slide-4096-roads.json --var carry=<carry>` (printed by slide-set) | **yes** | WN2 build 1.5-2 h plus 822 road and junction steps: about 2.5-5 h [inferred; no timed road job yet, job timeout 360 min] |
| 3 | pack | our injected lot copies moved aside (459 lots expected), `world-pack.ts pack` to `<work>/AtlasSlide4096_4096.world` | no | minutes |
| 4 | split | `world-stitch.ts split <world> --set AtlasSlide4096 --root <root> [--staging]` | no | 6 s [verified on WN2] |
| 5 | routing job | `region-chain.ts` `routingJob` for every stale region, written to `<work>/region-routing-AtlasSlide4096.json`; run with `caw-run.ts` | **yes** | about 5 min per region, 4 regions |
| 6 | finish | `region-chain.ts finish <manifest> --routed <routing job folder>`: each routed region packed, checked (seam rows unchanged), installed, restamped | no | minutes |
| 7 | strip | `strip-pack.ts pack <manifest>`: `AtlasSlide4096.strip.package` beside the manifest | no | about 30 s |
| 8 | check | `world-stitch.ts check <manifest>` | no | about 30 s |

Defaults: `--carry game-copy/world-build/carry`, `--work game-copy/slide-build`. Every step refuses while TS3W, TS3, CAW
or AtlasCawHost runs (`world-regions.ts refuseIfBusy`). The split never overwrites: a set split from an older world is
refused with the paths to move aside by hand. Only a routing run newer than the split counts, so an older run's routed
copies are never installed over the new set. Whole-world routing in step 2 is not kept: the split writes routing R
empty in every region [verified on WN2], so step 5 rebuilds it per region (2048 m, 4,096 chunks, exact, docs/047).

**RUN FIRST, unattended (Rodney 2026-12-04: after the night's s3 chain, never beside a game run):** from the checkout
with `caw-copy/`, `S3M_ROOT=<s3 checkout> node tools/world-build.ts slide-set --run-caw --staging --root <s3>/game-copy/worlds/p0/sets/AtlasSlide4096`.
`--run-caw` runs steps 2 to 8 in one go, CAW jobs included, straight into the stage folder the s3 gate's `atlasSet.prebuilt`
reads. Before the build it waits until every s3 chain live at its start has ended and s3 `track.ts status` shows no job,
game or queue, then holds s3's `probe-out/queue/chain-run.lock` (the lock `chain.ts` takes before each queue) until it
exits, so no chain starts a game queue meanwhile; before each CAW start it checks again (a game started by hand). A CAW
job that fails, or runs and is still asked for, stops it. A `queue.ts` started by hand ignores the lock [inferred risk].
The job and its heightmap are written (2026-12-04, again with the walk corridors): `slide-4096-roads.json` (validates with `--dry-run`),
`stitched-4096-roads.png`, `seam-roads-report.txt`.

### 1.1 Gates (seam-roads `--gates`)

A road connector is cut where it crosses the seam into a gate: a `junction` op centred exactly on the seam point,
turned along the crossing leg, then road A ending on the junction's port 3 (6 m back, side A) and road B on its port 1
(6 m ahead, side B), both with `snap: end` (the host fails the step when that end does not snap). CAW snaps a road end
only within 1 m of a port, ports 6 m from the centre (docs/032 §1.2) [verified]. The first version ended both roads at
the centre (road A made the junction with `junction: end`): 6 m from every port, neither snapped, and the 10:38 world
of 2026-12-04 split with 0 gates [verified: `seam-roads.ts check` on that world: gate at 3169.22, 2048 with 0 links].
Neither road has a piece across the seam, so the split puts the junction in both regions and pairs it as a gate. A
corridor that would cross seam lines more than once, or cross more than 60 degrees off square (the ports would lie on
the line), is refused and the next pair is tried; a source chain across a seam line is left out (counted in the
report). Checks: `seam-roads.ts plan` refuses a job whose gates fail rule G1 (every gate has one road on a port on each
side, coming in along the port normal, required to snap; no road across a seam); `seam-roads.ts check <job | world>`
runs G1 on a job or on a saved world's network; `slide-set` plans again when the job on disk fails G1, counts a roads
run only when it is newer than the job, runs the world check before the split and stops when the split reports 0 gates.
CAW proof: job `gate-snap-2048` (flat 2048 m, the planned gate angle, a centre-ended control, ~5 min) [not run yet].

**Walk corridors (S4).** In the 10:38 world the two x = 2048 south corridors (z 614, 1434) are dry dikes 29.6 m high
whose ends at +-150 m lie in the sea (sea 28.07 m): they link no land [verified: flood over dry cells, step <= 0.45 m
per m: no dry component reaches 300 m into both sides anywhere on that seam]. The planner now ends a corridor on the
first point 150-600 m out with 32 m of dry land beyond it (z 614: refused, no dry land within 600 m on side B; z 1434:
689 m from dry to dry) and reports whether a dry walk link exists after carving: still NO at z 1434 (the dry component
reaches 474 m east but only 204 m west, cut off by banks steeper than 0.45 m per m) [verified, offline plan
2026-12-04]. So that seam stays closed to walkers until a corridor reaches flatter land; the road gate is the set's one
land crossing.

## 2. What the set exercises

| Area | How |
|---|---|
| One-way slides, all four directions | The window starts at (0,0). +x enters column (1,0), +z enters row (0,1); -x / -z slide back. Each entered column or row is built by R-9 from `AtlasSlide4096.strip.package` |
| Window restore | Save after a slide, reload: the window must come back where it was (sidecar state only) |
| Lots at seams | §4 candidates, both sides of each seam, plus the lot nearest the (2048, 2048) corner |
| Roads joining at a gate | The connector on z = 2048, x 2048..4096: drive and walk from region (1,0) into (1,1) through the gate junction |
| Walk across region edges | The gate road and its sidewalks, and the two walk corridors on x = 2048, z 0..2048 at z 614 and 1434 (§3); the other seams are water |

## 3. Seams (plan on the WN2 carry, 2026-12-04) [verified, tool run]

| Seam | Regions | Plan result | Gates |
|---|---|---|---|
| x = 2048, z 0..2048 | (0,0) / (1,0) | no road pair; two walk corridors at 614 m (302 m, grade 30%, fill 29.6 m) and 1434 m (342 m, grade 30%, cut 1.9 m, fill 29.6 m), fill limit 30 m for this set | 0 (walk only) |
| x = 2048, z 2048..4096 | (0,1) / (1,1) | water seam (land 10% / 51%) | 0 |
| z = 2048, x 0..2048 | (0,0) / (0,1) | water seam (land 72% / 4%) | 0 |
| z = 2048, x 2048..4096 | (1,0) / (1,1) | road connector at 3170 m: 1,223 m, grade 10%, cut 27.7 m, fill 9.4 m | 1, at 3169.22, 2048.00 |

Network: 340 road and 147 sidewalk chains, 0 bridge chains over water left out, 0 chains past an edge, 0 chains across a
seam line; CAW steps: 334 junctions, 488 roads; terrain changed 0.37%, none under a lot (0.22% before the walk corridors).

## 4. Lots near the seams (WN2, lot box from corner, rotation and size) [verified]

Counts per side: touching / within 16 m / within 64 m are 0 on every side of every seam. Within 128 m / 256 m:
x = 2048 south, (0,0) side 5 / 28; z = 2048 west, (0,1) side 2 / 2; x = 2048 north, (0,1) side 0 / 2; every other side
0 / 0. Candidates (id, name, corner x, z, distance to the seam); lot type from the name only [inferred]:

| Seam | Side | Lot id | Name | x | z | m |
|---|---|---|---|---|---|---|
| x = 2048, z 0..2048 | (0,0) | 0x464D00393FB27100 | Setra B27100 (unnamed Setra lot) | 1914.8 | 1419.9 | 105 |
| | (0,0) | 0x464D0039B4BB5FB0 | Setra BB5FB0 | 1902.9 | 956.0 | 106 |
| | (1,0) | 0x0908001F397A8970 | RichGuyBeach (residential) | 2522.9 | 924.2 | 467 |
| | (1,0) | 0x6C11001ADE9027C0 | 500SunSOCWolff (residential) | 2533.0 | 866.1 | 471 |
| x = 2048, z 2048..4096 | (0,1) | 0x08F30053B5BAE670 | 4HI_LocalRefuge (community) | 1861.4 | 3091.8 | 184 |
| | (0,1) | 0x08F300539EC88710 | 5HI_Resort (community) | 1779.5 | 2436.1 | 184 |
| | (1,1) | 0xB128002ADF784A80 | ChateauLandgraab (residential) | 2574.0 | 3324.0 | 526 |
| | (1,1) | 0xB128002A108209E0 | abandonedNectary (community) | 2613.1 | 2905.5 | 565 |
| z = 2048, x 0..2048 | (0,0) | 0x464D003E737F39B0 | Setra 7F39B0 | 1414.2 | 1546.5 | 423 |
| | (0,1) | 0x08F30053B61F3F90 | 6HI_Cay (community) | 1235.9 | 2165.7 | 90 |
| | (0,1) | 0x08F300530335B030 | 7HI_Olympus (community) | 359.1 | 2208.1 | 96 |
| z = 2048, x 2048..4096 | (1,0) | 0x0908001FD5991D50 | militarybase (community) | 3399.1 | 1656.8 | 302 |
| | (1,1) | 0xB128002AAB926D20 | 100RueDesRoses_OwnableCastle (residential) | 3052.0 | 2592.0 | 544 |
| corner (2048, 2048) | (0,1) | 0x08F300539EC88710 | 5HI_Resort | 1779.5 | 2436.1 | 388 from the corner |

Lots that really touch a seam need a CAW lot placed on purpose (a later package, not in this set).

## 5. Known limits and risks

1. **Entered-column routing is count 0** after the Rt rotation until EA's whole-graph rebuild runs (PLAN.md row
   `routing-rebuild-pending`, unowned): Sims cannot route in an entered column until then. Release risk.
2. **Household Sims are never dropped** by a slide; unknown scope counts as household (AGENTS.md).
3. One land crossing: the gate road on (1,0) / (1,1). The walk corridors on (0,0) / (1,0) link no dry land (§1.1, walk
   corridors) [verified offline]; walking across the water seams is not testable on this set.
4. The road re-lay (822 CAW steps) has not run to the end. The first run (2026-12-04) stopped at step 337: CAW refused
   piece 5 of the gate road (docs/032 §1.1, laid through the source piece's handles). Since then `seam-roads.ts` lays
   every road along its curve and smooths bends CAW would refuse (rule R2), `caw-run.ts` refuses a job with such a piece
   before CAW starts, and `slide-set` plans again when the job on disk fails that check. The check is an emulation of
   CAW's test (Bezier reading [inferred]). The 10:38 run passed but its gate roads ended at the junction centre and never
   snapped (0 gates); fixed by ending them on the ports (§1.1).
5. The interim set staged 2026-12-04 under `<atlas>/game-copy/slide-stage` is split from roadless WN2 (0 gates,
   routing stale) with a strip package (sha256 `742de57e0811e7c6e7b24328ff827b726a32bf64e0c19b4d93b372bdcd44b4c5`,
   48.9 MB, 576 cells); `world-stitch check`: all four regions ok. It must be moved aside before slide-set's split.
6. No world file is committed or shipped; testers build the set themselves like WN2 (docs/release).

## 6. Effort

Code and offline steps: done (about 2 h). Remaining: CAW roads job (about 2.5-5 h, one run) and routing job (about
20-30 min, one run), offline steps 3-8 about 15 min, then the slide jobs on the s3 harness.
