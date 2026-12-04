# 070. Position-holder checklist (2026-12-04)

Every kind of game state that holds a world position or a world-keyed index, what the slide does with it, the self-check
that covers it and the live log line that proves it. It runs before every live slide, rebase or paging run:
`node tools/holder-coverage.ts <s3 queue.json>` (interface: `docs/handoff/holder-coverage-1204.md`). The machine list is
`docs/data/holder-kinds.json`; this table explains it. Proof lines are the format strings exactly as in the source on main
`491628b` (native: the `atlas:rebase` prefix is added by `Log`; script: by `Say`).

Why: on 2026-12-04 each live failure was one holder kind that got missed: one-way binade (physics shapes, UH holders),
unread script statics, dropped-column parked shapes, objects straddling the window edge. Each cost a live run and a triage.

Method: static only, no game run. Sources: docs/022 §8.2 census, §8.7.7-§8.7.8, §8.8.10-§8.8.45 (UH-1..8, R-7, R-8, R-9, G
keys, Rd), docs/049 §3.5; the Atlas sources on main (`native/atlas/rebase*.inl`, `rebase.cpp`, `mods/atlas/src/Rebase*.cs`);
a script census of the local decompile (field types that can hold a world position, spawners, broadcasters). The native
writer census was not redone here: the gap sweeps of §8.8.19-§8.8.21 are the latest one (open question Q-070-1).

Counts: 51 kinds: **46 covered, 1 gap, 4 not in scope** (G-687, G-688, G-689, G-690, G-691 closed 2026-12-04; the two RdLazy gate rows added with RB_VERSION 23; pond-nodes G-692 with RB_VERSION 25). height-map G-693 with RB_VERSION 28 (EA's live height map unloaded by EA's own path before a whole-cell slide).

## Table

Method: S = shift in place, R = rebuild, P = park, I = ignore. Self-checks are `AtlasRebaseSelfCheck` labels (native) or
`tools/selftest/rebasewalk` labels (script), quoted by their head.

| id | kind | writer (tag) | slide | self-check | proof line (source) | status |
|---|---|---|---|---|---|---|
| obj-transform | object and Sim transforms | object service `[0x11DC350]` Transform `+0x20`, getter `0x958EE0` [verified §8.7.1] | S, pass O | `objects: listed` | `verify: slots %d, mismatches %d, physics drops %ld` (rebase.cpp:3205) | covered |
| obj-pass | per-pass counts | rebase.cpp `kPass` | log only | `split: every pass in exactly one phase` | `pass %s done dir %d: items %d, shifted %d` (rebase.cpp:1040) | covered |
| phys-shape | physics shapes, loose quadtree, top binade | realm `[0x11CF490]+8`, insert `0x6818F0` [verified 006] | S pass P + re-insert; one-way edge values rounded (§8.8.40, §8.8.43) | `§8.8.43 precheck: one-way +256 rounds` | `precheck: exact %d, inexact %d, rounded (one-way) %d` (rebase.cpp:3094) | covered |
| uh-binade | UH holders in the top binade | UH-7 route points | S, rounded (one-way and the way out of a round trip; the way back writes the gate bits, §8.8.53) | `§8.8.43 UH: one-way rounds a route point` | `UH-7 gate: routes %ld, points in the window %ld, values %d, rounded one-way values so far %ld` (rebase-uh.inl:310) | covered |
| rig-pose | rig pose root | animation component (bit `[0x11DC484]`) `+0x24` block; `0x940430` copies the transform into the root when they differ (`0x9405CC..0x940664`), publishes it at `0x94118B` [verified 12-04] | S, pass O: root x / z as object slots `+0x2400` / `+0x2408`; page-in shift too | `G-687 pose: root shifts with the transform, y and z kept` | `G-687 pose roots: %d of %d objects (animation bit 0x%lX) shift with their transform in pass O` (rebase.cpp) | covered |
| steer-history | steering avoidance history list | field ptr = component `+0x10C` (agent `+0x104`), history `+0x14`; teleport notice `0x85B430` [verified 12-04] | R: EA's notice per agent whose owner moved, one-way, sim thread at the gate | `G-688 steer: notice per moved agent only, unknown vtable counted` | `G-688 steering: agents %d, owners moved %d, history notices %d, unknown vtables %d (%s)` (rebase.cpp) | covered |
| audio | audio emitter cache | audio component `+0x10..+0x1C`; `0x9436A0` re-reads the transform [verified V-022-33] | I: EA corrects it next audio update | `objects: listed` | pass O line | covered |
| scene-model | scene models, scene quadtree placement | writer `0x6FCF50` [verified §8.7.7] | S through EA's writer, pass V / SplitRender | `split view: models in view` | `lists P2: scene models %d roots` (rebase.cpp:3083) | covered |
| culls | culls and frustums | main, mirror, shadow, reflection culls (§8.8.36, PR #56) | view test, commit frame | `no stale model in mirror, shadow and reflection culls` | `Rd passes: unmoved models in mirror / shadow / reflection culls %d` (rebase-split.inl:139) | covered |
| fog-scene-maps | fog centres, scene maps (UH-5) | writer `0x701EA0` [verified §8.8.17] | S | `UH-5 fog: centre moved` | `UH-5 dir %d: fog records shifted %d` (rebase.cpp:1027) | covered |
| frame-db | FrameDatabase (UH-4) | publish `0x593600` | consume blocked at the gate | `UH-4: no FrameDatabase` | `UH-4: FrameDatabase consume %s (%s)` (rebase-uh.inl:633) | covered |
| effects | effects, VFX (UH-6) | `EffectsWorld_Update 0x91BAB0` | S or restart | `UH-6 forward: particles, emitter, bbox` | `UH-6 dir %d: effects shifted %d` (rebase-uh.inl:833) | covered |
| routes | finished routes, goals, portals (UH-7) | RouteManager `[0x11D40C4]` | S | `UH-7 forward: every point moved once` | `UH-7 gate: routes %ld` (rebase-uh.inl:310) | covered |
| routes-held | routes held across the gate | gap sweep G-612 | registry, refuse | `G-612 HeldRoutes registry` | `held routes planned %ld` (rebase-gaps.inl:325) | covered |
| world-lot-tree | world-lot trees, footprint polygons (UH-1, UH-2) | planner `0x627100`, fill `0x80E570` | S, origin re-pick | `UH-1 forward: child box moved` | `UH-1 gate: world lot entry 0x%08lX, trees %d, footprints %d` (rebase-uh.inl:347) | covered |
| footprints-loose | footprints in no tree (UH-8) | `0x6669A7`, `0x80EC30` | S via own registry | `UH-8 forward: points and bounds` | `UH-8 gate: footprints in no tree %ld` (rebase-uh.inl:316) | covered |
| lot-entries | lot planner entries (UH-3) | `0x630CF0`; builders `0xAB2F00` / `0xAB2E30` | R by EA's builders | `UH-3 forward: matrices` | `UH-3 gate: lot entries %d` (rebase-uh.inl:360) | covered |
| lots | lot bounds, origin, hash grid, lot renderer | `WM+0x9C`, hash `0xC688A0`, lot-moved `0xAB8CF0` | S pass L + EA's lot-moved message | `lots: found under layer nodes` | `lists: objects %d roots (%d children left), shapes %d, lots %d` (rebase.cpp:3087) | covered |
| routing-chunks | chunk table, colour index | graph `world+0x54` | P pass Rt, wrapped column cleared | `Rt pass: switch on marks under the lock` | `slide: routing chunks cleared %d` (rebase.cpp:3224) | covered |
| seam-links | seam links (R-3) | P3 | compact, stash | `seam: no bad reference` | `seam: %d records compacted` (rebase.cpp:1001) | covered |
| grid-keys | G maps, water grid keys | P3 GridKeys | re-key, dropped entries erased | `G erase: nothing left in the dropped column` | `precheck slide P3: seam bounds scan bad %d, aliasing %d; seam stash %d; G keys` (rebase.cpp:3143) | covered |
| terrain-cells | terrain cells, resource keys (R-7) | table `0xC2C0D0`, key `0xC2EDF2` | S + key I-patches | `r7: reset frees the old table` | `lists R-7: terrain cells %d` (rebase.cpp:3067) | covered |
| terrain-tables | heights, paint, type map, blend (R-8) | `0xAA8640`, paint vtable `0x1076334`, `0xC2B580` | P on whole-cell steps | `r8` checks | `R-8 dir %d: terrain tables moved by` (rebase.cpp:1020) | covered |
| entered-strip | entered strip (R-9) | EA builders `0xC86170` / `0xC83D00` / `0xC2A040` / `0xC2A840` | R | `r9` checks | `R-9: entered strip built, %d cells` (rebase-strip.inl:391) | covered |
| sea | sea tiles | `WM+0x60`, rebuild `0xC0E670` | R | `sea` checks | `sea step: %d of %d tiles rebuilt` (rebase-sea.inl:83) | covered |
| ponds | ponds | `WM+0x100`, lookup `pond+0x480` | S + follow-up sites | `known cases: pond follow-up per move` | `ponds: follow-up sites %d/%d` (rebase.cpp:3688) | covered |
| height-map | EA's height map left loaded in live play (bulldoze leak) | `0xB04B70` -> `0xC63840` (keep 0), unload `0xC638E0` [verified] | R: EA's unload before a whole-cell slide (sim thread, before the hold); height-field shapes keep it parked (G-693) | `g693: a height-field shape in a cell: the map is parked` | `R-8 heights: EA unload 0xC638E0 %s, BuildRoutingData 0x78AE40 %s` (rebase.cpp, install) | covered |
| pond-nodes | pond lookup nodes | `pond+0x480` nodes `+0x5C` / `+0x60`, rect `+0x00..+0x0C` [inferred] | S, key = the pond's flood seed (G-692: listed before the pond) | `G-692: a straddling pond's nodes in the dropped column follow the kept pond` | `ponds %d (with lookup nodes %d)` (rebase.cpp, `lists P2`) | covered |
| roads | roads, bridges, stickers, rail | `0xB7446A..0xB7F9F9` | S pass T | `slide: stickers mapped` | `rail track points %d, road elements %d (bridges %d)` (rebase.cpp:3083) | covered |
| loco-bodies | locomotion bodies | factory `0x956850` | S pass M | `bodies: rail and stairs listed` | `locomotion bodies %d (other kinds %d)` (rebase.cpp:3083) | covered |
| camera | camera slots, copies, speed ring | `[0x11E9400]` | S pass L, velocities zeroed | `slide: camera velocities zeroed` | `camera velocities zeroed %d` (rebase.cpp:3224) | covered |
| script-fields | script fields, arrays, structs (Vector3, Matrix44) | any managed writer | S, Rd registry walk | `statics: its positions move with the slide` | `Rd cost: in-window ` (Rebase.cs:409) | covered |
| script-statics | statics behind type initializers | `.cctor` | read via the native init bit (§8.8.45) | `statics: nothing unread blocks the slide` | `Rd statics: native init reader ` (Rebase.cs:1068) | covered |
| script-keyed | collections keyed by a position | `Route.AddDestinationLocationCallbacks` and 2 more (§8.2) [verified] | RebaseWalk `rekey` + `RekeyCells` in the slide tick (G-689) | `rekey:` checks (tools/selftest/rebasewalk) | `route cells re-keyed ` (Rebase.cs RESULT tail) | covered |
| task-locals | locals of yielded script tasks | task stack cells `state+0x3C` [verified s3 130]; states from the frame save `0xE53620` / state free `0xE52DD0` hooks [verified bytes] | S: typed saved frames (rebase 24): Vector3 locals, args, struct fields, Matrix44 pos rows and boxed Vector3s in the window shift with the slide (round trip there and back, one-way at the commit), all Sims' tasks; a hit in an unknown layout waits, veto at the ceiling (`[Rebase] TaskLocals`) | `task locals typed: one-way commit shifted the local, arg, struct field, box and Matrix44 pos by the step` | `task locals: shifted N of N slots (...)` (rebase-tl.inl TlCommit) | covered |
| sim-positions | Sims in the dropped column | script hub | wait for household, NPC park | `slide precheck: nothing in the dropped column` | `hub: slide check: window x [` (Rebase.cs:728) | covered |
| sim-destinations | saved targets, route goals | `InteractionInstance.mSavedTargetPosition` etc. | S by Rd + UH-7 | `UH-7 gate: route, goal, two nodes` | `Rd cost: in-window ` (Rebase.cs:409) | covered |
| rd-lazy-task-gate | pending (lazy) roots when a task resumes (RdLazy=1) | `ScriptHost_RunTask 0xD7F000`, the four call sites 0xD7FA74 / 0xD7FB53 / 0xD7FE01 / 0xD800FC [verified, E8 rel32] | owner shifted first, each root once (§8.8.49) | `rd gate: a pending Sim's own task (ScriptProxy.mTarget) shifts it before the task resumes` | `RdLazy task gate: in at the four ScriptHost_RunTask sites (chained to 0x%08X)` (rebase-rdgate.inl) | covered; needed only by jobs with `Rebase.RdLazy=1` |
| rd-lazy-gate-script | pending (lazy) roots at interaction start, statics and callbacks (RdLazy=1) | `InteractionInstance.RunInteractionWithoutCleanup` swap; statics walk before far roots (§8.8.49) | actor and target shifted first; static-held and callback roots NOW | `gate: a task resume and an interaction start each read the shifted value` | `Rd lazy: now N, later L holders pending behind the gate (` (Rebase.cs) | covered; needed only by jobs with `Rebase.RdLazy=1` |
| rd-script-fields | script fields the Rd walk met unclassified (EA, NRaas, s3 mods) | table rows, constant rule (static readonly), offset and direction family, leaf skip (§8.8.51) | shift with zero-unset (own caches, EA route points), leave (constants, offsets, lot records that drop themselves) | `rd: all 72 logged keys classified; leaves equal the NoLeafSkip walk` | `Rd leaves <what>: N leaf references not entered (` (Rebase.cs) | covered; unclassified count in `Rd census` must be 0 |
| broadcasters | broadcasters, reaction volumes | no stored position: live `mBroadcastingObject.Position` [verified ReactionBroadcaster.cs:426, 574] | I (follows pass O) | `objects: listed` | verify line | covered |
| spawners | spawners | no Vector3 member in the `*Spawner*` classes [verified, grep] | I (spawned objects in pass O) | `objects: listed` | verify line | covered |
| parked-dropped | parked dropped-column objects, their shapes and models | §8.8.37 | P, follow | `§8.8.37: the parked object's three items` | `park follow: object %016I64x moved by` (rebase.cpp:895) | covered |
| straddle | objects straddling the window edge | §8.8.44 | one decision per owner | `§8.8.44 keep` | `precheck slide owners: straddling objects %d` (rebase.cpp:3124) | covered |
| sidecar | sidecar window records | SaveBracket `rebase` | written after a save | `§8.8.37: sidecar parked line` | `window: saved key %s ticks` (rebase-p3.inl:507) | covered (save jobs) |
| save-records | `.sims3` positions at load | load `0xC6CF80` | window restore, design A | `wr` checks | none until the live compare passes | gap G-606 (open) |
| vacated-scan | unknown holders | all | §8.3 vacated-range scan after each one-way slide (`[Rebase] VacatedScan=1`, frame-begin slices; cells, ponds, roads, held roads) | `vacated scan: a clean slide passes` | `vacated-range scan after one-way slide (%d, %d): %s (%d bad%s%s), %d holders in %d slices` (rebase-wr.inl) | covered (G-691) |
| rings-records | Atlas ring, fog, imposter records | rings.cpp | I: keyed by lot id [inferred] | - | - | not in scope |
| cross-slot | world-wide decision lists (049 §3.5) | services, autonomy | multi-window only | - | - | not in scope |
| world-bounds | world and camera bounds | `0xC65E00`, camera `+0x840` | unchanged extent [verified 006] | - | - | not in scope |
| paged-lot-store | paged lot pages, born manifests | P1 | keyed by lot id [inferred 016] | - | - | not in scope |

## New gaps (docs/030)

- G-687 rig pose root, **closed 2026-12-04** (§G-687 below): the snap-back cannot happen through `0x940430` [verified]: it
  re-reads the transform before it publishes. The root is shifted with the transform anyway, so the block never holds an
  old-frame value. Proof line and self-check in the table.
- G-688 steering history, **closed 2026-12-04** (§G-688 below): EA's notice per moved agent after a one-way slide.
- G-690 task-stack locals (covered 2026-12-04, shifted since rebase 24): `[Rebase] TaskLocals=1` types every yielded task frame (docs/022 §8.5) and shifts its Vector3 slots in the slide, household and selected Sims' tasks included (the exact fix); only a hit in an unknown frame layout waits (10 s household scope, 2 s other Sims), then vetoes, logged with why. Proof: `task locals: shifted N of N slots`.
- G-691 completeness (covered 2026-12-04): the vacated-range scan of §8.3 ran only in window restore H2. Now `[Rebase]
  VacatedScan=1` runs it after each one-way slide; correctness jobs set it and require the `vacated-range scan ... 0 bad`
  line (holder-kinds.json `vacated-scan`). It tests the typed holders (cells, ponds, roads, held roads), not raw memory.

## Open questions

- Q-070-1: native writer census of world-position fields (REA over TS3W.exe 1.67) not redone in this pass; the gap sweeps
  §8.8.19-§8.8.21 are the last one. G-691 is the runtime net for what a census misses.
- Q-070-2: answered 2026-12-04 in the disassembly (below). Open: a one-way slide next to an animated Sim in a live job
  (the proof lines above), and which EA code calls the steering virtual `+0x34` (not found by a direct-call scan).

## G-687 and G-688 in the disassembly (Steam 1.67, capstone, 2026-12-04)

G-687, rig pose root:
- The pose block is `[anim + 0x24]` (`0x940448`), the animation component's owner `[anim + 4]`; the component bit is the
  global `[0x11DC484]` (`0x941BD8`) [verified].
- `0x940430` (animation update, `this` = animation component, `dt` on the stack) runs from the animation manager walk
  `0x571AD0` / `0x942C50`, which `MonoScriptHost::Simulate` `0xD81840` calls (`0xD81A70`): the sim thread [verified].
- At `0x9405CC..0x940664` it reads the transform (world component `[0x11E9158]`, position `0x7F1620`, rotation `0x580430`)
  and when the position differs from the root `+0x00` by more than 1.53e-5 on x, y or z, or the rotation from `+0x20`, it
  copies them into `+0x00` / `+0x10`. Root motion is then added to `+0x00` (`0x940CA3`) and `+0x00` / `+0x20` go to the
  transform through `0x959670` at `0x94118B`, the only call of `0x959670` in the animation code [verified].
- So an unshifted root would be re-synced, not published back: no snap-back [verified]. EA also syncs the root from the
  transform in `0x941B30`, the handler `0x941BD0` of object events 0, 1, 2 and 7 (registered at `0x942FC0`) [verified].
- Fix: the root's x / z (`+0x00` / `+0x08`) are slots of the object item (`Item::a` = the block, 16-byte aligned blocks
  only), so snapshot, precheck, one-way want, round trip, rollback and verify cover them like the transform. The page-in
  shift (`PageShiftEnd`) moves them with the transform. Shape entries `0x941BD8`, `0x9405C3`.

G-688, steering history:
- `0x85B430` is `thiscall` on the avoidance field, no argument, plain `ret`: it frees every node of the circular list at
  `+0x14` (EA's free `0x4E3F70`), resets the head and sets `+0xA5` = 1; nothing else [verified].
- Callers: `0x9549B0` (`mov ecx, [ecx + 0x10C]; jmp 0x85B430`, the steering component's virtual `+0x34` and `+0x38`,
  vtable `0x1044618`), `0x956833` (agent virtual `0x9566C0`, a mode change other than 3), `0x853E8E` / `0x853F10` and the
  field update `0x85D980` itself (`0x85DB5C`, on a flag change) [verified]. The agent of the locomotion list is the
  component + 8: field at agent `+0x104` (`0x956827`), owner at agent `- 4` (`0x9566ED`) [verified].
- The field update runs from the agent and steering updates (`0x853871`, `0x853DB2`, `0x9573B7`); the slide's gate parks
  the sim thread, so no field update runs during it [inferred: the same assumption pass M rests on].
- Fix: after a one-way slide commits, on the sim thread at the gate, each live agent whose component's `+0x34` is
  `0x9549B0` and whose owner object moved in pass O (object slot with want != old) gets `0x85B430`; an unknown vtable is
  counted in the proof line (the regex requires 0). A round trip leaves the history alone (positions back bit-exact).
- Household: the notice is what EA does on a teleport; it only drops the history that would point at old-frame places.
  A household Sim's position, route and lot are unchanged; its next avoidance steps start without history, as after
  any EA teleport (bug-fix class, docs/030). Shape entries `0x85B430`, `0x9549B0`, `0x956827`.
