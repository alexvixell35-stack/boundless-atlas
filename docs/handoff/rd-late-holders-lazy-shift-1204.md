# Handoff: Rd late holders, lazy shift, tick-cost signal (2026-12-04)

Brief: close the gaps of `[Rebase] RdDelta` (docs/022 §8.8.39). Slide-work rule: no stopgaps, fix the real case.
Done in this lane: gap 4 (PR #55, docs/022 §8.8.42). Open: gaps 1-3 below, in this order (2 builds on 1's dirty set).

## Done
- **Gap 4, Rd tick on round trips** (PR #55, merge 6b0f02f): with RdDelta=1 a round trip / identity run runs census,
  catch-up, `Delta(-1)`, native `Run`, then `RebaseWalk.RoundTrip` (+d and back, bit for bit) in the same tick; same
  `Rd tick` text (`RdTickLine`). Self-check rebasewalk 79 PASS, atlas.asi self-check 912 PASS. Build (main 6b0f02f):
  s3 `game-copy/atlas-rdlate-rt-1204/atlas.asi` 9e2d52c1a7c80bd12e5b6e72456e95fbd663e6a15894ea44aa0447875c199654,
  `game-copy/mod-sets/atlas-rdlate-rt-1204/atlas.package` 5843e87e7cb189b52f88d69a490415dc552ac1e1f366b988b65f0f636a5aa8f8.
  s3 queue `atlas-slide-bounds-1204` (branch `bugfix/atlas-slide-bounds-queue-1204`) edited in place before its chain
  started: both jobs on this build, SV job requires the `Rd tick` line and `pass Rd tick (round trip): ... mismatches 0`
  twice (identity runs; binade-refused round trips log no tick line). Dry run 0 WARN.

## Gap 1: late holders (exact) - design, not built
Problem [verified in code]: Delta walks only roots new since the census and re-reads recorded holders. Missed: (a) a new
object attached under an already visited object (field set, collection add, array store); (b) a Vector3 field of a
visited object that was out of the window, tag-unset or zero-unset at its visit and is a shift hit now; (c) a static
field re-pointed after the census. Managed write hooks cannot be complete: s3 docs/290 §7 (write barrier census) found
no hook point for 154 runtime memcpy sites, 296 binder bodies and the handle table, so s3 keeps **write watch** as the
remembered set. Use the same.

Facts [verified in s3 docs]: Mono's Boehm heap sections are allocated with MEM_WRITE_WATCH (`0xD70908`, `0xD9AB01`,
s3 docs/270 §15); TS3W reads them only through `GC_gww_read_dirty 0xE4EFB0` (GetWriteWatch at `0xE4F00A`, with
WRITE_WATCH_FLAG_RESET) for its incremental finish (docs/290); Apex keeps MEM_WRITE_WATCH (docs/290 §14). Boehm 6.6
blocks are HBLKSIZE 4096, page aligned: an object <= 2048 bytes lies in one page, a larger one starts a block [inferred
from Boehm 6.6 defaults: check GC_size / HBLKSIZE in the exe].

Design (`[Rebase] RdDirty`, default 0, needs RdDelta=1):
1. Native, atlas.asi: hook GetWriteWatch (IAT of TS3W.exe by name, both editions; ts3native's generational GC calls it
   from its own module: check `native/ts3native` gcgen for its call and chain there too, or detour the kernel32 export).
   Never reset ourselves. While a census is armed, every page any caller's reset read returns goes into our dirty bitmap
   (1 bit per 4 KB page, 128 KB for 4 GB). At the tick, one non-reset GetWriteWatch per write-watch region adds the
   pages dirtied since the last reset. Union = every page written since the census started (superset: harmless).
   Region list: the bases the hooked GC calls pass (it walks every heap section each cycle) plus a VirtualQuery pass at
   arm time; a section created after the last GC is found by re-running VirtualQuery over new private regions at the tick
   (measure; GetWriteWatch fails with ERROR_INVALID_PARAMETER on non-watch regions).
2. Managed: the census stores, per visited object, its page span from a new internal call `RebaseNative.ObjPage(object)`
   (MonoObject* >> 12, plus pages for an array from Length and an upper bound of the element size; class instances over
   2 KB counted by an upper bound of their fields). Index page -> visited objects (Dictionary<int, List<object>>).
   Statics: the census records each static type's storage page (`RebaseNative.StaticPage(Type)`: vtable->data; Mono
   1.2.3.1 offsets from s3 docs/130) the same way.
3. Tick (`Delta`, after the new-root pass): dirty pages -> visited objects on them -> **re-visit** each (fields, array
   elements, boxed values; push unseen references: the normal walk from there, so new subgraphs are walked) and re-read
   their direct hits (new hits recorded, Refresh rules apply). Dirty static pages -> re-read that type's statics.
   Cost bound: dirty pages since the census x objects per page; log `Rd dirty: pages P, objects O, new holders H, ms`.
   If the dirty set is too big for the tick budget, run catch-up dirty passes in slices first (reset our bitmap view by
   snapshotting a generation: pages cleared after each catch-up pass are those re-visited), so the tick sees only pages
   written since the last catch-up.
4. Self-check (offline, rebasewalk): a fake page oracle (`DirtyPages` delegate) replaces native: attach a holder after the
   census under a visited object (field set, List.Add, array store, out-of-window -> in-window, tag set, static re-point);
   the tick records it and Apply shifts it; RecordedKeys equal a fresh full walk with no extras except gone roots. Native
   self-check: GetWriteWatch hook on a VirtualAlloc(MEM_WRITE_WATCH) block with a fake reset caller between writes.
Household: unchanged rules (a household holder in the dropped column refuses; parked flags as today).

## Gap 2: lazy shift by visibility and distance - design, not built
Split the recorded holders at the tick: **now** = holders reachable from active-use roots (household / selected /
unknown-scope Sims and everything their interaction queue, current interaction, route and posture reach; objects in view
from the cull list the SplitRender path already reads; objects within R m of a household Sim; statics, UI, camera
objects: always now). **Later** = far, idle holders, kept with their root. Rule that makes later safe: a later holder is
behind the crossing gate (`[Rings] CrossGate`, PagedLots `Refusal` / `BuildScope` swaps) exactly like a clouded lot:
its root's lot or tile is gated (no autonomy, routing, travel into it) until its holders are shifted. The pending set is
shifted in the slack (nearest first), and on demand: any gate swap that would let the sim touch a gated root shifts that
root's holders first, then lets the call through. The dirty set of gap 1 is the proof: a later holder whose page is
written before it is shifted is shifted at once (the writer read a position of the old frame: refuse/rollback rule as
today). Cost line adds `now N, later L, pending at commit P` (today `pending at commit 0`).
Self-check: no read path reaches a pending holder (every gate swap entry with a pending root shifts it first; a fake
reader through the swap sees the shifted value), and shift-now + lazy-later equals the atomic shift bit for bit.

## Gap 3: real tick-cost signal - finding, not wired
s3 has no exported per-tick cost or idle value [verified: exports in native/ts3native/*.cpp: ts3native_hitchsum,
ts3native_hitchattr, counters; none per frame]. Measured (s3 docs/160 m1122): the sim thread is busy 949-984 ms/s
unpaused, no idle: the frame limiter (`IdleSimulationCycle 0x7694B0`, called at `0xD81FDE`; EA SleepEx 20 ms wrapper
or S3SS Precise) rarely sleeps. So the fixed 33 ms target has no basis: on a loaded world every walked ms is a sim ms.
The real signal is the limiter's idle time per iteration, measurable at ts3native's post-pump callback
(`SimPumpAdd`, simloop.cpp:60-87, runs right before the limiter) plus the loop-back hook (`SlpThunk`, 0xD81FF6).
Next: an s3 ts3native lane exports `ts3native_simframe` {version, frames, lastIterUs, lastIdleUs, ewmaIterUs} written
there; Atlas native reads it by GetProcAddress (Atlas requires Modernization; missing export = keep 33 ms and log it),
and the census slice = clamp(lastIdleUs, 0, cap) with a floor of one object; with no idle, the census time is the
cost (log ms/s spent). Rodney decision: accept ~N ms/s of sim time for the census on busy worlds, or walk only in idle.
