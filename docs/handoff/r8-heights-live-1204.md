# Handoff: G-693 `r8-heights-live` (2026-12-04)

Live: s3 queue `atlas-knowncases-rerun2-1204`, job `atlas-kc-park-npc` (AtlasPondSet, build 1204f): both whole-cell
slides `RESULT REFUSED r8-heights-live (R-8 terrain tables)` (`rebase-tt.inl` `TtShape`). Jobs without a household
(gridkeys, pond-reentry) pass this gate. G-692 (the pond-node refusal of the other two jobs) is fixed on
`feature/slide-pond-r8-1204` (docs/022 §8.8.50).

## Cause [verified, capstone on the Steam 1.67 copy, link stamp 0x52DEC247]

- Gate: TD+0x08 (height map) non-null, or TD+0x1C != 1. TD+0x1C is 1 after EA's unload (`0xC29BC0` from the unload
  job `0xC62BF0`) and 0 while the map is loaded.
- Live-play loaders: `0xC63840(keep)` posts the reload job `0xC62AC0` (height map + optimizer copy). Callers:
  `0x787040` `World_LoadHeightMapRelatedDataImpl` (managed: Edit Town only), `0xB04B70` in the bulldoze native
  `0xB04AF0` (callers `0x786928` `World_BulldozeLotImpl`, `0x78885C` `World_DeleteHouseboatLotImpl`, `0xD427B5`), and
  `0xC6BD08` in the save / routing-data commit `0xC6BBC0` (loads only with dirty terrain and unloads after).
- Only unload: `0xC638E0` (no-op while keep-loaded `world+0x152`), callers `0x78706F` (managed Buy / blueprint /
  Edit Town exit), `0xACE8BC` (`0xACE4A0`), `0xC6C0A8` (save). The bulldoze posts none: the map stays live until the
  next Buy-mode exit (EA's leak; s3 docs/360 §4 has the same for Build-mode terrain edits).
- [inferred] Which job step loaded it: one of `make_household` (empty-lot move-in through `BinCommon.CreateAndMoveIn`),
  `switch_household`, `make_sim`. A one-line live probe (log TD+0x08 / TD+0x1C after each step, or a breakpoint on
  `0xC63840`) settles it; the fix below does not depend on it.

## Fix options (exact, no refusal; pick by a static read first)

1. **Shift with the tables (preferred by the brief).** In `TtApply` (rebase-tt.inl) rotate the height map rows /
   columns by (dx, dz) samples (map object: `+0x14` / `+0x18` size in samples, stride `0xAA8550`, base `0xF1D820`;
   s3 docs/015 §2) and, when present, the optimizer copy (`0xC883E0` / `0xC88330`, N x N x 4, s3 docs/360). Re-point
   every height-field shape (vtable `0x107690C`, raw sample pointer +0x90, stride +0x94; docs/044 §9.2/§9.6): the
   descriptors' +0x38 and the cells' +0x70 clones, by the same (dx, dz) with the column / row wrap. Add both to
   `TtHash`. Check: the size is (cells x 256 + 1) per side, so the last sample row / column is not part of the
   rotation (decide what the entered strip gets; one-way already needs R-9). Refuse only on `HeightPager=1` holding
   the map (like `r8-paint-paged`), or make the pager rotate its section.
2. **EA's own unload before the gate.** When `world+0x152` (keep-loaded), `world+0x1B4` (edit mode), `world+0x46`
   (terrain dirty) and the owner dirty rect `+0x148..+0x154` are clear, call `World_UnloadHeightMapRelatedDataImpl(0)`
   on the main thread (what Buy exit does), wait for the job, then gate. Height-field shapes still pointing into the
   freed map are EA's use-after-free (docs/044 §9.6): needs `[Terrain] HeightShapeGuard=1` or a re-point first.

Self-check: extend `rebase-tt-check.inl` (the fake TD has `+8` / `+0x1C`): a live map + height-field shapes round-trip
bit-exact, one-way equals the world built at the shifted origin; mutation (skip the +0x90 re-point) must FAIL. Then a
holder-kinds row `height-map` and docs/070. Live rerun: `atlas-kc-park-npc`.
