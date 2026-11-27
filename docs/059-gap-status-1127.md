# 059. Gap register status 2026-11-27 (deduplicated)

One row per real gap from docs/030 (589 G-rows into 218 D-rows), status as of Atlas main `7ed0c75` (0.3.20). Method, counts, top 15 and the awaiting-game lists are in docs/030 §0. Docs only: no game run, no build.

Status: **closed** (cause named in the evidence column), **built** = built, awaiting a game run (queue named when an s3 queue file exists), **open**. Blocks: P0/P1 load beyond 2048 m, far-sim state machine (design/far-state-machine-1127), unbounded water, EA 1.69 port (Lenovo), shipping. Rank = position among open gaps by what they block (1 = first). Rows that stand alone repeat their own G-row text.

| id | gap | G-rows | status | rank | blocks | sev | evidence / source | queue | effort |
|---|---|---|---|---:|---|---|---|---|---|
| D-001 | Worlds above 2048 m load: thing-4096, thing-8192, strip-8192 reached in_world on build bed77cfb2 (11-27 morning, 0 script errors, far-corner poses alive); the FAILs were atlas.log rules (config probe SKIP / extraAsi line), fixed in 0.3.19 / 0.3.20; strip-8192 run 2 also had one unexplained step fail (exit 1); size verdict (memory, load time) still to read from a passing rerun | G-002, G-014, G-018, G-019, G-064, G-068 | built |  | P0/P1 load >2048 | GAME | results 2026-11-27-queue-atlas-p0-load-p0fix-1127 and -8192-patches-p0fix-1127 (steps PASS, log-rule FAIL); docs/052; rerun on 0.3.20 (main20-1127) | atlas-p0-load-p0fix-1127, atlas-8192-patches-p0fix-1127 (repin to 0.3.20; no main20 queue file seen in s3 master) | 1 rerun of 3 jobs ~20 min + 1 h triage of the strip-8192 step fail |
| D-002 | SceneQuadTree ini line not taken (default 2048 tree built) | G-003, G-067, G-093, G-615 | built |  | P0/P1 load >2048 | GAME | docs/052 §3.1, commits 940cfed / 91f004e (0.3.19 ConfigProbe diag); cause still open (I-052-1) | atlas-p0-load-p0fix-1127 with [Diag] ConfigProbe=1 | 1 job ~10 min + 30 min read |
| D-003 | 14 null-cell callers of 0xC2A470 and uniform-grid null cells (P0 crash 0xC2C1B5 class) | G-004, G-009, G-255, G-257, G-259, G-261 | open | 15 | P0/P1 load >2048 | GAME | static read; the 0xC2C1B5 crash was not seen in the 11-27 runs (worlds loaded), cause of the earlier thin-world crash still unread |  | 1 h static |
| D-004 | Physics tree built before world load | G-258, G-266 | closed |  | P0/P1 load >2048 | NICE | docs/039 §1.1 (closes G-266) |  |  |
| D-005 | Harness merge gate: extraAsi, logForbid, defaultIni | G-007, G-011 | closed |  | P0/P1 load >2048 | GAME | atlas.log rules ran in the 11-27 queue results (s3 branch merged) |  |  |
| D-006 | No purpose-built large test world / standing no-large-load rule | G-017 | closed |  | P0/P1 load >2048 | GAME | decision: generated Atlas test worlds allowed (11-26); thing-4096 and strip-8192 jobs ran 11-27 |  |  |
| D-007 | 8192 m memory floor of a filled world and scene/physics MB (+233-607 MB terrain, 268 MB optimizer copy, grids) not measured; empty-world loads measured | G-006, G-061..063, G-083..086, G-277, G-443, G-560 | open | 4 | P0/P1 load >2048 | GAME | 11-27 loads give commit/private/largest-free MB after load: thing-4096 1806/1648/1737, thing-8192 2062-2162/1994-2006/1231-1237, strip-8192 1703-1800/1629-1646/1507; not a filled world yet; docs/049 HS-MW-1 | atlas-p0-load-p0fix-1127 (MemDiag lines) | 1 job with a filled 8192 world + 1 h read |
| D-008 | W8192 patches (14 sites, physics-root write, R7 stub) never proven in the game | G-010, G-013, G-015, G-016, G-020..024, G-072, G-076, G-077, G-089, G-091 | built |  | P0/P1 load >2048 | GAME | built (docs/026, 031 §11); 11-27 thing-8192 and strip-8192 loaded with the patches and far corners alive, log rules failed; counters and click-pick proof still to read | atlas-8192-patches-p0fix-1127 | 2-4 jobs after P0 loads |
| D-009 | CAW routing writer at 8192 m (14-bit portal field) unread | G-012, G-095 | closed |  | P0/P1 load >2048 | GAME | docs/047 §1.4: closed as "same field, same wrap" |  |  |
| D-010 | CAW jobs never run in CAW (routing rebuild, stitched lots, road, B7, mr2, proxy winmm) | G-001, G-005, G-008, G-025..029, G-082, G-103, G-306, G-307 | open | 7 | P0/P1 load >2048 | GAME | jobs in tools/caw/jobs (stitched-4096-lots, strip-road-4096, world-8192-b7, mr2-regions) dry-run only; docs/047 CW-0 | none in s3 (CAW harness jobs) | 4 CAW jobs 30-60 min each + triage |
| D-011 | Packed CAW world loads as new game, lacks layer map 0, imposter keys, uniform type map | G-065, G-066, G-069, G-080, G-614 | open | 8 | P0/P1 load >2048 | SHIP | docs/047 H-7 | none | 2-4 h build + 1 job |
| D-012 | CAW 8192 m: size list, paint writer, undo, twins of portal readers, seam window, block routing | G-071, G-074, G-081, G-090, G-510..515, G-517, G-518 | open | 22 | shipping | GAME | tools built per docs/047 §5; CAW jobs not run; G-090 needs a Rodney decision | none | 4-6 h build + 2 CAW jobs |
| D-013 | CAW window cut/merge tool | G-516 | built |  | shipping | SHIP | docs/047 §8, tools/world-window.ts; offline + real-file round trip | none (caw jobs window-4096-edit, window-4096-roundtrip) | 2 CAW jobs |
| D-014 | Layer object transforms decoded | G-184 | closed |  | shipping | SHIP | docs/047 §8.2, V-047-8 (key-table remap stays G-537) |  |  |
| D-015 | EA 1.69: no address mapped for any Atlas hook (P0, P1, W8192, rings, rebase, OOP, loader A, freeze) | G-070, G-092, G-149, G-174, G-254, G-448 | open | 1 | EA 1.69 port | SHIP | docs/034 site map written; Lenovo port branch feature/atlas-ea169-port-1127 | none yet (Lenovo harness) | port 8-16 h static + game runs on Lenovo |
| D-016 | P1 probe never run in game: lone page-in/out, second save cycle, round trip, vanilla load of a paged save | G-030..032, G-104, G-106, G-131, G-134 | built |  | P0/P1 load >2048 | GAME | docs/007, 016, 020; main-smoke on-sv failed hollow 11-27, fixed by 422b41d / 86ccf60 (0.3.20) | atlas-p1-probe-1126, atlas-main-smoke-p0fix-1127 | 3-4 jobs ~1 h |
| D-017 | Every ms per lot / page-in cost is an estimate; timers built, never run | G-034, G-035, G-108, G-145, G-333 | built |  | P0/P1 load >2048 | GAME | docs/023 §6 timers built | atlas-p1-probe-1126, atlas-loader-a-1126 | 2-3 jobs 30-60 min |
| D-018 | P1 save matrix, travel, damaged-session save block, refused-save dialog | G-112, G-114, G-141, G-146, G-147, G-154, G-155, G-240 | open | 9 | shipping | SHIP | docs/007 §6.4, 029; SaveBracket on main | atlas-main-smoke-p0fix-1127 (partial) | 21-row matrix, 3-5 jobs, 1-2 h |
| D-019 | Paged-page content and census unknowns (file bytes to memory, spawners, task stacks, role records, mod objects) | G-124..130, G-138..140, G-314..316 | open | 18 | P0/P1 load >2048 | SHIP | docs/013, 016, 020 | none (tools/lot-census.ts) | static + census 2-4 h |
| D-020 | Probe drop leaves routing node and lot edge/grid data behind | G-118, G-122, G-123 | open | 10 | P0/P1 load >2048 | SHIP | docs/012 C-012-2, 015 §3 |  | 1-2 h static + 1 job |
| D-021 | Imposter regen around paged lots, imposter bytes and look | G-143, G-144, G-227, G-228, G-230 | open | 28 | shipping | SHIP | docs/021 | atlas-rings-fog-1126 | 1 h static + 1 job |
| D-022 | Loader A game run: parked node read by EA, destroyed-while-parked PostLoad, save drain, travel saves, stuck nodes, kill criteria | G-038, G-040..042, G-044, G-156..158, G-161 | built |  | P0/P1 load >2048 | GAME | docs/023 §9.10 / §9.10.1, merged (031 §11) | atlas-loader-a-1126 | 4-6 jobs ~1 h setup |
| D-023 | Loader A static reads (parking completeness, save frames, footprint flush, listeners, slot audit, thunks) | G-039, G-043, G-045, G-162..165, G-168, G-335..349, G-351, G-352 | open | 34 | shipping | GAME | docs/023 §9.8-9.10 |  | static 3-6 h |
| D-024 | Loader A not wired to rings AtlasSaveBlock | G-160, G-169 | closed |  | shipping | SHIP | rings and loader A both on main (031 §11.1, §16.7); SaveBracket handlers on main |  |  |
| D-025 | Region files: CAW open of a split region, sub-resources, post-save repair, installer step, load check, split/stitch compare | G-100..102, G-185..189, G-302 | open | 29 | shipping | SHIP | docs/022 [RF] §5.3, 047 §3 | none | 6-10 h |
| D-026 | World switch cost and EA load facts (switch <90 s filled, load fixup, name swap, chooser, deleted region file, big saves) | G-170, G-172, G-175, G-177..182, G-191..193, G-444..446 | open | 19 | shipping | SHIP | docs/022 §2, 027 §4, 039 §3 | none | static 2-4 h + 3 game jobs |
| D-027 | Region-store leftovers: sea level, undecoded resources, road width, object id clash, proxies | G-183, G-353, G-356..360 | open | 74 | shipping | SHIP | docs/022 [RF] §5.3 |  | static 2-3 h |
| D-028 | frozenTwinDropped cleanup, greyed region, bring-home | G-176 | open | 30 | far-sim state machine | SHIP | docs/022 §6.4 |  | build 2-4 h |
| D-029 | FZ-1 game test and frozen park (hold/release exactness, park, placement-file reload) | G-049, G-202, G-203 | built |  | far-sim state machine | GAME | docs/042 (0.3.13), 031 §15 | atlas-frozen-sim-1126, atlas-frozen-park-1126 | 2-4 jobs |
| D-030 | RG-3: parking household across travel save and load; fetch form; FZ-2 | G-046..048, G-195, G-208 | open | 2 | far-sim state machine | GAME | docs/042 §14 (fetch branch G-048 not built) | none | build 2-4 h + 4 game jobs |
| D-031 | Freeze static reads: H2 callees, struct records, time fields, listener list, NRaas managers, elder death hour, pregnancy | G-196..201, G-204..206, G-211..214, G-366..374 | open | 11 | far-sim state machine | SHIP | docs/022 §11, s3 361 §6.5 |  | static 4-8 h |
| D-032 | Window/block mode: household Sim outside the window | G-207 | open | 20 | far-sim state machine | SHIP | docs/022 §8.1, §6 |  | design 1 h |
| D-033 | Rebase RB-1..RB-4: scan tool, permute/shift, typed walk, stall numbers (built P1-P3, R-7..R-9, UH-1..8; never run in game) | G-050, G-215..217 | built |  | unbounded water | GAME | docs/031 §16.4, §16.6; docs/022 §8 | atlas-rebase-p1-1126, atlas-rebase-p2-1126, atlas-rebase-p3-1126, atlas-rebase-terrain-slide-1127, atlas-rebase-strip-build-1127, atlas-rebase-strip-compare-1127 | 6 jobs ~1.5 h |
| D-034 | Rebase slice mode (RB-M) not built | G-218 | open | 31 | shipping | SHIP | docs/022 §8.8 |  | build 3-5 h + 2 jobs |
| D-035 | Rebase thread, reader and cache unknowns (calling threads, clock bit, height readers, s3 caches, interpolation) | G-219..226, G-384..386 | open | 35 | shipping | SHIP | docs/022 §8.7 |  | static 3-5 h |
| D-036 | Window restore at load (design A), built offline with 42 checks | G-606, G-609, G-616, G-617 | built |  | unbounded water | GAME | docs/022 §8.8.18, commits 992210f, b16eef4 | atlas-window-restore-1127 | 1-2 jobs |
| D-037 | UH hard-stop leftovers (tree origin move, lot-count-0 footprints, finished paths, FrameBlock, SpeedTree, effects, bridges, rollback) | G-600..605, G-607, G-608, G-610, G-611, G-613, G-618, G-623 | open | 16 | unbounded water | GAME | docs/022 §8.8.17-18 | atlas-window-restore-1127 (partial) | static 4-6 h + game |
| D-038 | HeldRoutes / HeldPaths / PathTypes built offline | G-612 | built |  | shipping | SHIP | docs/022 §8.8.19, merge 1fc99a9 | atlas-window-restore-1127 | in window-restore jobs |
| D-039 | Pond, sea and water grid follow the window (pond surface, grid on re-entry, range gate, SeaWindow, SeaRange, SeaLocal) | G-625, G-626, G-656, G-680..682 | built |  | unbounded water | GAME | docs/022 §8.8.20-24, merge 1c7ce73, commits 2fd3075 25a5931 07b91ad d2e57f6 17d9293 | none (no sea/pond queue yet) | queue write 30 min + 2-3 jobs |
| D-040 | R-9 held roads/ponds, leftover readers, effect scan (closed static or offline) | G-619..622, G-624, G-627..629 | closed |  | unbounded water | GAME | docs/022 §8.8.18-21, commits 06e2b7a d70ca0c 240e4b2 |  |  |
| D-041 | Review fixes of main 0.3.16 (sidecar key, manifest, park scope, save gates, imposter byte, R-9 half, born quit, oop ops) | G-630..639 | closed |  | shipping | SHIP | docs/031 §16, commits 3876b52 476566d ea20414 04f2f89 2d81093 cbfd560 617670a 17a11a1 |  |  |
| D-042 | Water grid build 2-3 s / 10 s, 4/8 km footprint and grid MB, water in window math | G-271, G-291, G-389 | open | 14 | unbounded water | NICE | docs/006 row 11, 022 §8.1-8.2 | s3 watergrid-* queues give vanilla timing | static + 1 measure job 1 h |
| D-043 | Rings build (fog, imposter pager, save guard) never run in game | G-051..054, G-229, G-231, G-234, G-411, G-412 | built |  | shipping | GAME | docs/029, 021, 028; merged 031 §16.7 | atlas-rings-fog-1126 | 3-4 jobs |
| D-044 | OOP game proof: restart host on, K2-K7, T4 physics rebuild guard | G-055, G-235..239, G-420, G-423..425, G-442, G-447 | built |  | shipping | GAME | docs/025, 031 §11.3 (guard built) | atlas-oop-1126 | 3-4 jobs + 10 h stress |
| D-045 | OOP script half written | G-056 | closed |  | shipping | GAME | docs/030 §3.1: merged 2026-11-26 |  |  |
| D-046 | OOP gate: D8 first world load, world manager set time | G-440, G-441 | closed |  | shipping | GAME | docs/031 §11.2 (fixed in code 0.3.9) |  |  |
| D-047 | OOP D2 restart-host wait | G-657 | closed |  | shipping | SHIP | commit 1b90439, 0.3.20-pre (60 s wait for Apex host answer) | atlas-oop-1126 rerun |  |
| D-048 | OOP install step, Apex PRs 157/158, plugin host, refuse-save hook, version ranges, slow-plugin test, atlas.cpp before gate | G-088, G-152, G-241..245 | open | 32 | shipping | SHIP | docs/025 §9.2, 027 §3 |  | build 1-2 h + Apex coordination |
| D-049 | Seed sims P2-P4 built offline, game runs pending | G-059, G-209, G-210, G-248..250 | built |  | far-sim state machine | GAME | docs/048 (merged 0.3.18) | atlas-seed2-bake-1127, atlas-seed2-p3p4-1127 | 2 queues, 3-4 jobs |
| D-050 | Seed sims statics (story progression, ids, MakeUniqueId, SdiSimThread merge, helpers) | G-173, G-194, G-246, G-247, G-251..253, G-426..430 | open | 12 | far-sim state machine | SHIP | s3 361 §6-7, 362 |  | static 3-5 h |
| D-051 | Seed sims P3 gaps: looks pool hash, career level, aging in visit, inbound refs, Virtual caller, outside box, save rows | G-542..548 | open | 5 | far-sim state machine | SHIP | docs/048 §2-4 | atlas-seed2-p3p4-1127 (partial) | build 2-4 h + jobs |
| D-052 | Far residents as SimDescription only: bytes per description, far-town population, summary need | G-115, G-116, G-120, G-121 | open | 6 | far-sim state machine | SHIP | docs/011, 012, s3 350, 361 |  | 1 measure job + static 1 h |
| D-053 | Far-desc store host fixes F10/F11/F18 | G-650..652 | closed |  | far-sim state machine | SHIP | merge b4eefb1 (far-desc-host-1127), docs/045 §8.4 | atlas-far-desc-1126 rerun |  |
| D-054 | Far descriptions: by-id holder census, class (b) picks, walkers of sHouseholdList, NRaas population, Boehm growth, cost | G-520..526, G-653 | open | 3 | far-sim state machine | GAME | docs/045 §1-3 | atlas-far-desc-1126 | static 4-8 h + 2 jobs |
| D-055 | Long-route planner items closed by read, decision or build | G-495, G-496, G-498, G-502, G-504, G-506 | closed |  | shipping | SHIP | docs/046 §4 (LR-1 reads, Rodney decision 11-26, cddec77, 0.3.15) |  |  |
| D-056 | Long-route open: closest-waypoint band, store snapshots, NPC hand-off at exits, tile graph limits, guard scope, host store, household corridor | G-493, G-494, G-497, G-499..501, G-503, G-505, G-532..536, G-654, G-655, G-677 | open | 13 | far-sim state machine | SHIP | docs/046 §4.8-4.9, 057 §5.1 | none | build 4-8 h + game jobs |
| D-057 | Long-route rebase pass for R chunk table (0.3.15) | G-519 | built |  | shipping | SHIP | docs/046 §4.7.3, 031 §16.4 | atlas-rebase-p2-1126 | in rebase jobs |
| D-058 | Multi-window design (docs/049): slots, render isolation, leakage, quotas, sim-only tier, sidecar, 6th split | G-561..584 | open | 17 | far-sim state machine | GAME | docs/049 (design; decisions G-579/580/584 fbd02b4); needs an 8192 m world | none | design done; build 4-8 h per package, several packages |
| D-059 | Predictive staged streaming unknowns (hit rate, AsyncLoader off-thread, queued targets, strip/tile costs, slot parenting) | G-640..649 | open | 21 | shipping | SHIP | docs/050 | atlas-predict-1127 | 1 job + static 2-4 h |
| D-060 | Houseboat guards and far docks (HB-0..HB-4) built offline | G-670..672, G-676 | built |  | unbounded water | SHIP | docs/057 §6, merge a8b0908 | none (IP job spec in docs/057 §6) | queue 30 min + 2 jobs |
| D-061 | Houseboat open: strip near edge, hull body, lot creation rebuild, gangway page-out, lot offsets | G-673..675, G-678, G-679 | open | 33 | unbounded water | SHIP | docs/057 §3-7 |  | static 2-3 h + game |
| D-062 | Lot seams: footprint in slide, LotCells, world-empty by box, P1 LotRect distance | G-661..663, G-666 | built |  | shipping | SHIP | docs/058 §6-7, merge 255c7a5; game half open (I-058-5, I-058-6) | none (job spec docs/058 §8) | queue 30 min + 2 jobs |
| D-063 | Lot seams open: Edit Town lot draw, CAW window seam refusal | G-664, G-665 | open | 75 | shipping | SHIP | docs/058 §1, §3 |  | static 1 h |
| D-064 | Terrain tile / paint / height pagers: kill criteria and paint pager | G-079, G-281..284 | built |  | P0/P1 load >2048 | SHIP | docs/044, 031 §16.3 (0.3.14) | atlas-tile-pager-1126, atlas-hs1-terrain-1126 | 2 jobs |
| D-065 | mono_add_internal_call (0xE82550) from helper thread safe [inferred] | G-033 | open | 23 | P0/P1 load >2048 | GAME | 020 gap 8 |  | 20 min |
| D-066 | probe run does out then drop at once: drop meets verify-pending (3) | G-036 | open | 24 | shipping | GAME | 025 §9.2 gap 1 |  | 15 min |
| D-067 | main-heap walk time us= in game and growth with fragmentation (lock hold); simhc-correct-1126 dry-run only | G-037 | open | 25 | P0/P1 load >2048 | GAME | s3 362 §5.1, §4 (branch) |  | 10 min + setup |
| D-068 | unsigned x64 plugin DLL not flagged by Kaspersky | G-057 | open | 26 | shipping | GAME | 025 I-025-6, §6.4 |  | in A1/A3 job |
| D-069 | restart host relaunch under Steam and EA app unverified (Apex doc "Unverified"); Atlas gate re-run inherits it | G-058 | open | 27 | shipping | GAME | 027 §4 Q4 |  | 1 job |
| D-070 | paint in last tile row (index 65,535) never written + read back in CAW; cap "fits exactly" only static (V-005-5) | G-060 | open | 36 | P0/P1 load >2048 | SHIP | 005 §8.1 rest, 009 §8.1 |  | 30-60 min + 1 CAW job |
| D-071 | owner of 86.8 MB save view (not the image's mapping 0xEA4E9F) and how it scales with world size | G-073 | open | 37 | P0/P1 load >2048 | SHIP | 007 §14.6, 011 M5, 018 I-018-1 |  | 1-2 jobs |
| D-072 | B4 checks each 0x9063660E list < 65,536, but link ids are u16 1-based over lists 1-4 combined: combined total cap not in world check | G-075 | open | 38 | P0/P1 load >2048 | SHIP | 008 B4, 004 §3.7 |  | 30 min |
| D-073 | page made in a bake world loads in shells-only final world; disjoint id ranges per bake set; nothing built | G-078 | open | 39 | P0/P1 load >2048 | SHIP | 012 C-012-4, kill 4, BK1-BK3 |  | 4-6 h + 4-8 bake loads |
| D-074 | Ring budget: largest free block after load on big world with one town; MB per lot/square from real page-out, dense vs suburban (rates are ev | G-087 | open | 40 | shipping | SHIP | 019 I-019-11, §H.3 (a)(b) |  | rides jobs |
| D-075 | atlas.asi, its sites and the R7 / PortalFlagRefs coordinated entry are not in s3 docs/68 / hook-table.csv; Apex conflict scan blind to Atlas | G-094 | open | 41 | P0/P1 load >2048 | SHIP | 027 rule 14, §1.2 B10 |  | 30 min |
| D-076 | lot-id generator 0x105C0CB0 16-bit helper unread; duplicate ids if two sources derive from same EA world (stitcher must check) | G-096 | open | 42 | P0/P1 load >2048 | SHIP | 005 §4, §7.6 |  | 30 min |
| D-077 | only chunk resource 0xAE39399F (0x10254AC0) seen keyed z x 0x10000 + x; other per-chunk types inferred same; moved chunks need new keys | G-097 | open | 43 | P0/P1 load >2048 | SHIP | 005 §7.5 |  | 30-60 min |
| D-078 | paint layer merge by texture across sources is design only (max 256 layers, 1-byte index) | G-098 | open | 44 | P0/P1 load >2048 | SHIP | 005 §7.4 |  | 1 h |
| D-079 | CAW memory only for empty world (1.45-1.49 GB AS); session with lots, objects, routing, export unmeasured | G-099 | open | 45 | P0/P1 load >2048 | SHIP | 009 §0 V-009-5, 005 §0 |  | 1 CAW job |
| D-080 | native source of game guid (GetCurrentGameGuid), stable per save, survives Save As / hand copy? (020 stores u64 guid; source unread) | G-105 | open | 46 | P0/P1 load >2048 | SHIP | 007 I-007-5, §14.9, 020 header |  | 30-60 min + jobs |
| D-081 | MB kept out (66-150 at 4096) and save-time transient cut (-30..-39%) inferred; largest free block A/B vs off arm not run | G-107 | open | 47 | P0/P1 load >2048 | SHIP | 007 I-007-4, §9, §10 kill 5, P6, 012 C-012-8 |  | 1 h + smoke + 4-6 jobs |
| D-082 | batch destroy of a lot's objects at runtime: routing rebuild cost unknown (bulldoze 0x7868E0) | G-109 | open | 48 | P0/P1 load >2048 | SHIP | 007 §11 B2 |  | in P1 jobs |
| D-083 | NPC lot-scoped queries (story progression, services) and 297 world-wide type queries on paged lots: census not done (docs/320 b5) | G-110 | open | 49 | P0/P1 load >2048 | SHIP | 007 §11 B4, §4 |  | 1-2 h |
| D-084 | write-ahead hook site for mod saves skipping OptionsModel.SaveGame (LoadSaveManager.SaveGame or lower; s3 docs/343 SD-4) | G-111 | open | 50 | P0/P1 load >2048 | SHIP | 007 §8 last row |  | 30-60 min |
| D-085 | NRaas ErrorTrap / Overwatch walk every object: stand-down detection not designed or tested | G-113 | open | 51 | P0/P1 load >2048 | SHIP | 007 §10 kill 8 |  | 1 h + 2 jobs |
| D-086 | [LotPool] Trim off/on, lp* counters, AllocSitesOwners at load, rig pose core list 0x11CD8C0: row 1 per resident town (not per town on disk / | G-117 | open | 52 | P0/P1 load >2048 | SHIP | 012 M2a, C-012-9, kill 6 |  | ~30 min + 2 jobs |
| D-087 | page manager: resident budget K from largest free block; page-in bursts adding never-freed cores (row 1 creep) inferred | G-119 | open | 53 | P0/P1 load >2048 | SHIP | 012 §3.1, §4 P4 |  | 6-10 h + 5 jobs |
| D-088 | Read through own stream context needs no resource-manager registration | G-132 | open | 54 | P0/P1 load >2048 | SHIP | 020 I-020-3 |  | rides job |
| D-089 | Host +0x128 -> 0xD803B0(id,1,1,b) drops cached handle entries; harmless for live objects | G-133 | open | 55 | P0/P1 load >2048 | SHIP | 020 I-020-4; 016 §3 |  | 30 min |
| D-090 | Four Sim checks cover every Sim-side ref into a pageable object; posture container, carried objects not read | G-135 | open | 56 | P0/P1 load >2048 | SHIP | 016 I-016-4; 016 §5 |  | 1 h + job |
| D-091 | Route native destination point not read: a Sim routing to a far lot not named by a script field is unseen until within FarM (household-rule  | G-136 | open | 57 | P0/P1 load >2048 | SHIP | 020 §9 |  | 1 h |
| D-092 | Alarms/broadcasters owned by paged objects travel as an extra root of our class and re-register at page-in (Lot+SavedData stays resident) | G-137 | open | 58 | P0/P1 load >2048 | SHIP | 016 §6.4 |  | 2 h |
| D-093 | EA main heap [0x11CB864] core count / free bytes inside cores not read: "no new cores" unprovable; burst raise may hold more than sum (cores | G-142 | open | 59 | P0/P1 load >2048 | SHIP | 020 §9; 019 §H.3(c) |  | 1-2 h |
| D-094 | EA loader with saved lot state for a lot id the world file lacks (lot load around 0xC70320, lot table build) | G-148 | open | 60 | shipping | SHIP | 022 §2.3 C1, I-022-9 |  | 1 h + 1 game job |
| D-095 | restoring an older Apex backup (zip of .sims3 only) loses paged lots: manifest stamp missing, pages pruned (docs/007 §6.4 step 5) | G-150 | open | 61 | P0/P1 load >2048 | SHIP | 027 §0 break 1, §1.2 B6 |  | 1-2 h; PR-S1 ~1 day |
| D-096 | Apex export/import across machines carries no pages, far sidecar, placement file | G-151 | open | 62 | P0/P1 load >2048 | SHIP | 027 §0 break 2, B9 |  | ~1 day |
| D-097 | Atlas tool rules not implemented: page-key collision check, keep file times, staged atomic save writes, own installer into InstalledWorlds,  | G-153 | open | 63 | shipping | SHIP | 027 rules 2-4, 7-8, 11 |  | 2-4 h |
| D-098 | call (steps 1-7) still one piece 12-45 / 55-245 ms; own create loop A1/A2 not built | G-159 | open | 64 | shipping | SHIP | 023 §9.10 gap 2, §9.9 |  | 3-5 h, 4-6 jobs |
| D-099 | own loop over 0x939B60 across frames (L1) leaves world consistent | G-166 | open | 65 | shipping | SHIP | 023 I-023-3 |  | in A1 jobs |
| D-100 | nothing but page-in reads a lot under §3.3 rules | G-167 | open | 66 | shipping | SHIP | 023 I-023-6 |  | 1 h |
| D-101 | EA travel: switch with no Sim; traveller left in a frozen region .nhd; whole-world freeze needed for exactness (F0/F0b in 022 §11) | G-171 | open | 67 | far-sim state machine | SHIP | 019 §8.1, I-019-12; 022 §6, §11 |  | 4-6 h + 2 jobs |
| D-102 | save with window not at origin: slide back before native save or sidecar origin [inferred, undecided]; saves follow C1-C3 | G-190 | open | 68 | shipping | SHIP | 022 §8.2 saved positions, §8.1 |  | 30 min + 1 game job |
| D-103 | Slicing inside one lot (own loop over 0x939B60, chunked pages) consistent | G-232 | open | 69 | shipping | SHIP | 019 §8.10; 023 I-023-3, I-023-5 |  | 1-2 h + job |
| D-104 | Edit Town / map view on non-resident lots: which Edit Town actions may wait for page-in | G-233 | open | 70 | shipping | SHIP | 019 §8.8 |  | 1-2 h |
| D-105 | P0 8192 world with full paint layers for a second floor measurement | G-256 | open | 76 | P0/P1 load >2048 | NICE | 012 open 4 |  | 30 min + 1 job |
| D-106 | Thin 2048 m load time = one sample (43 s) | G-260 | open | 77 | P0/P1 load >2048 | NICE | 014 §0 |  | rides job |
| D-107 | TerrainData+0xA8 set in every world before live mode (no clear found outside terrain range) | G-262 | open | 78 | P0/P1 load >2048 | NICE | 015 I-015-2 |  | 30 min |
| D-108 | Per-lot 4-byte grids 0xB125533A / 0x05FF6BA4 are lot terrain heights | G-263 | open | 79 | P0/P1 load >2048 | NICE | 018 I-018-3 |  | 30 min |
| D-109 | Per-lot 0x06DC847E = lot paint; third layout (82-107 entries per file) undecoded | G-264 | open | 80 | P0/P1 load >2048 | NICE | 018 I-018-4 |  | 1 h |
| D-110 | PNG loader 0x1025DDC0 internals; sea, road-network, weather init after terrain create in InitFromImage 0x10240110 not read for size limits | G-265 | open | 81 | P0/P1 load >2048 | NICE | 005 §8.3 |  | 30-60 min |
| D-111 | routing quadtree node key width not found (leaf 0x20 bytes 0x667A3E) | G-267 | open | 82 | P0/P1 load >2048 | NICE | 006 §5.5, 008 §5 |  | 30-60 min |
| D-112 | lot hash grid cell size WM+0x1D0 unread (key fails at >= 65,536 cells per side) | G-268 | open | 83 | P0/P1 load >2048 | NICE | 006 §5.5, row 8 |  | 30 min |
| D-113 | 4096.0f sites 0x6EB7DA, 0x8A4937, 0x8A55CB, 0xA5E156, 0xA5F3B4, 0xA7E634, 0xA859BD and 16 x 32767.0f sites classified by pattern only; int i | G-269 | open | 84 | P0/P1 load >2048 | NICE | 006 §5.6, §2, I-006-4 |  | 1 h |
| D-114 | seventh u16 count loop of 0x9063660E loader (0xB81C8E) not matched to a field (inferred road textures) | G-270 | open | 85 | P0/P1 load >2048 | NICE | 006 §5.7, row 6, 004 §3.7 |  | 15-30 min |
| D-115 | "unpack" (page all in, save) may not fit at 8192 m: inferred, no 8192 path (B5 dropped) | G-272 | open | 86 | P0/P1 load >2048 | NICE | 007 §5 |  | - |
| D-116 | unbounded world: physics root rebuild on world change, scene box hook after 0xEC9D4E: later package, undesigned | G-273 | open | 87 | P0/P1 load >2048 | NICE | 008 B5, §2.1 |  | 1 h |
| D-117 | meaning of each 32.0f / 1/32 site unread; chunk math via shifts or int 32 not searched (count is lower bound) | G-274 | open | 88 | P0/P1 load >2048 | NICE | 008 §0, 010 §2.2 |  | - |
| D-118 | portal stream (reader 0x64F590 via 0x62C920) lives in world file and saves: not traced | G-275 | open | 89 | P0/P1 load >2048 | NICE | 010 I-010-3 |  | 30 min |
| D-119 | stub runs under routing lock the game already holds: inferred | G-276 | open | 90 | P0/P1 load >2048 | NICE | 010 §3 |  | 30 min |
| D-120 | Render jitter at 8 km from origin (f32 view math) | G-278 | open | 91 | P0/P1 load >2048 | NICE | 019 §2.3 |  | rides job |
| D-121 | No code outside paint class walks layer vectors (whole-image search not done) | G-279 | open | 92 | P0/P1 load >2048 | NICE | 015 I-015-1 |  | 1 h |
| D-122 | Nothing writes world height samples in game | G-280 | open | 93 | P0/P1 load >2048 | NICE | 015 I-015-4 |  | 30-60 min |
| D-123 | Height-field share of terrain rays (H1) unmeasured; 30-odd getter 0xF1D820 sites in render classes not read one by one | G-285 | open | 94 | P0/P1 load >2048 | NICE | 015 §2.2 |  | 30 min |
| D-124 | One EA world cannot route past 8192 m without second planner (verified parts, inferred whole); 022 §8 window is the alternative | G-286 | open | 95 | P0/P1 load >2048 | NICE | 019 I-019-2, §2.1 |  | 1 h |
| D-125 | Positions f32 "everywhere" (no fixed-point world coordinate) [inferred from 006 grep] | G-287 | open | 96 | shipping | NICE | 019 §1.1 |  | 1 h |
| D-126 | Script stream grows linearly with resident content (>100 MB contiguous at 16 towns resident) | G-288 | open | 97 | P0/P1 load >2048 | NICE | 018 I-018-2 |  | 20 min |
| D-127 | Riverview layer count (claim 21) not checked (no copy) | G-289 | open | 98 | P0/P1 load >2048 | NICE | 018 §7 open |  | 10 min |
| D-128 | Road records ~5,500 at 8192 m, filled 16-32 km exceeds 65,535 [inferred x4] | G-290 | open | 99 | P0/P1 load >2048 | NICE | 018 §3 |  | 10 min |
| D-129 | walk 2 m/s, built-up 18 / centre 30 lots per 512 m square [inferred]; tile sizes vs 128 m alignment not re-read | G-292 | open | 100 | shipping | NICE | 023 §5 |  | 30 min |
| D-130 | graph height at +4 (routing world +0x58) inferred | G-293 | open | 101 | P0/P1 load >2048 | NICE | 026 §2.1, V-026-11 |  | 15-30 min |
| D-131 | WM +0xF0 in normal play not read: a script mod calling LoadSaveManager.SaveWorld in normal play would write the start world file (inferred) | G-294 | open | 102 | P0/P1 load >2048 | NICE | 026 §3.3 |  | 30 min |
| D-132 | resource read by 2nd paint reader 0xC23CB0 (caller 0xC29D86, other type id) not identified (inferred per-save/per-lot paint map) | G-295 | open | 103 | P0/P1 load >2048 | NICE | 026 §7#7, §3.2 |  | 30 min |
| D-133 | which handle holds old .layer when swap 0x105BDC50 fails; step-5 write failures (0x1006CEF0) silent, reported nowhere? | G-296 | open | 104 | P0/P1 load >2048 | NICE | 005 §2, §8.2, I-005-1, 009 §8.6 |  | 30 min + 1 CAW job |
| D-134 | where CAW sets scene culling bounds; "no fixed box" inferred (construction site not found) | G-297 | open | 105 | P0/P1 load >2048 | NICE | 005 §8.5, §5, I-005-2 |  | 30-60 min |
| D-135 | chunk mesh residency in editor (all 256 chunks x 0.53 MB = 135 MB at once?) | G-298 | open | 106 | P0/P1 load >2048 | NICE | 005 §8.7, §1 mem table |  | 30 min + 1 CAW job |
| D-136 | limit written other than 16-bit cast / 0xFFFF / 2048-4096-65536 const could be missed in 455-function text sweep | G-299 | open | 107 | P0/P1 load >2048 | NICE | 005 §1 sweep caveat |  | - |
| D-137 | source image (33.5 MB) freed after import: lifetime inferred | G-300 | open | 108 | P0/P1 load >2048 | NICE | 005 §1 mem table |  | 15 min (same job) |
| D-138 | MaxActiveLots / PlatformMaxActiveLots (0x102338F0, 0x1023A440) values and use unread (detail-lot count; game side unchecked too) | G-301 | open | 109 | P0/P1 load >2048 | NICE | 005 §4 |  | 30 min |
| D-139 | Setra quadrant channel net (15.9% under water at sea 29): real riverbeds or sea estimate / lift +19.5 m wrong | G-303 | open | 110 | P0/P1 load >2048 | NICE | 009 §5, §10.4 |  | 30 min + 1 CAW job |
| D-140 | hill seams too steep for roads/lots: 24.5 m at x 1404, 28.0 m at x 3868 per 32 m | G-304 | open | 111 | P0/P1 load >2048 | NICE | 009 §5, §10.4 |  | 30 min + 1 CAW job |
| D-141 | which lookups the copied CAW still reads from install-folder registry | G-305 | open | 112 | P0/P1 load >2048 | NICE | 009 §1 |  | 30 min |
| D-142 | CAW saver map ([owner+0xC]) is the reader's class, tile count at +0x18 | G-308 | open | 113 | P0/P1 load >2048 | NICE | 028b7 I-028-2 |  | 20 min |
| D-143 | export bundle container: plain folder vs zip without deps | G-309 | open | 114 | P0/P1 load >2048 | NICE | 007 §14.10 |  | 15 min |
| D-144 | byte 0x11E90F4 (setter 0x94EE70 from 0xEC9A40) = start-up / dev switch: inferred | G-310 | open | 115 | P0/P1 load >2048 | NICE | 007 §1 finding 2 |  | 15-30 min |
| D-145 | 0xAB5FC0 caller of id-vector import 0x93A610 not read | G-311 | open | 116 | P0/P1 load >2048 | NICE | 007 §1 finding 9 |  | 15 min |
| D-146 | object byte split 45/40/9/6% by family unmeasured (013 counts, not bytes by family) | G-312 | open | 117 | P0/P1 load >2048 | NICE | 011 C-011-4, M3 |  | 30-60 min |
| D-147 | does world load drain lot messages between lots (staged load lowers row 1 at K = 1; s3 docs/344 §9.6 item 1) | G-313 | open | 118 | P0/P1 load >2048 | NICE | 012 open 3 |  | 30-60 min |
| D-148 | FishingSpotData collections read-only after ctor (copy-safe) | G-317 | open | 119 | P0/P1 load >2048 | NICE | 016 V-016-9 |  | 20 min |
| D-149 | 0xC6E060 (EA whole-lot reload) caller unknown, reachable in live game? | G-318 | open | 120 | P0/P1 load >2048 | NICE | 016 I-016-2; §4 |  | 20 min |
| D-150 | World-level mode at load set via slot +4 with a stream (caller not traced) | G-319 | open | 121 | P0/P1 load >2048 | NICE | 016 I-016-5 |  | 20 min |
| D-151 | Group formatter second-run effect on live objects (re-register all) unread; moot while page has no group record | G-320 | open | 122 | P0/P1 load >2048 | NICE | 016 §4 |  | 20 min |
| D-152 | Id generator 0x7CFC00 units inferred; paged-out id may be handed out again (retry only vs live). Guard: lookup before page-in, pin on hit | G-321 | open | 123 | P0/P1 load >2048 | NICE | 016 §7; 020 §2.6, §9 |  | 30 min |
| D-153 | Scene add 0xAC1130 on a lot that still has objects may add residents twice | G-322 | open | 124 | P0/P1 load >2048 | NICE | 020 gap 6 |  | 20 min |
| D-154 | Which of longjmp/_setjmp3/RaiseException carries managed exceptions through native frames | G-323 | open | 125 | P0/P1 load >2048 | NICE | 020 §9 |  | 30 min |
| D-155 | EA lookup of script context needs script component type id (not read; probe walks set by vtable) | G-324 | open | 126 | P0/P1 load >2048 | NICE | 020 §2.3 |  | 20 min |
| D-156 | Save AtlasP1-SV and page folder left behind (harness has no delete-save) | G-325 | open | 127 | P0/P1 load >2048 | NICE | 020 gap 10 |  | 20 min |
| D-157 | record compression in EA-written pages unknown (RefPack decoder built on oop branch anyway) | G-326 | open | 128 | P0/P1 load >2048 | NICE | 023 §2.1, §8.4, 025 §2 |  | 10-20 min |
| D-158 | 0x94FF00 begin stopwatch this not read | G-327 | open | 129 | P0/P1 load >2048 | NICE | 023 V-023-5 |  | 10 min |
| D-159 | L2 chunked pages can carry cross-chunk references | G-328 | open | 130 | P0/P1 load >2048 | NICE | 023 I-023-5 |  | hours |
| D-160 | retention fixed at 5 manifests; player Keep > 5 not followed | G-329 | open | 131 | P0/P1 load >2048 | NICE | 027 §4 Q3 |  | 30 min |
| D-161 | Apex "Clean a save" keeps the docs/007 stamp (ticks, Sim count, guid) | G-330 | open | 132 | P0/P1 load >2048 | NICE | 027 I-027-1 |  | 20 min |
| D-162 | Atlas P1 probe "p1 mem" lines do not call ts3native_mainheap yet | G-331 | open | 133 | P0/P1 load >2048 | NICE | s3 362 §2.5 |  | 30 min |
| D-163 | freeKB under-reads: Apex FastMemory / [Alloc] caches hold freed chunks outside heap lists; direct blocks >= 128 KB not counted (I-629-6 infe | G-332 | open | 134 | P0/P1 load >2048 | NICE | s3 362 §5.4 |  | - |
| D-164 | W1 buffer not fed to the call; EA re-reads the file on sim thread | G-334 | open | 135 | shipping | NICE | 023 §9.10 gap 3 |  | 1-2 h |
| D-165 | 12 other +0xD0 lock hits taken as other classes [inferred]; register-loaded locks >24 bytes back missed | G-350 | open | 136 | shipping | NICE | 023 §9.8.4 |  | 30-60 min |
| D-166 | Proxies outside scene-quadtree box pile into edge nodes [inferred from 006 row 4] | G-354 | open | 137 | shipping | NICE | 019 §1.2 |  | 30 min |
| D-167 | Each world keeps own clock in EA travel [community] | G-355 | open | 138 | far-sim state machine | NICE | 019 §4.3 |  | rides RG-3 |
| D-168 | native teardown and world load not traced by thread; off-thread decode needs a loader hook taking ready buffers [inferred] | G-361 | open | 139 | shipping | NICE | 022 §7.1, I-022-5 |  | 1-2 h |
| D-169 | routing colour flood 0x66CE10 on appended chunks not measured | G-362 | open | 140 | shipping | NICE | 023 §9.9 |  | 15 min + build |
| D-170 | 128 m cells cut viewer content to 137-308 MB (from docs/019 rates) | G-363 | open | 141 | shipping | NICE | 023 I-023-7, §5 |  | CAW job + game job |
| D-171 | imposter resource bytes in game unmeasured (docs/021 IP-M) | G-364 | open | 142 | shipping | NICE | 025 I-025-3, §1 |  | 15 min + setup |
| D-172 | page index 0.5-2 KB per lot assumed; no in-memory format | G-365 | open | 143 | shipping | NICE | 025 §1 |  | 30 min |
| D-173 | Physics leaves 4x size at 16 km (cost question) | G-375 | open | 144 | shipping | NICE | 019 §2.3 |  | - |
| D-174 | 16.16 fixed-point paint math holds to 32 km | G-376 | open | 145 | shipping | NICE | 018 I-018-6 |  | 30 min |
| D-175 | lag shim cost unknown (park line 15 h) | G-377 | open | 146 | shipping | NICE | 022 §8.5, KC9 |  | 30 min |
| D-176 | road spline, intersection, bridge slots and partition key not read; road chunk dirty path 0xB890C0 [inferred] | G-378 | open | 147 | shipping | NICE | 022 §8.7.8 open #1, §8.8.8 |  | 1 h |
| D-177 | Swarm particle layout (0x720620) not read; parented effects follow [inferred] | G-379 | open | 148 | shipping | NICE | 022 §8.7.8 open #2, I-022-26 |  | 45 min |
| D-178 | which motion-object rows (0x160, +0xD0..+0x11F) are positions; rail track table writer not found, world space [inferred] | G-380 | open | 149 | shipping | NICE | 022 §8.7.8 open #3 |  | 45 min |
| D-179 | scene tree root sizing at load (0x6E4770): rebuild needed or 0 ms; root sized by ini line | G-381 | open | 150 | shipping | NICE | 022 §8.7.8 open #4, §8.8.3 |  | 30 min |
| D-180 | world lot routing tree spans window (footprint rect +0x174 / +0x178 not read) | G-382 | open | 151 | shipping | NICE | 022 §8.7.8 open #5, I-022-16 |  | 30 min |
| D-181 | runtime-method local offsets (mint arg/local arrays) not read: task locals untyped, look-alikes delay | G-383 | open | 152 | shipping | NICE | 022 §8.7.8 open #6, §8.5 |  | 1 h |
| D-182 | offsets inside the rig pose block [inferred] | G-387 | open | 153 | shipping | NICE | 022 §8.2 rig row, V-022-15 |  | 30 min |
| D-183 | native out-of-world marker value not read (skipped by range test [inferred]) | G-388 | open | 154 | shipping | NICE | 022 §8.7.1 |  | 15 min |
| D-184 | footprints with lot count > 1 take re-make 0x8334A0 (few) [inferred] | G-390 | open | 155 | shipping | NICE | 022 §8.7.8 item 4 |  | in RB-2 |
| D-185 | footprint component lock [inferred, s3 45] | G-391 | open | 156 | shipping | NICE | 022 §8.7.3 |  | 20 min |
| D-186 | wall/roof models under the three builders; imposter set = the three models [inferred] | G-392 | open | 157 | shipping | NICE | 022 §8.2 lot detail row, V-022-29 |  | in RB-2 |
| D-187 | EA has no screen fade; modal black UI window swallowing input + UI handlers wait [inferred]; fallback quad in ts3native | G-393 | open | 158 | shipping | NICE | 022 §8.8.2 fade |  | in RB-M |
| D-188 | camera streaming posts queued during slices: churn of one decision [inferred]; physics main ray reader [inferred] | G-394 | open | 159 | shipping | NICE | 022 §8.8.5 |  | in RB-M |
| D-189 | confirm no inexact [0, 8192) window | G-395 | open | 160 | shipping | NICE | 022 Q-D |  | decision |
| D-190 | per-object epoch (no fade): reader census not done (2-4 h), hooks 40-80 h; only if RB-4 shows dip rejected | G-396 | open | 161 | shipping | NICE | 022 §8.8.7 |  | - |
| D-191 | 35-75 MB transient if our loader decodes region terrain [inferred] | G-397 | open | 162 | shipping | NICE | 025 §1, §5 |  | - |
| D-192 | paint tiles / window-slide resources via store | G-398 | open | 163 | shipping | NICE | 025 §11.5 |  | - |
| D-193 | LOD / clip distances not world-size derived: inferred | G-399 | open | 164 | shipping | NICE | 006 row 16 |  | 30 min |
| D-194 | minimap: "no world map texture" inferred (021 map view = 350 m zoom stop) | G-400 | open | 165 | shipping | NICE | 006 row 12, 008 §5 |  | 30 min |
| D-195 | resource caches bound by camera and active lots (360-500 MB) inferred | G-401 | open | 166 | shipping | NICE | 011 row 20 |  | in M2 |
| D-196 | cam+0x6D4/+0x6D8 = zoom-close / reciprocal span [inferred] | G-402 | open | 167 | shipping | NICE | 021 C-021-12, §7 |  | rides job |
| D-197 | LotRenderer+0x0C (update gate) and lot+0x298 (build gate) meaning | G-403 | open | 168 | shipping | NICE | 021 open 1 |  | 30 min |
| D-198 | ClipPlaneMapViewDistances use; map-view pitch source cam+0x7D0; far-clip 4-number mapping inferred | G-404 | open | 169 | shipping | NICE | 021 open 3, §8 |  | 30 min |
| D-199 | Detail mask bit 4 0xAE6110 (caller 0xD59C10) and message 0x519BAB5 | G-405 | open | 170 | shipping | NICE | 021 open 6 |  | 30 min |
| D-200 | Lot at WM+0x170 assumed household's; AllowImpostorUnload true lets model leave when unseen [inferred] | G-406 | open | 171 | shipping | NICE | 021 §1, §5 |  | 20 min |
| D-201 | TTV start values 60/30/10 s and dwell inferred | G-407 | open | 172 | shipping | NICE | 019 §T.2 |  | 30 min |
| D-202 | Bake of docs/012 §4 also produces imposters [inferred] | G-408 | open | 173 | shipping | NICE | 019 §3 |  | rides BK jobs |
| D-203 | camera response in 0x976FC0 after the uncharted hit at 0x978B0D (push, clamp, block) | G-409 | open | 174 | shipping | NICE | 028 §5 Q2, C-028-4 |  | 30-60 min |
| D-204 | +0x4B8 write in 0xAC19F0 (lot init/load) not read | G-410 | open | 175 | shipping | NICE | 028 §5 Q3 |  | 15 min |
| D-205 | lot+0x4B8 written on sim thread, read on main thread as plain float: benign inferred | G-413 | open | 176 | shipping | NICE | 028 §1.2 |  | - |
| D-206 | rig pose pool idle cores (13.05 MiB each); smaller heap cores 16 -> 4 MB effect | G-414 | open | 177 | shipping | NICE | 012 O1c, O1d |  | in M2a |
| D-207 | bridge growth rescan owed (cold share of resource cache) | G-415 | open | 178 | shipping | NICE | 012 O3 |  | 1 job |
| D-208 | No memory-backed EA package without more reading | G-416 | open | 179 | shipping | NICE | 020 §2.1 |  | 30 min |
| D-209 | 86.8 MB save view (s3 docs/215 row 9) owned by a module outside the image | G-417 | open | 180 | shipping | NICE | 018 I-018-1 |  | 1 game job |
| D-210 | Thread stack size at 0xF6F969 (register) not traced | G-418 | open | 181 | shipping | NICE | 018 §1 |  | 15 min |
| D-211 | object list record layout not mapped; plugin cannot read page ids; pagedlots.cpp sends none | G-419 | open | 182 | shipping | NICE | 025 §9.2 gap 2 |  | 30-60 min |
| D-212 | plugin host ~120 lines (PR #158 size unchecked vs estimate) | G-421 | open | 183 | shipping | NICE | 025 §3.2, I-025-5 |  | 10 min |
| D-213 | store removes 1-30 MB (up to ~55 dense) | G-422 | open | 184 | shipping | NICE | 025 I-025-1, §5 |  | 1 job |
| D-214 | key-table remap for object records (0x05ED1226 decode, every index field in the components): needed to cut a layer into regions, show neighb | G-537 | open | 71 | P0/P1 load >2048 | SHIP | 047 §8.3 |  | 3-5 h |
| D-215 | world positions held in components other than the transform (footprints, anchors) are not moved | G-538 | open | 72 | P0/P1 load >2048 | SHIP | 047 §8.3, I-047-8 |  | 1 CAW job |
| D-216 | whether a CAW save of an unedited window keeps heights, tiles, roads and lot shapes equal (else merge sees edits and refuses main and fill p | G-539 | open | 73 | P0/P1 load >2048 | SHIP | 047 §8.3, I-047-7 |  | 1 CAW job |
| D-217 | frozen road pieces at the window edge: no overlap test against new pieces | G-540 | open | 185 | shipping | NICE | 047 §8.3 |  | 30 min |
| D-218 | paint palette remap between regions (reordered or dropped layers refused by window cut and merge) | G-541 | open | 186 | shipping | NICE | 047 §8.3 |  | 1-2 h |
