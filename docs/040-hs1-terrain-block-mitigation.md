# 040. HS-1 mitigation: terrain on-demand blocks at 8192 m (2026-11-26)

Design only, nothing built (the world-check rules of docs/037 §3 are the one build, §7). Follow-up to docs/037 HS-1:
at 8192 m, Edit Town, bulldoze, Build mode terrain edits and a save with dirty terrain load the height map
(134.3 MB) and the terrain optimizer copy (268.5 MB) as single allocations; the water grid build adds a second
height map (134.3 MB). Our largest-free-block budget for an 8192 m world is about 800 MB above the safety line, so
one contiguous 268.5 MB request late in a session is a crash risk.

Method: capstone reads of Steam 1.67 `TS3W.exe` (game-copy copy) this pass, sims3-modernization ("s3") docs/360
(lifetime, readers, free sites), docs/015, Apex Radiance `origin/main` (4.1.2, 2026-11-26) docs read from the local
clone. No Ghidra run (a game chain was running), no game run.

Tags as in docs/037: **[verified]** read in this pass; **[verified NNN]** verified in that doc; **[Apex doc]** from
Apex's own documentation, not re-read in the exe; **[inferred]**; **[open]**.

## 1. Verdict

- **Chosen: A, a size-gated pre-reserve** of the three blocks at ASI start, served through five call-site patches
  (two allocations, three frees), default off, released under address-space pressure. It covers every HS-1 path
  (Edit Town, bulldoze, Build mode edits, dirty save, water grid rebuild) because they all funnel through the same
  two allocation calls (§2). Paired with **D** (s3 docs/360 `[TerrainOpt] UnloadOnLive`, s3-owned) to shorten how
  long the blocks stay committed, and **E** (refuse Edit Town / bulldoze with a notice) as the fallback when the
  reserve was given up under pressure.
- **Not chosen now:** B (chunked optimizer copy) needs the hot readers rewritten because they index the copy as one
  linear array, not through its row table (§2.3); C (optimizer out of process) is a rewrite of the whole chunk mesh
  path plus IPC per chunk build. B stays the escape hatch if T1 shows the reserve cannot be afforded.
- **T1 decides whether any of it is needed:** if the largest free block after an 8192 m strip load stays well above
  537 MB through Edit Town and a bulldoze, A stays off and only D + E ship.

## 2. Hook sites (capstone, this pass)

### 2.1 Allocation and free sites

All are 5-byte `E8 rel32` calls [verified bytes].

| Site | Call | What | Size at 8192 m | Failure handling |
|---|---|---|---|---|
| `0xC8847A` | `0x4E3F90` (EA new, tag `Terrain/Optimizer/VerticesPtr` `0x107AA98`) | optimizer row table, N x 4 | 32 KB | none |
| **`0xC884A5`** | `0x4E3F90` (tag `Terrain/Optimizer/Vertices` `0x107AA7C`) | **optimizer copy, N x N x 4, one block** | **268.5 MB** | **none: `0xC884AA` stores the result as row 0, `0xC884C0` builds row pointers from it, `0xC88330` writes through it** [verified]: a null return is an access violation in the copy |
| **`0xAA86FB`** | `0x4E69D0` (EA allocator `[0x11CB864]`, thiscall, `(size, 0)`) | **height samples, w x h x 2**, in the height map reader `0xAA8640` | **134.3 MB** | null-checked (`0xAA8700`): the reader returns false [verified]; what the callers of `0xC2A290` do then is [open] |
| `0xC87C3F` / `0xC87C47` | `0x4E3F70` (EA delete) | free copy / row table in `0xC87C30` (callers: unload `0xC24190` -> `jmp`, builder teardown `0xC2585E`) | | |
| `0xC88437` / `0xC8843F` | `0x4E3F70` | free copy / row table on resize inside `0xC883E0` (N changed) | | |
| `0xAA87ED` | `0x4E3F70` | free height samples (`[obj+0x38]`) in the height map destructor `0xAA87E0` (vtable `0x1064068`) | | |

- `0xAA8640` has two callers [verified, rel32 scan]: the main loader `0xC2A290` (`0xC2A330`, object at
  `holder+0x08`) and the water grid's private loader `0xC2A370` (`0xC2A3EB`). One patch at `0xAA86FB` therefore
  covers both height maps; the caller's return address tells them apart.
- `0xC883E0` sizes N as the smallest `2^k + 1` that covers the sample count and reallocates only when N changes
  (`0xC88425`) [verified]: 8193 at 8192 m, 16,385 one sample past it (1,074 MB, the docs/037 HS-1 ceiling, now
  refused by the world check, §7).
- Entry paths, all into the two allocation sites above [verified s3 360, callers re-checked]: the load job poster
  `0xC63840` called from `0x78704F` (`World_LoadHeightMapRelatedDataImpl`, Edit Town entry), `0xB04B70` (bulldoze;
  a call site, not a function start) and `0xC6BD08` (save with dirty terrain); Build mode `0xC6D61B` (height map
  only) then the live-mode gate `0xC84C04` (copy); water grid build `0x6729D0` -> `0xC2A370` at `0x672B19`.

### 2.2 The EA allocator path the big blocks take

- `0x4E3F90` forwards to `0x4E69D0` on the allocator at `[0x11CB864]`; `0x4E5E40` sends requests of
  `[allocator+0x494]` bytes and up (128 KB [Apex doc]) to the large-block path `0x4E50F0`, which tests the
  top-down flag `[+0x498]` (`0x4E5111`) and calls `VirtualAlloc` at `0x4E512A` [verified]. Each 268.5 / 134.3 MB
  block is one `VirtualAlloc` region, released with `MEM_RELEASE` at `0x4E5306` [Apex doc].
- On a failed request the allocator calls an out-of-memory callback at `[allocator+0x4B0]` with a retry count
  (`0x4E6259..0x4E626C`) before giving up [verified call, retry semantics inferred]; it cannot create a contiguous
  range that does not exist.

### 2.3 Readers of the copy treat it as one linear array

The row table exists, but the hot readers ignore it and index row 0 linearly with `z * N + x` [verified]:

| Reader | Access |
|---|---|
| `0xC88590` triangle recursion (error word) | `[[opt] + idx*4 + 2]` at `0xC885BD`; indices from `0xC888F0`, which multiplies by N (`0xC88936`, `0xC88955`) |
| `0xC88690` vertex heights | `[[opt] + idx*4]` at `0xC8880A` |
| `0xC87C60` error pass | clear loop over N x N from row 0 (`0xC87C90..0xC87C9E`); the rest walks rows through the row table |
| `0xC88330` copy | row = row 0 + N x z x 4 (`0xC88344..0xC8834E`), tail rows the same (`0xC8838C..0xC883B7`) |
| `0xC26810`, `0xC88AB0` / `0xC88B30`, `0xC24330` / `0xC24260` | not re-read |

So a split copy (B) is not a row-table swap: every linear reader needs `idx -> (chunk, offset)`, including the
recursive one on the chunk-build hot path.

## 3. What Apex already does with big blocks (4.1.2)

From Apex `origin/main` docs (`docs/features/performance/fast-memory.md`, `room-to-save.md`, `memory-budget.md`,
`memory-analysis.md`, `docs/engine/native-allocation-and-script-memory.md`) [Apex doc]:

- **Fast memory:** the allocator's five `VirtualAlloc` calls go through Apex stubs (retry after draining queued
  releases); big-block release is queued to a helper thread; **top-down large blocks** (`[+0x498] = 1`);
  `big_block_reuse` keeps released large blocks of 64 KB to 16 MB reserved (128 MB cap, 256 blocks), so it never
  holds a 134 / 268 MB block.
- **Room to save (MemoryGuard):** a 128 MB `MEM_RESERVE` top-down block from start, handed back right before every
  world save (hook on `0xAAC320`) and when the largest free block falls under 160 MB; resource caches shrink under
  320 MB; the reserve is retaken at 640 MB free plus 30 s. Watcher every 4 s.
- **Memory analysis / budget:** largest free block below and above 2 GiB, allocation-failure counters at the five
  allocator call sites.
- **Nothing in Apex touches our sites:** `git grep` of `origin/main` for `0xC883E0`, `0xC884xx`, `0xC87C3x`,
  `0xAA86xx`, `0xAA87xx`, `0xC2A370`, `0xC63840` finds none; `0xC2A290` appears only in its terrain doc as a
  WorldManager callee. s3 hook-site list: none of these sites either (s3 docs/360 §6, docs/015).
- **Consequence:** Apex makes a failed big request less likely (top-down placement keeps the low range less
  fragmented, its reserve comes back at save) but cannot guarantee a 268.5 MB run; its 128 MB reserve is too small
  to serve one, and it is only returned on the save path, not for Edit Town or bulldoze.

## 4. Mitigations, ranked by cost and safety

| Rank | Option | Covers | Cost (wall clock) | Safety | Confidence it works | Verdict |
|---|---|---|---|---|---|---|
| 1 | **A. Pre-reserve at start** (§5) | all HS-1 paths incl. water rebuild | build 45-60 min + 2 game jobs | high: five call patches, our free only for our pointer; known cost = held address space | **high** for the allocation (all paths meet at two verified sites); **medium** for side effects (other frees of these pointers not excluded by a whole-exe scan, mitigated by the fake header, §5.3) | **chosen**, default off, gated on world size |
| 2 | **D. Unload sooner** (s3 docs/360 §6 `[TerrainOpt] UnloadOnLive`) | time the blocks stay committed after Build mode | 30-45 min + probe job (s3) | medium-high (calls the game's own unload); O1 use-after-free question open | **medium**: does nothing for the peak request | **pair with A**; s3 owns it |
| 3 | **E. Guarded refusal** (§6) | Edit Town entry, bulldoze | 1-2 h | high for those two (refuse before anything loads) | **medium**: cannot cover a dirty save or the water rebuild | **fallback** when A's reserve is released or off |
| 4 | **B. Split the copy** | the 268.5 MB block only (height map stays 134.3 MB unless the docs/015 height tiles, ~12 sites, follow) | 3-5 h + an exactness harness (triangle lists equal to vanilla per chunk) | medium: re-implements `0xC88590` / `0xC88690` / the copy / the clear loop; three readers unread | **medium-low** today | escape hatch if T1 shows A unaffordable |
| 5 | **C. Optimizer out of process** (64-bit host, like the region store) | the copy, and the height map if the mesh build moves too | 1-2 days | low-medium: chunk mesh build per chunk becomes IPC on the main thread, or the whole kd-tree mesh path moves | **low** | not now |

Not separately listed: "free or shrink the height map copy right after use" is D for the free (the readers have
no null check, so freeing the copy alone is not safe, s3 docs/360 §1); shrinking the 4-byte slots to 2 bytes (error
word only, heights read from the height map) needs the same reader rewrite as B.

## 5. Design A: `[World8192] TerrainReserve` (not built)

### 5.1 Switches (atlas.ini)

| Key | Default | Meaning |
|---|---|---|
| `TerrainReserve` | 0 | 1 = reserve the slots at ASI start and serve the HS-1 blocks from them |
| `TerrainReserveSamples` | 8193 | N per side the slots are sized for (8193 = 8192 m) |
| `TerrainReserveWater` | 1 | also reserve slot W for the water grid's second height map |
| `TerrainReserveMinWorld` | 8192 | after world load, release all slots when the world is smaller than this (EA's path is fine at 4096 m: 67 + 34 MB) |

No Sim state is touched: the household rules do not apply.

### 5.2 Slots

At ASI start, before the world load grows the heaps, three `MEM_RESERVE` regions, `MEM_TOP_DOWN`, `PAGE_NOACCESS`:
O = N x N x 4 + 64 KB (268.6 MB), H = N x N x 2 + 64 KB (134.3 MB), W = H. Nothing is committed until used. After
the world bounds are read (Atlas already reads them for [World8192]), slots are released when the world is smaller
than `TerrainReserveMinWorld`.

### 5.3 Patches

| Site | Original | Ours |
|---|---|---|
| `0xC884A5` | `call 0x4E3F90` (cdecl: size, tag, 0, 0, 0, 0) | `call OptAlloc`: slot O free and size fits -> commit `size + 16` at O, write a fake EA large-block header `{0, (size + 8) \| 2}` at `p - 8` with p = O + 16, return p; else call `0x4E3F90` with the same arguments |
| `0xAA86FB` | `call 0x4E69D0` (thiscall, ecx allocator, `(size, 0)`, callee pops 8) | `call HmAlloc` (fastcall shape, pops 8): return address in `0xC2A370`'s range -> slot W, else slot H; same commit and header; else the original |
| `0xC87C3F`, `0xC88437`, `0xAA87ED` | `call 0x4E3F70` (cdecl: p) | `call SlotFree`: p is a slot's p -> `VirtualFree(slot, 0, MEM_DECOMMIT)`, mark free; else call `0x4E3F70` |

- The row-table calls (`0xC8847A`, `0xC87C47`, `0xC8843F`) stay EA's: 32 KB.
- **Fake header why:** if any EA path we did not find frees a slot pointer, EA's large-block free reads the header,
  calls `VirtualFree(p - 8, 0, MEM_RELEASE)`, which fails because `p - 8` is not a region base, and its result is
  ignored at `0x4E5306` [Apex doc; header format `{0, size | 2}` from Apex's allocator doc]: a lost slot, not a
  crash. Our counter `slotLost` (busy slot with no `SlotFree` at world unload) reports it [inferred mechanism;
  the fake-header path is a self-test item, not a game test].
- Bytes written once at start with the expected `E8 rel32` checked first; any mismatch leaves the feature off and
  logs it (EA 1.69 has no addresses yet: off there).

### 5.4 Pressure release and coordination with Apex

- Watch the largest free block outside our slots every 4 s (the Apex cadence). When it falls under 160 MB (Apex's
  reserve line) and a slot is idle, release that slot (W first, then H, then O) and log it. Apex hands its own
  128 MB back at the same line; ours goes second, so both do not fire at once on the same scan [inferred order:
  Apex's watcher runs on its own thread; we only release when our scan still sees the low value].
- Retake a released slot when a free run of its size plus 512 MB exists for 30 s (Apex's retake rule).
- With a slot released, its block goes to EA's path again and E guards Edit Town / bulldoze.
- Proposal for Apex after T1 proof (Apex owns engine memory; s3 compat policy: theirs better = we stand down): fold the slots into Room to
  save as named "big-block slots" with its watcher, so one owner manages all reserves.

### 5.5 Leak and reset rules

- Counters: `slotHits` per slot, `slotFallbacks` (busy / too small / released), `slotFrees`, `slotLost`,
  `pressureReleases`, `retakes`; one log line at world load, world unload and every pressure action.
- World unload: a busy slot is logged as lost and kept committed (never freed under a live pointer); quit to menu
  then resets the counters.

### 5.6 Cost of A

- Address space held for the whole session: 537 MB with W, 403 MB without, out of the ~800 MB budget above the
  safety line (docs/037). That space is not used by anything else even when no terrain edit ever happens; this is
  the price T1 must justify.
- Commit charge only while a slot is in use (same as EA's own path). Commit and decommit of 268 MB costs page-zeroing
  time like EA's `VirtualAlloc` path [inferred equal].

## 6. Design E: refusal with a notice (fallback, not built)

- Managed (Atlas mod): before `EditTownModel` loads the height data (`EditTownModel.cs:719`, the Edit Town entry)
  and before the bulldoze tool's `BulldozeLot`, ask a native export for the largest free block and the need
  (H + O + W for the world's N, minus served slots). Too small -> do not enter / do not bulldoze, show a notice
  ("Not enough free memory for terrain editing in a world this large; save and restart the game").
- Native-side refusal at `0xC63840` is rejected: its callers continue as if the data were loaded, and the save path
  `0xC6BD08` would skip the terrain commit (data-loss risk). Dirty save and the water rebuild stay uncovered by E.

## 7. World-check rules (built)

Branch `feature/w8192-world-rules-1126` (from Atlas main `7c27eee`), `tools/world-empty.ts` `engineRules()`, run by
`check` in every mode: HS-1 at most 8193 height samples per side; HS-2 no waypoint in routing chunk 65,535; HS-7
square routing graph; HS-6 terrain top and paint header max height below the scene quadtree Y extent (512, or
`--scene-y`). Self-check: 12 new cases, each rule removed in turn fails it; `AtlasStrip_8192.world` passes (terrain
top 16.3 m, paint header max height 100 m).

## 8. Measurement plan (T1 expanded)

Baseline: Apex + bridge (Bin state `apex`), s3 current build with `[MemDiag]` on (the `diag: mem` line: largest free
block), atlas.asi with the docs/026 strip-world switches (job base `atlas-8192-load-strip-8192`), the Atlas
`p1 mem` line (private committed, free, largest free run) at each mark. One job at a time; smoke first.

| Job | Steps | Records | Pass / decision |
|---|---|---|---|
| T1a baseline (A off) | load `AtlasStrip_8192`, 60 s settle; ts3agent `et_lot_cycle` with `cycles: 1` (enters Edit Town through `GameStates.TransitionToEditTown`, places a library lot on an empty plot, `EditTownModel.BulldozeLot`, marks `et-full` / `et-empty`); back to live; save | largest free block after load, in Edit Town, after the place, after the bulldoze, after the save; the read-only s3 docs/360 O2 probe line (`holder+0x08`, `+0x1C`, `+0x1D`, optimizer row table, `world+0x152`, `world+0x46`) at each mark; T5 texture sizes and T6 `[WaterGrid] Prof` ride along | no crash; largest free block >= 403 MB before Edit Town and >= 537 MB before the bulldoze (water rebuild). Margin above Apex's 320 MB line after the blocks land decides A |
| T1b stress (A off) | as T1a after the s3 memory-stress tool has pushed the largest free block to ~300 MB, stop at the first failure | the faulting site (`0xC88330` expected for the copy, false return at `0xAA8700` for the height map) | confirms I-037-2 and the failure mode E must prevent |
| T1c A on (after the build) | as T1a and T1b with `TerrainReserve=1` | `slotHits`, `slotFallbacks`, `slotLost`, largest free block after load (expected ~537 MB lower than T1a) | no crash in T1b's setup; `slotLost` 0; counters reset on quit |

T1a and T1b are written as sims3-modernization queue `atlas-hs1-terrain-1126` (branch
`feature/atlas-hs1-measure-1126`, dry-run only): repros `atlas-hs1-t1a-strip-8192` and `atlas-hs1-t1b-squeeze-8192`,
the O2 probe line through repro.ts `reads` (pointer chains from the world manager `[0x11ECBC4]`, verified as the
`ecx` of `0x787040`), the squeeze through a test-only ts3probe `squeeze?targetMB=` (MEM_RESERVE only), rungs 300 /
270 / 240 MB.

The strip world has no road and no Sim (docs/026 §9.4), so a plot for `et_lot_cycle` must exist; if it has no empty
plot, the bulldoze step uses one of its two lots. Effort: 3 jobs of ~10-15 min plus the A build.

## 9. Claims

| ID | Claim | Based on | Tag |
|---|---|---|---|
| V-040-1 | The optimizer copy is allocated at `0xC884A5` with no null check; the row pointers and `0xC88330` write through the result | `0xC88457..0xC884E6`, `0xC88330..0xC883CD` | verified |
| V-040-2 | Both height maps (main and water) get their samples from one call, `0xAA86FB`, which is null-checked; they are freed at `0xAA87ED` | `0xAA86E4..0xAA8712`, `0xAA87E0..0xAA87ED`, callers `0xC2A330`, `0xC2A3EB` | verified |
| V-040-3 | The copy is freed only at `0xC87C3F` and `0xC88437` among the functions that own it | `0xC87C30`, `0xC883E0` | verified (local); whole-exe free scan not done |
| V-040-4 | `0xC88590`, `0xC88690`, the `0xC87C60` clear loop and `0xC88330` index the copy linearly from row 0 | sites in §2.3 | verified |
| V-040-5 | Requests from the 128 KB threshold go to `0x4E50F0`, which tests `[+0x498]` and calls `VirtualAlloc` at `0x4E512A` | `0x4E619D..0x4E61BA`, `0x4E5111..0x4E512A` | verified |
| I-040-1 | A failed optimizer allocation crashes in `0xC88330` (null row 0) | V-040-1; the allocator's OOM callback not followed | inferred, T1b |
| I-040-2 | An EA free of a slot pointer with the fake header is a lost slot, not a crash | Apex doc of the large-block free | inferred, self-test |
| I-040-3 | Apex's 128 MB reserve and its top-down flag cannot provide a 268.5 MB run on demand | Apex docs (sizes, save-only hand-back) | inferred |
