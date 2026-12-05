# Handoff: the four lanes of 2026-12-04 in one build (`feature/atlas-all-1204`)

Build only: no game run, no CAW run. Tags: **[verified]** = read in the code or run here; **[inferred]** = reasoned, not
run. For what each lane built, read its own handoff: `slide-next-1204.md` (§8 for the re-born wiring),
`stream-next-1204.md`, `sims-next-1204.md`, `mw-next-1204.md`.

## 1. What is in the branch

| Order | Merged | At | Conflicts |
|---|---|---|---|
| base | `feature/slide-next-1204` (slide + stream at `0823b8d` + the three slide call sites) | `3f82df9`, then `11d76e4` (handoff only) and `87f363a` (the fix of §5.1) | none |
| 1 | `feature/sims-next-1204` | `9401fc1` | `PLAN.md`, `docs/030-gap-register.md`, `docs/index.md` |
| 2 | `feature/mw-next-1204` | `d7ddb82` | none |
| 3 | `origin/main` | `b7cbf13` | `docs/022-main-regions-rebase.md` |

Every conflict was in a document and both sides are kept. No code conflict; `Rebase.cs`, `RebaseWalk.cs` and
`native/atlas/atlas.ini` were merged by git and the result builds [verified]. The first gate run crashed in the
rebase self-check: a bug of one lane that only the merged build showed (§5.1, fixed).

- `PLAN.md`: slide, Sims and multi-window each named their entry "0y.". Here they are "0y." (slide), "0z." (Sims),
  "0za." (multi-window). The lane branches still carry "0y.".
- `docs/030-gap-register.md`: rows G-694..G-698 (slide) and G-720, G-721 (Sims). No gap id is used twice.
- `docs/index.md`: the streaming lane's rewritten docs/071 line is kept, the older copy on the Sims side dropped.
- `docs/022`: main (#89, Rd walk) and the slide lane (the driver) each added a section 8.8.54. Both are kept and the
  number is used twice, with a note under the driver's heading. Main's number is in a log line (`Rd gc ...;
  §8.8.54`), so the slide lane renumbers before its pull request (places: slide-next-1204.md §8.2).

Every switch of the four lanes is 0 in `native/atlas/atlas.ini` [verified: 18 new keys against origin/main, all
switches 0; the three non-zero ones are sizes, `AutoSlideEdgeM=384`, `RecloudMax=1`, `TileM=512`].

## 2. Pins for the s3 queues

The start line of this build [verified, read from the built atlas.asi through `tools/asi-selfcheck.ts`]:

```
atlas 0.3.21 p1=5 loadA=5 w8192=1 rings=7 fz=3 rebase=30 oop=4 seed=2 born=4 tiles=1 paint=1 heights=1 fd=3 lr=3 built
```

As a queue rule (the form the s3 queues use): `atlas 0\.3\.21 p1=5 loadA=5 w8192=1 rings=7 fz=3 rebase=30 oop=4 seed=2
born=4 tiles=1 paint=1 heights=1 fd=3 lr=3`. Each lane brought the highest value of its own field; no field was set by
hand.

| Field | This build | origin/main `b7cbf13` | Most used pin in the s3 checkout `afda8177` | From |
|---|---|---|---|---|
| `p1` | **5** | 3 | 2 | stream (4: parked cycles, 5: re-born) |
| `loadA` | 5 | 5 | 4 | unchanged today |
| `rings` | 7 | 7 | 2 | unchanged today |
| `rebase` | **30** | 29 | 13 | slide (the driver's read-backs) |
| `fd` | **3** | 2 | 2 | Sims (G-720) |
| `lr` | **3** | 1 | 1 | Sims (G-720, LR-6) |
| `w8192` `fz` `oop` `seed` `born` `tiles` `paint` `heights` | 1 3 4 2 4 1 1 1 | same | same | unchanged |

- 44 queue files of that checkout pin `fd=2 lr=1`; they keep passing on the build they were staged for. A queue
  repinned to this build takes the whole line above.
- The line ends `..., commit <sha>`. The sha is the head the asi was built from: build after the last commit and read
  it from the start line; do not copy it from this file.
- Not on the start line, pin by their own lines if a job needs them: `atlas:mw native 6` (multi-window, was 1);
  `atlas:seed on 0.2.2-seed4` (was `0.2.0-seed2`); `atlas:reborn script on version 1 ReBorn=<n> p1=5` (only with
  `[Stream] ReBorn` on); `p1: script half ready (loadA-5)` (unchanged).
- atlas.asi and atlas.package come from the same head. An atlas.package of this branch on an atlas.asi with `p1`
  below 4 falls back to one page (`leaving-strip-lots-over-pager`); below 5 nothing is re-born [verified in code].

## 3. One game job per lane: the switches to turn on

Every job: baseline s3 current builds plus Apex with its bridge (Bin state `apex`), atlas.asi and atlas.package of
this head, the start-line rule of §2, every switch not named at its default. FAIL on `RESULT FAIL`, `damaged`,
`MISMATCH`. Nothing here is written or queued. Switch names and needs are [verified] in `atlas.ini`; that the sets
work together in a game is [inferred].

| Job | World | Turn on | Tests (lane job ids) |
|---|---|---|---|
| A slide | `AtlasSlide4096`, a new game from the world file | the release switches of PLAN.md "Release: sliding 4096"; `[Rebase] AutoSlide=1 WindowRestore=1 StripBackground=1 StripPrebuild=1`; `[PagedLots] Probe=1 BornPaged=1`; `[Stream] ReBorn=1` | slide J1, J4, J5, then J17 (clean lot re-born, the slide runs) and J18 (visited lot holds the window) |
| B stream | a world file with a born skip list, a new game | `[PagedLots] Probe=1 BornPaged=1`; `[Stream] Recloud=1 ReBorn=1 TilePageOut=1 Predict=1 TickGateMs=40 Record=1`; `[Rebase] Enable=0` | stream 4, 16, 17, 20 (re-cloud and re-born across a save), 13 (street census), 9 (its 40 ms arm) and 12 (track rows). Not 8: it needs a slide |
| C Sims | `AtlasSlide4096` with the release switches, `AutoSlide=0` (slides by command) | `[PagedLots] Oop=1`; `[FarDesc] Enable=2`; `[LongRoute] Guard=1 Legs=1 Drive=1`; `[Regions] SeedSims=1 SeedSave=1 SeedShell=1` | sims 1, 2 (G-720: `Put` answers 0, `lrUnrouted` above 0), 6, 8 (LR-6a/b), 3 (seed save gate) and the `atlas:seed ids` line of 7 (its EA worlds are a separate job) |
| D multi-window | `AtlasCawStitchedWN_4096.world`, the docs/069 §3 steps | `[MultiWindow] Track=1 TestTier=512 Pager=1 Budget=1 Sidecar=1 SameSlot=1 Isolate=1` | mw MW-4, MW-5, MW-8, MW-10, MW-6 job 2 |

Notes per job:
- **A:** `ReBorn=1` needs a session that loaded the world file (born's skip list); on a loaded save the lots count as
  history-unknown and hold the window, as with `ReBorn=0`. `WindowRestore=1` is needed or the driver does not ask.
- **B:** `[Rebase]` off keeps the slide out of it. `RecloudFarM` stays 0: lots go out by the `recloud` command, so the
  save steps are repeatable. `TilePageOut`, `Record` and `TickGateMs` only log or delay; if the job fails, rerun with
  `Recloud=1 ReBorn=1` alone first.
- **C:** `Legs` needs `Oop=1`, `Drive` needs `Legs=1`, `[FarDesc]` needs `Oop=1` armed. `Enable=2` is the shadow arm of
  s3 queue `atlas-far-desc-1126`: nothing moves out. `SeedShell=1` changes the population hash of worlds with occupied
  shell lots, so a seed job that compares hashes with an older run keeps it 0.
- **D:** `Isolate=1` writes five hooks and has never run. If the job fails, rerun without it, then `Isolate=1` alone
  (mw MW-6 job 1, an EA world, no `TestTier`).
- Off arm for all four: defaults plus `[PagedLots] Probe=1`. Of the new lines only the `atlas:stream layers ...
  ReBorn=0` line, the gate's registered line and the start line of §2 (stream job 10).

## 4. Gates

Run here with `S3M_ROOT` = an s3 checkout at `afda8177` (reference assemblies, queue scan). The game was not started.

| Gate | `feature/slide-next-1204` | `feature/atlas-all-1204` (code as at `944e376`) |
|---|---|---|
| native `native\atlas\build.cmd` (/W4 /WX) | built | built |
| managed `node tools/build-mod.ts` | built | built |
| `tools/selftest/*` | all PASS (slidepark 54 checks, 13/13 mutants) | all PASS; rebasewalk is flaky, see below |
| `native/atlas/test-*` (7) | PASS | PASS (longroute 121 checks) |
| asi rebase self-check, four ini states | PASS 1045 | PASS 1045 |
| asi meta scope `AtlasSelfCheckScope` | PASS, 15 self-checks, 1120 guarded globals, 0 leaks | PASS, 15 self-checks, 1128 guarded globals, 0 leaks |
| asi `AtlasSelfCheck`, born, rings, loader A, multi-window | PASS 36, 35, 49, 22, 7 | PASS 36, 35, 49, 22, 16 + isolate 24 |
| `icall-guard-check` | PASS | PASS |
| `selfcheck-standdown-check` | PASS (10 sites) | PASS (11 sites) |
| `swap-target-check` | PASS | PASS |
| `log-formats diff` | against `c282d1a`: +55 added, 0 removed, 0 changed | against origin/main `b7cbf13`: +105 added, 0 removed, 2 changed |
| queue rules (2080 scanned) | 0 break | 0 break |
| total | 47 gates at `3f82df9`, 0 failed; native gates again at `87f363a`, 0 failed | 48 gates, 0 failed on the second run (first run: 3 failed, §5.1 and §5.2) |

- The two changed formats are the multi-window lane's: `atlas:mw on track ...` gains a suffix, and `atlas:mw native %d
  (...), %d internal calls registered` had the count as the text "3".
- Meta scope and `swap-target-check` pass on both branches [verified]. The lane handoffs report both as failing on
  main (`g_r9d14`, `RebaseWalk.cs:971-972`) and fixed on the slide branch; main was not rerun here.
- Not run: the terrainopt oracle (needs the game image; its driver builds), `shape-rows-check` (needs a game copy).
- After the last commit: build both halves again and read the start line, so the commit field is the head.

## 5. Found while merging

Each with every place it occurs. Only 5.1 changed code.

### 5.1 The rebase self-check read past a fake bridge and crashed in the merged build (slide lane, fixed)
`rundll32 atlas.asi,AtlasRebaseSelfCheck` ended with an access violation `0xC0000005` once the Sims lane was merged;
each lane alone passes. `rebase-wr-check.inl` (slide commit `6abba16`, G-623) built its fake bridge with 0x40 bytes and
`FakeElemFix` reads `+0x1B8` of it [verified with cdb]. Alone, the word behind the block happened to be readable and 0.
- The same self-check runs in the game at start with `[Rebase] Enable=1`, so a build with `6abba16` could crash there
  or follow a wild pointer [inferred; never seen].
- Where: `feature/slide-next-1204` from `6abba16` on (also the copy on the remote, which does not have the fix yet)
  and this branch. Not main, stream, Sims or multi-window.
- Fixed in slide commit `87f363a` (the block is a whole element, 0x1C0 bytes), merged here. Details and what was not
  audited: slide-next-1204.md §8.5.

### 5.2 A timing check of the Rd walk fails often on origin/main (fixed here and on `fix/rebasewalk-flaky-1204`)
`tools/selftest/rebasewalk`, check "delta: slices bounded inside a 1M-element array" (worst slice at most 12 ms with
a 4 ms budget) [verified, three runs per tree on this machine, a game test running beside them]:

| Tree | Worst slice per run | Result |
|---|---|---|
| slide branch (without #89) | 4, 4, 4 ms (and 4 in the gate run) | PASS x 4 |
| origin/main `b7cbf13` (with #89) | 10, 15, 16 ms | FAIL 2 of 3 |
| this branch | 18, 16, 7 ms (13 and 10 in the two gate runs) | FAIL 3 of 5 |

`RebaseWalk.cs` here is main's code plus two comments, so this is main's, not the merge's. It arrives with #89 (the
presized visited set).
- Cause: #89's hints (`sSeenHint`, `sQueueHint`) are statics read by every walk. The check's walk of one object came
  after the 1M-object censuses of the same test and took their tables (docs/022 §8.8.54, the follow-up there has the
  measurements). The game has the same: the hub's walk of one parked object, hhwatch and the late-statics walk each
  took the census's tables.
- Fix: only a walk that asks (`RebaseWalk(true)`, `Rebase.Walk` from the roots) reads and raises the hints; `Forget`
  drops them at world quit. Slice-bound check, the two arms run in turn on main's tree: FAIL 17 of 20 (worst slice 7 to 20 ms) before, 0 of 20 (4 ms in every run) after.
- The same fix is one commit on `fix/rebasewalk-flaky-1204` (from origin/main, worktree `atlas-flaky`), for the owner.

### 5.3 docs/022 §8.8.54 is used twice
Main (#89, Rd walk; the number is in the log line `Rd gc`) and the slide lane (the driver). Both sections are kept
here with a note. The slide lane renumbers: `PLAN.md` (2 places), `docs/022`, `docs/030`, `slide-next-1204.md`,
`Rebase.cs` (2), `SlideDriveCore.cs`, `atlas.ini`, `rebase.cpp` (4), `tools/selftest/slidedrive/run.ts`.

### 5.4 Three PLAN.md entries named "0y."
`feature/slide-next-1204`, `feature/sims-next-1204` and `feature/mw-next-1204` each added an entry "0y.". Renamed
here only (§1); each lane branch still has "0y.".

### 5.5 `ReBorn.Do` was not silent with the switch off (stream lane, fixed here)
The streaming handoff says that with `ReBorn=0` `Do` returns false and nothing changes. It also wrote
`atlas:reborn refused .. switch-off` and counted `reBornRefusedOther` [verified in `ReBorn.cs`]. No caller reached
that: the save gate (`PagedLots.DropGate`), the probe command and the slide's call ask `ReBorn.On()` first. `Do` asks
`On()` itself now, so a new caller cannot break the off arm.
- The other entry points new on 2026-12-04 were read for the same fault [verified in code]: `Recloud` and `TilePage`
  (`Tick`, `Command`, `WorldQuit`), `Predict.SampleTick`, `LongRoute` (`Load`, `Store`, `Go`, `AutoArm`, `DriveTick`,
  `Probe`), `Rebase.DriveTick`, `MultiWindowSlots.InSameSlot` and the sidecar load, `Rings.DropOwed`, and the new
  internal calls of `longroute.cpp` and `multiwindow.cpp`. None writes a line or changes state with its switch off.
- One records with the switch off: `ReBorn.FromWorld` (from `Born.PageIn`) adds the lot to the session's set with
  `ReBorn=0` too. No line, nothing reads the set while off, cleared at world quit. Left as it is: a test of `On()`
  there could lose lots paged in before the internal calls are registered [inferred].

### 5.7 The R-9 rollback asked EA's builders outside the grid (found by the over-read sweep, fixed here)
The sweep after 5.1: atlas.asi built with AddressSanitizer (`/fsanitize=address`, 2048-byte heap redzones) and every
self-check export run under rundll32, the meta scope too. Control: with 5.1's fix taken out, ASan names the read 376
bytes past the 64-byte block in `FakeElemFix` [verified]. One report in the 16 exports:
- `rebase-strip-check.inl:29` (`FkDescBuild`) and `:20` (`FkClone`) read `grid[-1]`, 4 bytes before the 64-byte grid
  block, and wrote a frame and a shape through that word. `R9Undo` rebuilds a cell at the wrapped cell's x / z
  (`ox = -256`), and `R9One` passed those to the builders (`rebase-strip.inl:348`, `:367`).
- In the game EA's `0xC2A840` and `0xC2A040` test the grid bounds unsigned and return [verified, capstone on the
  installed 1.67 copy]: the rollback left the entered cell's kd-trees and gave no shape, so `R9Undo` answered 0 and the
  session was marked damaged [inferred; no rollback has run in a game].
- Fix: `R9One` asks both with the slot's place; the fakes test the bounds as EA does. `RB_VERSION` stays 30.
- Limit of the method: stack and static fakes have ASan's small compile-time redzones, so a read far past one of them
  can land in a neighbour and stay unseen.

### 5.8 The tiles test's fake vanilla builder read past its block (found by the same sweep, fixed here)
The nine native test exes (`native/atlas/test-*`, `selftest/readable`, `selftest/decodeahead`) under ASan: one report.
`test-tiles/tiles.cpp:95` ran `topt::build` on the 2 x 2 map of step 9 (k = 0, N = 2); the core reads row z + 1 of an
odd row (`terrainopt.h:68`), 0 bytes past the 16-byte block. The fake asks `topt::shape_ok` now, as the three other
callers do. Test only. Not run under ASan: `native/atlas-oop` and its tests, `native/caw-b7`, the terrainopt oracle.

### 5.6 Looked for and not found
- G-720 again (a Mono array bounded by the pad word at `+12`): the six internal calls that take an array read
  max_length at `+8` or take the length from the script with the right value: `FarDesc.Put`, `FarDesc.GetCopy`,
  `LongRoute.NpcSet`, `LongRoute.Route`, `PagedLots.ScriptStream`, `Rebase.DirtyRead`. No lane adds another.
- Two hooks on one address: of the multi-window lane's addresses only `0x68D130` is named elsewhere
  (`rebase-split.inl`); both call it, neither patches it.
- Save handler order, ini keys, gap ids, docs/index.md lines: nothing used twice by two lanes (the `fd` and `seed`
  gates share order 40 on main already).

## 6. Found in the first game run of job B (2026-12-05, s3 queue `atlas-all-1204-local-b`, build `6fccc32`)

Sunset Valley, a new game from the world file, the first household played, 14 min. The street census fix held
(`atlas:tile street objects=1571 tiles=9`). Two findings, both fixed in code here; neither fix has run in a game.

### 6.1 Re-cloud: no lot went out (`out=0 refused=17 scans=17`)

Every refusal was P1's and each is right [verified in `PagedLots.cs`; no rule was changed]:

| Refusal in atlas.log | Rule | Verdict |
|---|---|---|
| `a Sim is routing within 250 m` (the lot `recloud auto` picked) | `Refusal`, `RouteAware` off: any routing Sim, NPCs too, inside `FarM` of the lot | right. It changes by the minute and the command asked one lot once |
| `Sim reference: queued interaction` (one lot, each time) | `SimRefers`: a Sim of any scope at any distance has an interaction queued on the lot or an object on it | right. No distance term on purpose: `drop` destroys the target. Which Sim: not in the log [inferred: an NPC on its way there] |
| `the household refers to an object on the lot` (two lots) | `BuildScope`: an object on the lot is within 6 references of the household, its Sims or their descriptions | right. Which reference: not in the log [inferred: a job or school location] |
| `object 320800F6009241A0: no script proxy (unknown scope)` (one lot, minutes apart) | `ObjectsRefusal`: an id in the native lot vector has no script object | right as built: `drop` destroys through the script object, so this one would stay in the vector and `drop` would FAIL. What the object is: unknown, see the open item |

The bug was the pick, not a refusal [verified in the log and `Recloud.cs`]: a scan asked P1 for one lot (`order[0]`),
a refusal set the next scan 30 s later and backed the lot off for 60 s. So the two best lots that P1 always refuses
came free again in turn and took every scan: 17 scans asked 5 lots of 92, the last 12 scans the same two. The test
command had the same shape: `recloud auto` asked one lot and ended.
- Fix (`RecloudCore.Pick`, `Session`; rule version 2): one scan asks P1's own `Refusal` for the best 16 lots (64 for
  the test command) with one walk of the household's references, and the first lot P1 allows goes out through the
  same `out` and `drop`, which ask P1 again. A refused lot waits 1, 2, 4 .. 32 min, from 1 min again once it went out.
- Self-check: `tools/selftest/recloud` 103 checks, 62 mutants. One check is the run's case: 92 lots, P1 refuses the 91
  best for ever, and the one it allows goes out inside 7 minutes; with the old flat wait that check fails.
- Log: `atlas:recloud refused lot=.. why=..: <reason>` now comes from the pick, at most twice per lot and session, and
  no longer carries `p1: RESULT REFUSED lot ..` inside. `atlas:recloud script on version 2`.
- The same fault elsewhere [verified by reading the back-off users in `mods/atlas/src`: `Born.cs`,
  `SlideDriveCore.cs`]: none of this shape. Born's back-off already doubles (5 s to 5 min) and its loops skip a
  backed-off lot and go on. One place waits behind a backed-off lot: the planner's head lot in `Born.Tick`
  (`Predict.Next`), a speculative page-in only; not followed further.
- s3 repro `atlas-all-stream-sv` asks `recloud auto` again after each minute of play.
- Open, for the owner: (a) the object without a script proxy pins the largest far lot of Sunset Valley for the whole
  session. To say whether it is scenery the refusal line needs the object's native class, which needs a new internal
  call; not built. (b) With `RouteAware=0` any routing Sim inside 250 m blocks a lot, which in a town of this size is
  most lots at most times [inferred from one run]; the route-aware arm (`RouteAware=1`, needs `[Rings] CrossGate=1`)
  was not part of this job.

### 6.2 Born skipped nothing: the world file is not a file package (born 5)

`atlas:born load-summary lots 92, skipped 0 ..; not skipped: source not a DBPF file 29 (a source package had vtable
0x00FFD790, not 0xFB2600)`.
- The class at `0xFFD790` is EA's read-only stream package, "ResourceSystem/DatabasePackedStream" (docs/036 V-036-13
  has the addresses) [verified, capstone on the installed 1.67 image, link stamp `0x52DEC247`]. The world load
  (`0xC63500`, "World/WorldDB") makes this class in both of its branches, so born 1 to 4 never skipped a lot of a world
  file on any PC [inferred: only this PC has run it]. The world cache settings are not the cause: the site that reads
  `IgnoreWorldCache` (`0x6CC570`) opens another package, for the CAS compositor cache [verified].
- Born needs only the path from the source package: the list is keyed by the world file, and the page-in opens that
  file itself through P1's file package (`born.inl`, `OpenPackage`) [verified in code]. The stream package keeps its
  path at `+0x1C` / `+0x20`, where the file package has `+0x24` / `+0x28` [verified: its slots `+0x28` and `+0x2C`].
- Fix: `BornSource` reads the path of either class and refuses any other; `kBornVersion` 5; the born self-check has 3
  more checks (each class with its path at the other's offsets refuses). Behind the same switch, `[PagedLots]
  BornPaged=1`, default 0.
- Not verified, no game run: that the stored path is the `.world` file's; that `born mark` now writes a list; that a
  skipped lot pages in. With no list for the world the next run should show `not listed` where it showed `source not
  a DBPF file`, and an `atlas:born list world=..` line with the path.
- EA 1.69: `0xFFD790` has no row in docs/034 and `sites-ea169.h` (the file package's row is "inferred, nearest").

### 6.3 Pins after this

Start line: `born=5`, the commit of this head. `atlas:born start version 5`, `atlas:recloud script on version 2`,
born self-check 38 checks. The s3 queues `atlas-all-1204*` are repinned with the build they are staged with.
