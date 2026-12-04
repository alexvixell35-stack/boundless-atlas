# Handoff: no long black screen, clouds until ready (2026-12-04)

Branch `feature/lazy-slide-fog-1204`. Design: docs/022 §8.8.29 (items 1-5). Context limit reached after items 1-2.

## Done (built, offline self-checks only, no game run)
- `[Rebase] RdRegistry` (default 0): background census (4 ms slices, every 300 s) records hit root types and depth;
  the slide walks only those roots (plus root types the census never saw) and their statics; `=2` compares with the full
  walk (`Rd registry check: equal|DIFF`). `RebaseWalk.HitRoots/HitDepth/RootTypes/RegistryRoots/RegistryStatics/Diff`.
- `[Rebase] BlackLayerSkipMs` (default 0) and the `Rd cost:` line (in-window ms, black-layer ms, registry size, census
  age, pending at commit 0). Native: two ini reads, `Window(10)` / `Window(11)` read-back, startup line
  `RdRegistry=%d BlackLayerSkipMs=%d`.
- Self-check rebasewalk 40 checks PASS; icall-guard PASS.

## Next, in order
1. **Storage model build:** a shared tile helper (tile id = floor(world pos / 2048) of the set, local = pos - origin);
   P1 `<page>.shift` -> tile id + local (keep reading old `.shift` files); any new store writes tile-local.
2. **No black on the normal path** (Rodney 12-04): black layer only as the HoldMain fallback; report any frame where
   in-view content cannot move with the S commit.
3. **Progressive fog per tile** (docs/022 §8.8.29 item 5: general fog -> terrain ready with per-lot clouds -> lot ready; reuse PR #5 pixels / progressive fill and EdgeClouds; per-stage ms on `cost:`). **Clouds on not-ready tiles** through `Rings.CloudsUpdate` (Rings.cs ~373): entered strip while R-9 builds, pending
   outside rows, tiles loading from tile-local storage; self-check fog set == not-ready set.
4. **Crossing gate + prefetch:** hold routes into a not-ready tile at its edge (walk, drive, autonomy, travel); household
   > 10 s = top priority + log; hold count / hold ms on the `cost:` line; prefetch by camera / household distance.
5. **R-9 strip build in the background** under a cloud, timed.
6. **LazyOutside:** only if the census counts I-022-108 hits on the 4096 set (RUN FIRST step in the s3 queue).

## Builds
game-copy `lazyslide-1204` (boundless-atlas main checkout): atlas.asi, atlas.package, atlas.ini; hashes in the PR.
