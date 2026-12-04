# 036. Born-paged region loads: skip far lots at load, page them in later (2026-11-26)

Question (Rodney, 2026-11-26): when a region world loads, can far lots start out paged instead of EA creating every
lot and object and Atlas paging them out afterwards? docs/033 puts lot and object instantiation at about 26% (~10 s)
of a 36-43 s region switch.

**History.** The first pass of this doc (commit `e96a47a`, as docs/035) kept the no-mod rule "a save loaded without
Atlas is complete" and stopped at the kill criterion: travel saves cannot be refused, so a skipped lot could reach a
save empty. **Rodney reopened it the same day with a relaxed rule ("Relax for all saves"):** any save, the main
world's included, may hold skipped far lots empty, with their contents kept outside the save; a save loaded without
Atlas shows those lots empty. Household, active and near-household lots are still never skipped (unknown counts as
household), and no Atlas data goes inside `.sims3`. This version is the design and build under that rule.

Read for this doc: docs/012 §4 (O7), 013, 016, 020, 022 (regions), 023 (Loader A, §9.10), 027 (rule 6), 029 (save
guard), 031 §11 (SaveBracket v2), 033 (switch phases), 038 §5 (hard stops for born-paged lots); `native/atlas/
pagedlots.cpp`, `loadera.inl`, `mods/atlas/src/PagedLots.cs`, `SaveBracket.cs` on main (0.3.6; the build is rebased on 0.3.9). Disassembly:
capstone 5.0.7 on `sims-3-modernization/game-copy/bin/TS3W.exe` (Steam 1.67, link stamp `0x52DEC247`, image size
`0xE5A000`); xrefs by a rel32 and immediate scan of the same image. Managed: decompiled ScriptCore and gameplay
assemblies in `game-copy/decompiled/` (local only). EA app 1.69 is not checked. Apex PR #159 (save companions) read
on GitHub as data.

Tags: **[verified]** = read in the disassembly or decompiled code in this pass; **[verified NNN]** = from that doc,
not re-checked; **[inferred]** = reasoning or estimate, not checked; **[built]** = in the code of this branch, not
run in a game.

## 0. Verdict

**Built behind `[PagedLots] BornPaged=0` (default off), self-checks pass, not run in a game; the s3 queue
`atlas-born-paged-1126` is written and dry-run checked.**

1. **The skip is one pointer swap and is safe only for per-lot loads** (§1): lot vtable `+0x24` slot `0x0106528C`.
   A load from a `.world` file (new game, first visit of a region) has per-lot script state and can skip a lot. A
   load from a save cannot (§2): EA reads the whole world-level script stream eagerly.
2. **Under the relaxed rule save loads do not need to skip.** A lot that stays empty is saved empty; the next load
   from that save loads an empty lot at no cost, and the lot's contents come from the **world file**, which never
   changes while the game runs (§3). So the gain is no longer a deferral: every load of every save pays nothing for
   a lot that nobody went near, until someone does (§5).
3. **The page of a born lot is EA's world file**, not a P1 page: it is the exact source EA was about to read, it is
   valid for every game made from that world, and it needs no Atlas page file. Per save Atlas keeps only a small
   manifest (which lots are still empty, the world file's size and time) next to P1's pages (§6).
4. **The skip list is narrow by design**: community lots only, no household, not a purchasable venue type, P1's
   `Refusal`, and none of the docs/038 §5 pins (§4, §7). Residential lots are never skipped, so story progression,
   NPC residents and real estate never see an empty home.
5. **Open, for the queue to answer:** P1's page-in has never run in a game (docs/020); a deferred per-lot load
   without the world-start events equals EA's load (I-036-2, checked by the census and lot worth of `born in all` against the off arm, T9); the world
   file's package vtable is `0xFB2600` (logged at runtime); how many lots survive the pins (T8; a 2048 m region
   with default rings has few D0 lots anyway).

## 1. Where EA's load can skip a lot (Steam 1.67)

The chain from the world load down to one lot's objects [verified, capstone and xref scan]:

| Step | Address | What | Tag |
|---|---|---|---|
| World load, lots | `LoadLots 0xC678D0` (`ret 0xC`; only caller `0xC6D264`) | builds the I/O set (`0x936EB0`), reader (`0x7D3C30`), loops lots, calls each through its vtable | [verified] |
| Per lot, shell | lot vtable `+0x18` `0xACF9D0` -> `Lot_Load 0xACF520` (only call `0xACF9DF`; slot at `0x01065280`) | lot record, renderer ref `0xACF85B` -> `Lot_CreateRenderer 0xAB4A20`; stores the lot's stream context into `lot+0x3A8` (`0x7D7780` at `0xACF8C1`); then, when `lot+0x74` is set, `Lot_FinishLoad` | [verified] |
| Finish | `Lot_FinishLoad 0xACF170` (`ret 0x10`; only call `0xACF8D8`) | takes `lot+0xD0` (critical section), copies the stream context from `lot+0x3A8` (`0x7D7720`), loads two resource key tables (`0x7D71C0`, groups 0 and `0xF0B54D`), then `Lot_LoadObjectLayer` with the `0xF0B54D` table (`0xACF28C`) | [verified] |
| Object layer | `Lot_LoadObjectLayer 0xACE0D0` (`ret 8`; only call `0xACF293`) | no-op when `lot+0x2D0` exists; else copies the stream context from `lot+0x3A8`, stops when its package is null, creates the layer (`0xAC15D0`, 0x58 bytes) and stores it in `lot+0x2D0` **before** the object call; layer record `0xACDCE0` (type `0xB125533A`); closes the open resource (`0x7D7840`); then `call [vtable+0x24]` at `0xACE19F`; on success the transform fix-up `0xAB5130` (when the flag stays set), names `0xC71740`, scene add `0xAC1130`, `0xB22B00` | [verified] |
| Objects | lot vtable `+0x24` `0xC70320` (`ret 0x10`), slot address **`0x0106528C`** in vtable `0x1065268` | creates, binds and (per-lot mode) begins and drains the script state itself (docs/016 §1) | [verified]; [verified 016] for the inside |

Two more vtables hold `0xC70320` at `+0x24`: `0x10641B0` (references `0xAA937F`, `0xAA9507`) and `0x1079D68`
(`0xC719AF`, `0xC71F38`). Their classes are not identified; a swap of the plain-lot slot leaves them alone, so such
lots would simply never be skipped [verified addresses, inferred classes].

**Skip point:** swap the slot at `0x0106528C` (expected value `0x00C70320`) for a thunk with the same convention
(`__thiscall(lot, streamCtx, table, set, byte* flag)`, callee pops 0x10). When the lot is to be skipped, the thunk
returns 1 and clears `*flag`; `Lot_LoadObjectLayer` then names and scene-adds an empty layer. The thunk can tell
the load mode exactly: the script context in the set (vtable `0x1043F8C`) has `+0x42` = 1 only when slot `+4`
`0x9501F0` was given a world-level stream (`setne` at `0x9501FD`, and it begins that stream at `0x950229`)
[verified]. In a world load `WM+0x41` (world loaded) is still 0 (docs/020 §2 [verified 020]), which keeps the thunk
from touching P1's and loader A's own page-in calls through the same slot.

**What a skipped lot keeps** (all made in `Lot_Load` / `Lot_FinishLoad` outside the skipped call, so present):

| Item | Present? | Tag |
|---|---|---|
| Lot record, id `lot+0x48`, bounds, lot list entry (`WM+0x9C..+0xA0`), so every script lot list stays valid | yes, `Lot_Load` | [verified structure], [inferred] field set |
| Renderer, stored imposter | yes, `Lot_CreateRenderer` and the lot record; an imposter rebuild of the empty lot must be held (rings `AtlasPagedLot`, docs/029) | [verified] call, [inferred] rebuild trigger |
| Object layer `lot+0x2D0` | yes, empty | [verified] |
| Stream context `lot+0x3A8` (package the lot came from) | yes; the deferred load can copy it as `Lot_LoadObjectLayer` does (`0x7D7720`, no AddRef, dtor `0x7D7760`) | [verified] copy; [inferred] the package stays alive while the world is loaded |
| Routing: footprints and portals of the lot's objects | **no**: they register per object at creation (docs/023 §9.8.3) | [verified 023] |
| Lot-level routing (lot quadtree, terrain) | yes, built by the world, not per object | [inferred] |

So the skip has to come with page-in before any Sim plans a route to or through the lot (docs/012 prefetch), and
P1's refusal rules decide when (the script half's `Refusal` and `HurryReason`).

**The page for a skipped lot is EA's own source, not a P1 page.** A P1 page is bound to one game: `In()` refuses a
page whose game guid or world differs, and its tokens resolve Sims, descriptions and households by id
(`pagedlots.cpp` `In`, docs/020 §4) [verified]. The only loads the skip is safe for (per-lot mode: a new game or a
first visit) cannot have a page of the same game: a new game has a new guid, and a first visit has no earlier visit.
Tool-made pages would need ids that are stable across new games, which is not known. The exact source is the one EA
was about to read: the package in `lot+0x3A8`, with the `0xF0B54D` key table of the lot id. Page-in = P1's `In`
with that stream context instead of a page file (same set, same reader, same `+0x24` call, then names and scene
add), plus `0xAB5130` when the flag stays set, which P1 leaves out [inferred to work; P1 has never run].

## 2. Why save loads cannot skip (world-level script stream)

In a save the script state of all lots is one stream, resource `0x06B981ED` instance 1 of the save package (docs/013,
docs/016 §1 [verified 016]). At load:

- `LoadSaveManager.BeginLoadObjects` builds a `PersistReader` and calls `Load`, which reads the class table, the
  object table and then `ReadObjects()` over **every** record in one call [verified, decompiled `PersistReader.Load`].
- `BindLoadedObject(proxy, index)` only attaches an already built record to a native proxy [verified].
- `EndLoadObjects` runs `ExecutePostLoads()`: `PersistPostLoad()` (about 38 gameplay classes implement
  `IPersistPostLoad`) and `RenamePostLoad()` on **every** record, exceptions swallowed [verified].

So with the native objects of a lot skipped, every managed object of that lot is still built, never bound, runs
its post-load (which may register itself somewhere), and stays referenced by whatever held it (docs/013 §5: Sims,
world-layer spawners, descriptions, other lots). A later page-in makes a second copy. Skipping needs those records
removed from the stream before `BeginLoadObjects`, with every index in the stream renumbered: a transcoder (§10).


## 3. The save under the relaxed rule

EA saves a lot with lot vtable `+0x28` (`0xC6F520`) from its live object vector (docs/016 §1 [verified 016]). A
skipped lot's vector is empty, so the lot is saved empty, which is now allowed. What the save path must still never
do is write a **half-built** lot (some objects created, the rest not):

| Save path | What born paged does | Tag |
|---|---|---|
| Normal save (menu, autosave, NRaas Saver, harness) | SaveBracket gate `born` (order 35, after oop's 30): refuses with `kRefuseCode` 4281420 while a born page-in is in flight (`IcBornGate` returns 1), EA shows its save-failed dialog and the file is untouched; the player is told once to retry | [built]; mechanism [verified 031] |
| Travel save (region switch, vacation, university) | cannot be refused [verified 031]; loader A's drain handler (order 10) finishes the page-in in flight before EA writes (docs/023 §9.10.1), so the lot is complete | [built], drain [verified 023] |
| Page-in failed half way | the lot stays in the session's set, rings save-guard source 6 `born-partial` is raised (`AtlasSaveBlock`), so with `SaveGuard=1` the native refusal at `0x742A50` blocks normal saves; P1's `Damage` marks the session | [built] |
| Empty born lot, imposter | Born's save Pre holds `lot+0xBA` (imposter dirty) 0 on empty born lots so no empty imposter is baked into the save, and its Post puts back the 1 (review F13, docs/030 G-636; it was cleared in the gate and never restored) | [built]; byte [verified 029] |

After every successful save the native half writes the manifest of the lots still empty (§6). A travel save that
drains a page-in writes a manifest with that lot no longer listed.

The empty lot's cached values may be saved too: `Lot.PostWorldLoad` calls `UpdateCachedValues` and
`UpdateCachedCost` stores `World.GetLotWorth` (land only on an empty lot) into `mSavedData.mCachedCost`, a saved
field (decompiled `Lot.cs` `UpdateCachedCost`, `PostWorldLoad`) [verified]. After a page-in the script half calls
`UpdateVirtualResidentialSlots` and `UpdateCachedValues(true)` (§7) [built]. A save loaded without Atlas keeps the
land-only cost for a lot that is empty anyway.

## 4. Which lots are skipped (household rule, residents, story progression, real estate)

The skip list (`ts3native\lw\born-skip\<world file name>.txt`) is written by the script half's `born mark <n>` in a
session loaded from that world file, and used at the **next** load of that world file. Only lots that pass **all**
of these are listed [built]:

- **Community lot, no household** (`IsCommunityLot`, `Household == null`), not the world lot. Residential lots are
  never listed: **decision for NPC residents: never skip a lot with residents** (and never a residential lot at all),
  rather than keeping residents valid on an empty home. EA story progression moves families only into vacant
  residential lots, so it never sees a skipped lot as vacant [inferred from the residential-only rule]; a lot that
  becomes a home or gets a household later is paged in at once (`HouseholdRefusal`).
- **Not a purchasable venue type** (`RealEstateData.IsPurchasableType(CommercialLotSubType)` false): real estate
  prices and sells a lot by its contents, so a skipped venue would be listed at land value. Furnished houses are
  residential and never skipped, so the docs/038 real-estate case does not arise.
- **P1's `Refusal`** with a fresh scope: no household home or property, no Sim on or near, nothing a Sim routes to or
  refers to, no rabbit hole, urnstone or houseboat, only EA gameplay classes.
- **None of the docs/038 §5 pins** (§7).
- Farthest from the camera first, up to `n`.

In the game, natively (thunk) a lot is never skipped when it is the active lot (`lot+0xC1`), the world is already
loaded (`WM+0x41`), the script state is world-level (save load) or absent, the source is not a DBPF file package,
the lot is not listed, or the set is full (512). The script half pages a born lot in once a second, one at a time,
when the household or selected Sim nears it (FarM, 250 m) or refers to it, it becomes active, owned or a home, any
Sim stands on it, or **Edit Town** opens (every born lot then pages in, so the player and EA's Edit Town code never
see an empty community lot). With no active household (a new game before the family pick) nothing is paged and no
rule is judged; the rules start with the household, and until then no household Sim simulates.

## 5. Expected gain

| Item | Size | Tag |
|---|---|---|
| Object part of a lot load | ~0.85 ms per object, 85-120 ms per lot including the renderer, which the skip keeps | [measured 033] |
| **First visit** (world-file load) | skipped objects x 0.85 ms; e.g. 20 community lots x 150 objects = ~2.5 s of a 36-43 s switch | [inferred] |
| **Revisit** (load from a save that holds the lots empty) | the same ~0.85 ms per object, every load, for as long as the lot stays empty: EA reads an empty lot | [inferred] |
| **Round trip** (A save, B load, B save, A load) | no payback at the save: an empty lot is saved empty. Net = the skipped objects of B at B's load plus those of A at A's reload | [inferred] |
| Page-in on approach | P1's path, docs/023 §4: 20-80 ms per ordinary lot, spread over ticks by loader A's dispatch when `LoaderA=1` | [inferred 023] |
| Memory and per-tick cost | skipped lots' objects are never resident and never tick (docs/012: 115-253 MB per town of lot content at D2) | [inferred 012/019] |
| Save size and save time | empty lots write no objects | [inferred] |

Limits: the pins of docs/038 (§7) remove every lot with a counter, a vehicle, a parking space, a mailbox, ... so the
skippable share of an EA town may be small (T8 measures it); with default rings a 2048 m region has 0-10% D0 lots,
so `born mark` picks by distance from the camera, not by ring. The gain grows on large Atlas worlds, where most lots
are far.

## 6. Page files as save data (retention, Apex save companions, missing pages)

- **What is stored.** Nothing inside `.sims3`. Per save and world: `ts3native\lw\<key>\<world>\born.<clock ticks,
  16 hex>.txt`, a text manifest: header `atlas-born 1 guid=<game guid> ticks=<SimClock ticks at the save> size=<world
  file bytes> time=<world file write time> src=<world file path, UTF-8>`, then one line per empty lot `<lot id>
  <vanilla objects> <class census> <lot worth>`. `<key>` is P1's save key (`Key`: the save folder name, characters
  `[A-Za-z0-9._-]`, others replaced, at most 100) [built]. The skip list `lw\born-skip\<world file>.txt` belongs to
  the world file, not to a save.
- **Matching at load.** A load from a save reads the manifest whose guid equals `LoadSaveManager.GetCurrentGameGuid()`
  and whose ticks equal `SimClock.CurrentTicks` right after the load [built; I-036-7: the clock read at load equals
  the one read in the save gate]. Lots in it that are empty in the loaded world become born lots of the session.
- **Retention (docs/027 rule 6).** Keep the manifests of the newest 5 saves per save key and world (`kBornKeep`),
  pruned after each write [built]. Older saves of the same folder then load with their lots empty (notice below).
- **Apex PR #159 (save companions, open).** Declaration file `Documents\Electronic Arts\The Sims 3\Save companions
  (Apex Launcher)\boundless-atlas.json`, so Apex copies, renames and deletes the folder with the save:

  ```json
  {"paths": ["Electronic Arts/The Sims 3/ts3native/lw/{key}"],
   "key": {"allowed": "A-Za-z0-9._-", "replace": "_", "maxLength": 100}}
  ```

  The key is the save folder name with `.sims3`, the same rule as P1's `Key`. Open: check edge cases (a name with a
  leading dot) against #159 when it merges; written by the Atlas installer once #159 is in Apex main, not now.
- **Missing page.** The manifest is missing, or the world file's size or time differs (an EA patch or an expansion
  install changed it): the lots stay empty, `atlas:born pages-missing <path>: <reason>` is logged, the player gets one
  notice per session ("the page files of some far lots of this save are missing or the world file changed; those lots
  stay empty") [built]. A born lot whose page-in finds a changed world file is refused the same way
  (`born source not usable`).

## 7. docs/038 fences (hard stops for born-paged lots)

| Hard stop (docs/038 §5) | Fence | Tag |
|---|---|---|
| World-start registries and ~43 post-world-load fixups (beds, cribs, counters, bars, fish tanks, TVs, stereos, buffets, time portals, velvet ropes, pedestals, keystone panels, tomb room markers, spawners, mailboxes, buy-mode suites, seasonal markers, treasure spawns, elevators, scrap, bike racks, mooring posts, parking spaces, vehicles) never run for an object created later | **pin**: `born mark` never lists a lot holding an object of such a class or a subclass (`Born.PinClasses`), or a lot with a `TombRoomManager`. Replaying the fixups per object is not built | [built] |
| Virtual-resident flag saved false on an empty lot (`Lot.cs` `UpdateVirtualResidentialSlots`, `HasVirtualResidentialSlots`) | pin apartment shells (`HasVirtualResidentialSlots`, `IsApartmentLot`; residential anyway) and `PublicRoomMarker` / `BuildableShell` classes; recompute after page-in | [built] |
| Cached lot worth (`World.GetLotWorth` into `mCachedCost`) | recompute after page-in (`UpdateCachedValues(true)`); the skip list carries the vanilla worth and the page-in check compares it | [built] |
| Real estate lists skipped furnished houses at land value | residential lots and purchasable venue types are never skipped | [built] |
| `GameStates.PostLoadEditTownFixup` and the build / buy / blueprint `Startup` lot walks | Edit Town pages every born lot in first; the build-mode walks are UI only | [built]; fixup ordering [inferred] |
| Sim, routing and cause-effect world-start walks (`Sim.Startup`, `RoutingComponent.PostWorldLoad`, `CauseEffectService`) | not fenced per class: they walk every object, and a born lot's objects get their routing at creation (docs/023 §9.8.3). Checked by T9 and the census; open | [inferred] |

**T8** (queue, off arm): `atlas:born pin-census <reason> lots=<n>` per reason and `atlas:born pin-summary
candidates=<n> pinned=<n> skippable=<n>`. **T9** (queue, on arm): `born in all` compares every paged-in lot with the **unskipped** off arm (count, class census,
lot worth recorded by `born mark`); `born recheck auto` (renamed from `compare`) only shows that the recompute alone
does not change a lot that was never skipped.

## 8. What is built (BP-1, BP-2)

Branch `feature/born-paged-1126`, rebuilt on Atlas main 0.3.9 (`7c27eee`): BP-1/BP-2, the docs/038 fences and the
review fixes of §8.1 (commit ids in the report; the pre-rebase history is on `backup/born-paged-1126-pre-rebase`).

- **Native** `native/atlas/born.inl` (included by `pagedlots.cpp`): swap of `0x0106528C` (expected `0x00C70320`,
  read back; another value = left alone and logged), the thunk `BornThunk` with the decision `BornWhy` (reasons 1-8
  as in §4), `BornPage` (fills P1's header from the world file and checks its size and time), `In()` changes in
  `pagedlots.cpp` (born request: guid and world check skipped, lot must be empty (-7), `0xAB5130` after the call as
  EA), loader A's W1 runs `BornPage` instead of `LastPage`, internal calls `BornCount`, `BornId`, `BornExpect`,
  `BornBegin`, `BornDone`, `BornGate`, `BornSave`, `BornOpen`, `BornMark`, `BornQuit`; rings `kSources` 7
  (`born-partial`). Self-check `AtlasBornSelfCheck`: 21 checks (skip list parse and version header, ledger lines, manifest names,
  foreign flag, native lot type, manifest round trip with a path with
  a space, bad manifest refused, slot swap and refusal, skip decision on synthetic memory).
- **Script** `mods/atlas/src/Born.cs`: `born mark <n>`, `born in <lot|all>`, `born recheck <lot|auto>`, `born fail <n>` (test hook), `born clean`, `born
  status` (through `PagedLots.Command`), the approach rule once a second, the save gate and after-save manifest, the
  pages-missing notice, the recompute after page-in.
- **Switch** `[PagedLots] BornPaged=0` (needs `Probe=1`; Steam 1.67 only); `Verbose=1` adds one `atlas:born skip`
  line per skipped lot. Installs through main's patch registry (`AtlasPatchRegister("born", BornInstall)`), so the
  slot is written only when the registry releases the installers. Start line feature integer `born=2`, atlas 0.3.11 (0.3.10 on the branch; main took 0.3.10 for the internal-call fix, docs/031 §12). Its 10 internal calls are group 8 `born` (`AtlasIcallsAdd`, registered with `Probe=1` whatever `BornPaged` says), harness flag `born` in `AtlasNative.Groups()`.
- **Log lines:** `atlas:born start` (version, switch, self-check, slot), `list`, `load-summary` (lots seen, skipped,
  EA's load ms for the rest, counts per reason not skipped), `pagein` and `pagein-native`, `save-gate`, `after-save`,
  `manifest-written|read|skip|fail`, `pages-missing`, `notify`, `mark-written`, `pin-census`, `pin-summary`,
  `world-loaded`, `world-quit`.
- **Checks:** native build `/W4 /WX`; self-checks born 16/16, P1 30/30, rings 41/41; script build PASS. Not run in a
  game.

### 8.1 Review fixes (rule review 2026-11-26)

| Finding | Fix | Tag |
|---|---|---|
| A partial page-in counted as success | `In()` for a born lot returns -21 unless it created exactly the vanilla object count (the lot was empty, -7 otherwise); a count, class census or worth that differs from the vanilla values raises save-guard source 6 | [built] |
| Edit Town and build mode paged in one lot per poll, behind the household check | every born lot pages in at once on entering Edit Town or build / buy / blueprint mode, household or not; the lots are locked with EA's own lot lock (`BuildBuyEnabledOnLot`, read by `EditTownModel.IsLotLocked`) until their page-in is over | [built]; the lock only shows for a lot EA does not call empty (`IsLotLocked` checks `World.LotIsEmpty`) [inferred] |
| Skip list valid for any version of the world file | header `# atlas born-skip 2 size=<bytes> time=<write time>`; a mismatch refuses the whole list and removes it | [built] |
| No native lot-type check | the thunk needs lot type 1 (community) at `lot+0x408`, the field `World_GetLotType` `0x787FF0` returns (`World_SetLotType` `0x78DF80` writes it); 0 residential, 2 tutorial | [verified] offset, [built] check |
| Own install | `AtlasPatchRegister("born", BornInstall)` | [built] |
| Share mode of the page open | EA's package open (`0x4A76E0`, slot `+0x18`, called with (1, 6, 0)) maps a read-only open to its stream open with (access 1, disposition 3, share 1, flags 2); `0x4DB4C0` turns these into `CreateFileW` GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS. `BornPage` opens the world file the same way first and logs `atlas:born source-open` with the error | [verified] `0x4DB4C0` mapping; [inferred] that the package's stream reaches `0x4DB4C0` (its open is virtual) |
| Failed page-in retried every second | per-lot back-off 5 s doubling to 5 min, one log line per lot and code, one notice after 3 failures for a household reason (near, refers, owns, Sim on the lot) | [built] |
| -7 (objects of another source on an empty born lot) raised source 6 | the lot stays born with the foreign flag, no source 6, no damage, kept in the manifest (5th field) and reported at load; no page-in around the objects: it waits (back-off) until they are gone | [built] |
| Manifest written after the save only | temp file in the save's Pre handler, committed in Post when the save succeeded, discarded otherwise; one notice when it fails | [built] |
| Missing manifest folder looked like "never born" | ledger `lw\born-ledger.txt` (`<save key> <world key> <game guid>`) outside `.sims3`; a load whose folder is empty but listed is pages-missing, one notice | [built] |
| Save As keyed by the loaded save | key from the gate's `info.ID` | [built] |
| Travel saves | a load with no manifest at its exact clock takes the newest manifest of the same game with an earlier clock, only when no manifest is newer than that one; every save the ledger lists writes a manifest, 0 lots too (review F3, docs/030 G-631: a 0-lot save wrote none, so its load fell back to an older one and refilled cleared lots) | [built]; travel clock behaviour [inferred], queue job travel |
| docs/038 §2.2 world-builder data, future worlds | `IHasWorldBuilderData` objects pin a lot; `born mark` refuses in a future world; a future world with born lots pages them all in at load | [built] |
| Minor | gate and handlers order 35; GUARDED internal calls; `BornDone` in `finally`; `MakeLotMetricsDirty` and `RefreshObjectCaches` after page-in; camera-distance trigger; poll cadence on `Native.Micros`; p1 inspect accepts the thunk; manifests of deleted saves pruned at start (ledger keys with no save folder); `born clean` for the harness | [built] |

## 9. Risks

- P1's page-in (`In()`) has never run in a game; the queue is its first run through the born path.
- A deferred per-lot load misses world-load events (`OnStartup`, world-start walks of §7); the pins and T9 cover the
  known ones, not unknown ones.
- The world file's package vtable is assumed to be the DBPF file package `0xFB2600`; another value refuses the skip
  (reason 5, logged with the vtable).
- Opening the world file read-only while EA holds it: share mode not checked; a failure refuses the page-in, the lot
  stays empty and is logged.
- Manifest matching by clock ticks (I-036-7) is inferred.
- The skip list is per world file: a list written in one game is used by every new game of that world until removed.
- Imposter of an empty lot after a load from a save: the stored imposter of the empty lot is used until the page-in
  rebuilds it [inferred].

## 10. Revisit: save-stream rewrite tool (design only, not built)

Today a lot can only become born (empty in the save) at a world-file load. Lots that are already instantiated in a
save (every lot of an existing save, and every born lot after its page-in) stay in the save for good. A **save-stream
rewrite tool** would page such lots out of a save offline: read the save's world-level script stream (`0x06B981ED`
instance 1), split it per lot, write the save back with chosen lots empty, and their contents as per-lot pages.

| Step | Work | Effort |
|---|---|---|
| R-1 | Static RE of the persist format: class table, object table, record layout, index references between records (docs/013 has the outline); `PersistReader` / `PersistWriter` decompiled | 2-4 h static (one agent) |
| R-2 | Reader in TypeScript (`node tool.ts`, no deps): parse the stream, build the reference graph, assign each record to a lot (the native object list per lot gives the roots) | 3-5 h build |
| R-3 | Split: per lot, the records only that lot's objects reach; references from outside (Sims, households, world-layer spawners, other lots) become P1 tokens or block the lot (a lot with an outside reference is not paged) | 3-5 h build |
| R-4 | Writer: the save stream without the lot's records, every index renumbered; the lot's object list emptied; pages in P1's format with per-lot script state | 3-5 h build |
| R-5 | Checks: round trip without a split equals the input byte for byte; vanilla load of a rewritten save (no script error); Atlas page-in of the split lots with the census | 3-5 game jobs (~10-15 min each) |

Total: about 1 day wall clock with agents, plus the game jobs and one clean night for a soak. Blocker to check
first: whether the post-load of any record depends on its position in the stream.

## 11. Packages

| Package | Work | State |
|---|---|---|
| BP-0 | rule: any save may hold skipped far lots empty | decided 2026-11-26 (Rodney) |
| BP-1 | first-visit skip: thunk, skip list, page-in from the world file through loader A, approach rule | built |
| BP-2 | save handling: gate, drain, manifest, retention, missing pages | built |
| BP-2b | docs/038 fences: pins, recompute, worth check, T8, T9 | built |
| BP-2c | rule review fixes (§8.1) | built |
| BP-3 | s3 queue `atlas-born-paged-1126`: off arm with `born mark`, on arm with load time, save, reload, `born recheck`, `born in all`, routing, Edit Town, travel and forced-failure jobs, load without Atlas | written, dry-run checked |
| BP-4 | save-stream rewrite tool (§10) | design only |
| BP-5 | Apex #159 declaration in the installer | after #159 merges |

## 12. Claims

| ID | Claim | Tag |
|---|---|---|
| V-036-1 | `LoadLots 0xC678D0` has one caller (`0xC6D264`); `Lot_Load 0xACF520` is reached only through lot vtable `+0x18` `0xACF9D0` (slot `0x01065280`) | [verified] |
| V-036-2 | `Lot_FinishLoad 0xACF170` (called only at `0xACF8D8`) loads the key tables from the stream context in `lot+0x3A8` and passes the `0xF0B54D` table to `Lot_LoadObjectLayer 0xACE0D0` (only call `0xACF293`) | [verified] |
| V-036-3 | `0xACE0D0` stores the new object layer in `lot+0x2D0` before it calls lot vtable `+0x24` at `0xACE19F`; names, scene add and `0xAB5130` follow only on success | [verified] |
| V-036-4 | The plain-lot vtable slot for `0xC70320` is `0x0106528C`; two other vtables (`0x10641B0`, `0x1079D68`) hold the same function at `+0x24` | [verified] |
| V-036-5 | Script context slot `+4` `0x9501F0` sets `+0x42` = (stream != 0) and begins a world-level stream; slot `+8` `0x950240` begins per lot only when `+0x42` = 0 | [verified] |
| V-036-6 | `0x7D7720` copies a 0x18-byte stream context (package, byte order, ok byte) without a call; `0x7D7840` releases the open resource | [verified] |
| V-036-7 | `PersistReader.Load` reads every record (`ReadObjects`) in one call; `ExecutePostLoads` runs every record's `PersistPostLoad` and `RenamePostLoad`, exceptions swallowed | [verified] decompiled |
| V-036-8 | P1 `In()` refuses a page of another game guid or world | [verified] source |
| V-036-9 | DBPF package vtable `0xFB2600`: slot `+0x2C` `0x4A8D30` stores the path as a wide string at `pkg+0x24` / `+0x28`, slot `+0x28` `0x6E8400` returns `[pkg+0x24]` | [verified] |
| V-036-10 | `Lot.UpdateCachedCost` stores `World.GetLotWorth` into the saved `mCachedCost`; `Lot.PostWorldLoad` calls `UpdateCachedValues`; `UpdateVirtualResidentialSlots` sets the saved flag from `PublicRoomMarker` objects on a residential lot | [verified] decompiled |
| I-036-1 | The package behind `lot+0x3A8` is the world file; reopening it by path read-only later gives the same lot data | [inferred]; size and time checked at page-in |
| I-036-2 | A deferred per-lot load without the world-load events gives the same objects and state as at world load, for lots without the §7 pins | [inferred]; census, worth and T9 in the queue |
| I-036-3 | A 2048 m class region has 0-10% D0 lots under default rings | [inferred] from the docs/019 ring table |
| I-036-5 | Story progression and real estate act only on residential lots and purchasable venue types, so a skipped lot is never treated as vacant | [inferred] |
| I-036-6 | The world package's vtable is `0xFB2600` | [inferred]; logged at runtime (reason 5) |
| V-036-11 | Native lot type at `lot+0x408` (`World_GetLotType` `0x787FF0`, `World_SetLotType` `0x78DF80`) | [verified] |
| V-036-12 | `0x4DB4C0` maps (access, disposition, share, flags) to `CreateFileW`: access bit 1 GENERIC_READ, share bit 1 FILE_SHARE_READ, flags bit 2 FILE_FLAG_RANDOM_ACCESS; the package open passes (1, 3, 1, 2) for a read-only open | [verified] mapping; the virtual stream call reaching it [inferred] |
| I-036-7 | `SimClock.CurrentTicks` read right after a load equals the value read in the save gate of the save it came from | [inferred] |

I-036-4 of the first pass (net gain about zero per round trip) is void under the relaxed rule.

Review of 2026-11-27 (`bugfix/atlas-review-main-1127`, offline only): F3 manifest for 0-lot saves (G-631), F4 the lot of a page-in in flight is no empty shell for the rebase and the rebase gate refuses while one runs (G-632), F13 imposter dirty byte put back (G-636), F17 a world quit stops the page-in loop before it writes lot fields (G-638).

## 13. Where a lot shell comes from, and what a late shell needs (2026-12-04, static, G-695)

B1, B2, B3 and most of B4 are settled by a second read and a default-off probe is built: §13.1. Lot routing, the five
items the probe leaves out and the leaving strip: §13.2. The text of this section is the first read, kept as written.

Read for the slide: an entered column needs lot shells for lots of another region file. Capstone on a scratch copy of
Steam 1.67 `TS3W.exe` (link stamp `0x52DEC247`, image size `0xE5A000` checked), xref scan of direct calls. No game run,
nothing wired, no address added to the code.

**`LoadLots 0xC678D0` makes no lot.** It loads nodes that already hang in the world tree `WM+0x9C` [verified]:

| Step | Address | What | Tag |
|---|---|---|---|
| Node list | `0xC66310(WM, package, a2)` (only call `0xC67917`) | reads the list resource (key at `0x011843C0`, version up to 2): count, then per entry an id (u64, `0x4DD660`) and a kind (u32); makes each node with the factory and pushes it into `WM+0x9C` (`0xD53DB0`); `WM+0xAC` = first node; then the world layer `WM+0xB0` | [verified] |
| Layer children | `0xAAA190` (only call `0xAAA448`, inside the layer pre-pass `0xAAA360`) | the layer header's entries (`tools/world-lots-inject.ts` has the format): factory per entry, `child+0x10` = the layer, push into the layer's child vector (`0x8B70E0` grows it) | [verified] |
| Factory | `0xC64420(WM, kind, name, idLo, idHi)` (`ret 0x10`; six callers: `0xAAA2D4`, `0xAFF0A6`, `0xC65FD2`, `0xC6647D`, `0xD43392`, `0xD44A76`) | kind 1: `0x4C0` bytes, 16-byte aligned (`0x4E3FB0`, tag "Lot/ObjMgr - Lot"), constructor `0xAC19F0(mem, WM)`; kind 2: `0xB8` bytes, constructor `0xAA9370`. Then the id through vtable `+0x60`, `0xC6F1B0(node, name)` when a name is given, `0xC64230(node)` | [verified] |
| Load context | on `LoadLots`' stack; `0xC6DF00(ctx, ioSet, reader)` | `ctx+0x00` package, `+0x04` and `+0x0C` the caller's two arguments, `+0x08` the package's vtable `+0x28` answer, `+0x10` byte "each lot has its own file" (set when `WM+0x44` is 0), `+0x14` the I/O set (`0x936EB0`, filled by `0x9375A0(set, reader, 0)`, reader `0x7D3C30`). The same set and reader P1's page-in builds | [verified] |
| Pass 1 | `0xAAA360(layer, ctx, slot)` | layers only (vtable `+0x40` answers 2): header and children | [verified] |
| Pass 2 | layers `0xAA9050(layer, ctx, slot)`: first `0xC71BB0(layer, ctx)`, which calls vtable `+0x18` of every child (a nested layer: `0xAAA460`; a lot: `0xACF9D0`), then the layer's own objects; top-level lots vtable `+0x18` at `0xC67D0F`. `0xACF9D0(lot, ctx)` -> `Lot_Load 0xACF520(lot, ctx, lot+0x48, lot+0x4C, 0)` | the lot reads its record: key (instance = the lot id at `lot+0x48`, type `0xD063545B`, group 0) from `ctx+0x00`, or from its own file (`0xC713C0`) when `ctx+0x10` is set; the package is kept in `lot+0x70` | [verified] |
| Failed node | `0xC65A20(WM, node, 1)` (four callers) | every node whose load answered 0 is taken out of the tree | [verified] call; effect [inferred] |
| After the lots | `0xC6D269` on: `0xC63180`, a callback `0xC5FB80` through `0x9395F0`, a job with `0xC6AEB0` | world-wide steps of the world load | [verified] calls; what each does is unread |

**EA's own run-time lot creates** take no stream [verified]: the lot constructor `0xAC19F0` has four callers, the
factory, the old list reader `0xC66202`, `World_CreateHouseboatLotImpl 0x792CA0` (internal call table `0x01162D60`) and a
tool function at `0xD419AD`. Both run-time creates go on with `0xACEB20` (width, height, placement, lot type; three
callers: `0x792D66`, `0xA48DE8`, `0xD419FD`): an empty lot. The houseboat create then adds the lot to a layer through
the layer's vtable `+0x44` (`0xAAA080`), posts the lot-added events (`0x78F2B0`, `0x792140`), adds the lot to routing
(`0x835110`) and ends in `0xAB22B0` and `0xC645F0`. No code outside the world load calls lot vtable `+0x18`: a lot with
walls, floors and levels (the lot record) is only ever made by `Lot_Load` during a world load [verified for direct
calls; the virtual calls of `+0x18` read here are `0xC67D0F` in `LoadLots` and `0xC71C03` in the layer's child loop].

**The script half follows EA's events** [verified, decompile]: `LotManager` subscribes to `World.OnLotAddedEventHandler`
and `World.OnAddLotPostLoadCallback`; no script call makes a lot except `World.CreateHouseboatLot`.

**Recipe for one late shell** (not built):

1. Open the region file as P1's page-in opens a page (read-only package, I/O set, reader).
2. Find or make the parent layer; node = factory (kind 1, no name, the lot's id); add a reference (vtable `+0x00`);
   `node+0x10` = layer; push into the layer's child vector.
3. Context = the six fields above with `+0x10` = 0; call the lot's vtable `+0x18`. On 0: `0xC65A20`.
4. `Lot_FinishLoad` runs inside when `lot+0x74` is set and reaches the object load `+0x24`, where `BornThunk` sits.

**Why it is not built (exact blockers).**

| # | Blocker | Addresses | Tag |
|---|---|---|---|
| B1 | **Frame.** A region file's lot record holds that region's own coordinates. `Lot_Load` would build the shell (record read `0xAABCA0`, `0xAC68D0`, renderer `0xAB4A20`, events `0x78F2B0` at `0xACF78B`) on top of the window's own land, before any shift can run. Needed: the record shifted before the load (a rewritten record in a temporary package; the stitcher already moves lot records offline), or a one-lot form of the rebase lot pass run before the events are handled | `0xACF520` | [inferred]: the record frame is not read |
| B2 | **Born skip at run time.** `BornThunk` skips only while a world load runs (`WM+0x41` is 0) and the script context is per lot (`+0x42` is 0). After the load `WM+0x41` is 1, so EA would load every object of the new lot at once, in the region's frame, with the region file's object ids. Needed: a shell-create flag in the thunk, and a born list entry whose page source is the region file with its own shift record | `0x0106528C`, `0xC70320` | [verified] rule in `born.inl`; the script context's state for a second package is unread |
| B3 | **Ids.** Lot ids of the set's regions are unique (docs/065); object ids of two region files are not known to be disjoint, and the factory's `0xC64230` and the object load register ids world-wide | `0xC64230` | [inferred] |
| B4 | **Steps after the load.** Which of the world load's later steps (`0xC63180`, `0xC5FB80`, `0xC6AEB0`) and of EA's run-time create (`0x835110` routing add, `0xAB22B0`, `0xC645F0`) one late lot needs is unread; the entered column has no routing either (handoff slide-next-1204 §6.3) | as named | unread |
| B5 | **Never run.** The factory and vtable `+0x18` have never been called after a world load, by EA or by us. Everything above is a static read; the first run needs a probe job on a test world, not the release set | - | - |

Order to build: B1 (decide: rewritten record or one-lot shift), B2, a probe behind a default-off switch on a one-lot
region file (J11 of the slide handoff), then B3 / B4 from what the probe shows.

### 13.1 Second read, and what is built (2026-12-04, later; branch `feature/g695-lots-1204`)

Same image (stamp and size checked), capstone, direct-call scan; the twelve shapes the code checks at start are checked
against the image by `tools/shape-rows-check.ts` (211 rows, 0 off). No game run. Handoff:
`docs/handoff/g695-lots-1204.md`.

**Reads.**

| Topic | Read | Tag |
|---|---|---|
| B1, the frame | `Lot_Load 0xACF520(lot, ctx, idLo, idHi, keep)` has one direct caller, `0xACF9D0` (lot vtable `+0x18`), which passes keep 0. The record reader `0xAC68D0(lot, stream, idLo, idHi, keep)` has one caller, `0xACF727`. It writes the corner `lot+0x190..+0x19F` and the rotation `+0x1A0` when keep is 0 (`0xAC69C4`) and refuses a record version above `0x45` (`0xAC693E`). Everything `Lot_Load` builds from the place runs after that call returns: matrix `0xAB1F90` -> `0xAB8CF0` (`0xACF7CA`, `0xACF7D7`), index flag `0xC5FEC0` (`0xACF852`, writes `WM+0x1CC`), the lot terrain object `lot+0x290` (`0xA8F7C0`), the renderer job `0xAB4A20`, finish-load `0xACF170` (`0xACF8D8`). So adding the region's shift to `+0x190` / `+0x198` between the reader's return and `0xACF72C` is the same as a rewritten record | [verified] |
| keep = 1 | keep 1 also makes finish-load skip the object layer `0xACE0D0` and six more calls (`0xACF280`, `0xACF2F2`). No caller passes 1 and what the skipped calls build is unread: not used | [verified] branches |
| B1b, other lot resources | finish-load reads the lot routing `0x046A7235` (`0xAB4920` -> `0x82CA10`, under the routing lock `0x4E16F0`) and the lot point list `0x0DC1E525` (`0xB66220`, called at `0xACAA9F`). Both hold world positions in the file's frame (docs/063 §3). What the two loaders do with them is unread | [verified] call chain; effect unread |
| Record versions | below `0x45` finish-load calls the routing manager (`0x834DC0` at `0xACF3CF`, and the block `0xACF3D4..0xACF480`); at `0x45` none of that runs | [verified] |
| B2, the objects | `0xACE0D0` makes the object layer `lot+0x2D0` (0x58 bytes) and calls vtable `+0x24` at `0xACE19F` with the context's I/O set (`ctx+0x14`). LoadLots builds that set with `0x936EB0`, the reader `0x7D3C30` and `0xC6DF00` -> `0x9375A0(set, reader, 0)`: the three calls P1's page-in makes. The script context of a second package is therefore P1's own, checked as P1 checks it (`+0x40`, `+0x41`, `+0x42`) | [verified] |
| Context values | LoadLots fills `{ package, a2, path (package vtable +0x28), a3, 0, I/O set }`. `ctx+0x04` goes to the stream context constructor `0x7D76F0` as its second argument; `ctx+0x0C` points at a stream context that `0x7D7780` copies into `lot+0x3A8` (0x16 bytes, no reference taken); the lot takes its own package reference (`lot+0x70`, `0xACF6C6`). The world load destroys its stream context after LoadLots (`0xC6D2A4`) | [verified]; the value 1 for `a2` [inferred]: P1's page-in passes 1 |
| B3, ids | the factory's `0xC64230` registers nothing. It posts script event `0xD` (lot id, the answer of `0xC63BF0`), which is `World.OnLotAdded` -> `LotManager.AddLot`; that returns at once for a known id. A shell loads no object. Only the lot id must be new | [verified] native; script by decompile |
| B4, EA's run-time create `0x792CA0` | `WM+0x40 = 1`; constructor; `0xACEB20`; `0xB0B970`; `0xAB2A90`; layer = `0xAFF070(WM, 1)`, which finds or makes the layer named "NHoodLotLayer" (`0xC60DA0`, factory kind 2, `0xC65CF0`); `layer+0x76 = 1`; the layer's vtable `+0x44` `0xAAA080` (parent `lot+0x10`, a reference, the child vector, and for a new lot `0xC65700`: `WM+0x1CC = 1` and the lot-added event); event `0x10`; `0x792140` (event `0x46`, `World.OnAddLotPostLoadCallback`: `Lot.PostWorldLoad`, `EnsureLotObjects`); the routing add `0x835110` when the routing manager has no entry; `0xAB22B0(lot, 1, 0)` (marks the lot changed); `0xC645F0(WM, 1, lot+0x154)` (`WM+0x46 = 1`, the rectangle pushed on the list `WM+0x48`) | [verified] |
| B4, the world load's later steps | `0xC63180`: one world-level resource through `0xAABC00`, skipped when `WM+0x44` is set. `0xC5FB80`: the callback list of phase 8 (`0x936C90`). Job `0xC6AEB0`: index rebuild `0xC68680`, terrain update `0xC845C0`, then `WM+0x41 = 1`. None works on one lot's content | [verified] calls; scope [inferred] |
| Failed node | `0xC65A20(WM, node, flag)` goes to the parent's vtable `+0x54` | [verified] |

**Blockers now.**

| # | State | What stands |
|---|---|---|
| B1 | settled by the read, built | the seam: the call at `0xACF727` goes through `EnRecThunk`, which adds the region's shift to the corner of the one lot in flight. No temporary package, no later lot pass |
| B1b | **open** | lot routing and the point list of a region file are in the region's frame. A lot whose region file holds lot routing is refused (`lot-routing-frame`); `EnteredLots=3` takes it so a game job can measure it |
| B2 | settled by the read, built | `BornThunk` answers "loaded" for the lot in flight: EA makes the empty object layer and nothing else. The I/O set is P1's |
| B3 | settled for a shell, built | the lot id is checked against the world tree. Object ids matter at the page-in, which is not built |
| B4 | read; five items left out | not called: `0x835110`, `0xAB22B0`, `0xC645F0`; not written: `WM+0x40`, `layer+0x76`. EA's run-time create uses all five, but who reads them is unread. The probe logs `WM+0x40` and `layer+0x76` before and after |
| B5 | **open** | nothing here has run in a game. First run: job J11 of the handoff, a test world, never the release set |
| B6 (new) | rule set, needs a game job | which lots: only lots on the region file's own born-skip list (P1's rules). The list is written by "born mark" in a session that loaded that region file as its world |
| B7 (new) | **open** | a save: an entered shell is in no born manifest, so the session's saves are blocked while one exists |
| B8 (new) | **open** | the leaving strip: the shell is not a "shell" for the R-9 gate or the script half. A slide that would drop it is refused (`r9-lot-in-leaving-strip`) or held |
| B9 (new) | **open** | page-in of an entered lot: a born entry with the region file as its source and `EnPageRec` (minus the region's origin) as its shift record, which is the form `ShiftRead` already takes from `<page>.shift`. Waits for routing in the entered column (handoff slide-next-1204 §6.3) |

B1b, B4 and B8 moved on in §13.2.

**Built** (`[Rebase] EnteredLots`, default 0; needs `[PagedLots] Probe=1`, Steam 1.67):

- `native/atlas/entercore.h` (pure): region frame, regions under the window, lot record, lot rectangle, the decision,
  the lot rows of a package index. `native/atlas/test-enter` 45 checks; `tools/selftest/enter` 26 mutants, all caught.
- `native/atlas/entered.inl`: `1` = plan, logging only (our own file reads; no EA call). `2` / `3` = the one-shell
  probe: factory `0xC64420`, EA's run-time layer `0xAFF070` and add (vtable `+0x44`), the context as LoadLots fills it,
  lot vtable `+0x18`, on 0 `0xC65A20`, then `0x792140`. One shell per session, saves blocked, twelve shapes checked
  at start, stands down with the born self-check. The script half asks after every one-way slide that passed
  (`BornMark` op 6, P1 version 6).
- Region size and window size are one value read from the live terrain at use (cells x 256); no world-size constant.

**What the game probe must measure (J11).** From the line `atlas:entered shell ...` and the game:
1. the load answers 1 and nothing faults (`record-shift 1`, `object-layer-skip 1`, `loaded 1`, `objects 0`, `object
   layer made`);
2. the corner equals the record's corner plus the lot shift of the region line, and the cell bounds lie in the window;
3. the lot is found by position (`index flag 1`, then a lot query at its centre) and shows its building at the right
   place (screenshot);
4. `WM+0x40` and `layer+0x76` before and after: whether EA's own calls set them;
5. with `EnteredLots=3` on a lot with lot routing: whether a Sim routes on the lot as on a lot of the loaded world, and
   where the routing manager's entry of the lot lies against the lot's matrix. No reader is built for that entry: the
   lookup `0x829BC0` is called with different argument counts and its form is unread;
6. an identity rebase and a quit to the main menu after the shell: no fault, no `MISMATCH`.

### 13.2 Third read: lot routing frame, the run-time create's marks, the leaving strip (2026-12-04, later)

Same image and method as §13.1; 215 shape rows checked. No game run. This closes B1b for lot routing, B4 and B8; B5
(never run) stays.

**B1b. The seam does not cover lot routing; EA's own from-lot path does.**

| Read | Tag |
|---|---|
| `0x82CA10(RW, idLo, idHi, stream context, flag)` runs under the routing lock `RW+0x918`. It reads the front door `0x07CD07EC` (record `0x82C490`, reader `0x662AD0`, version 5: object ids, no position). It reads lot routing `0x046A7235` only while the byte `[0x1166054]`, `RW+0x974` and `RW+0x976` are all set (`0x82CAE8..0x82CAFE`): `0x63C8E0` into the planner `RW+0x95C`, then `0x656150` into `RW+0x960`. `RW+0x977` = lot routing was read | [verified] |
| `0xAB4920` wraps that call in a scoped message (`0x46C3520` begin, `0x46C3526` end; `0x7D2DB0`, `0x7D2DF0`). The routing world's handler sets `RW+0x977 = 1` at begin. At end (`0x83573E`), when `RW+0x977` is 0 and the planner exists, it makes the lot's entry from the lot: `0x630CF0(planner, lot)` (matrices from the lot's own builders `0xAB2F00` / `0xAB2E30`, which read `lot+0x190` and `+0x1A0`: docs/022 §8.2, rebase-uh.inl), `0x631AA0`, `0x832890(RW, lot)`. Then `RW+0x976 = RW+0x976 and RW+0x977` (`0x83578E..0x8357BA`) | [verified] |
| `[0x1166054]` is a config byte: setter `0x829460`, one caller, the config read at `0xEC99B3`; image value 1. Its readers: the gate above and a handler case at `0x835C4E` that also needs `RW+0x980`. `RW+0x980` is set in one handler case (`0x8353EC`, which also clears `RW+0x974` and sets `RW+0x976`) and cleared at `0x835AFF` and `0x82FBE3` | [verified]; that the case is the start of a world load and that `RW+0x980` is 0 in play [inferred] |
| What a file read would bring: the planner entry holds the two matrices, portal points with chunk bits, a chunk anchor and an edge hash (rebase-uh.inl UH-3). All would be in the region's frame | [verified] holders; file layout not decoded |

Built: for the one lot load of the shell the config byte is 0 (through EA's setter) and put back after it, also when
a fault unwinds. `0x82CA10` then reads no lot routing and EA's handler makes the entry from the lot, whose corner the
seam has already moved. EA clears `RW+0x976` itself, as for any lot without usable lot routing. Refused while
`RW+0x980` is set. The refusal `lot-routing-frame` now only stands when a shape does not match; `EnteredLots=3` is the
same as 2.

**B1b. The point list has no such switch.** `0x0DC1E525` is read by `0xB66220`, called at `0xACAA9F` in `0xACA060`,
called from `0xACBC90`, the building load of finish-load [verified]. Its entries (`0xB64AD0` each) go into the object
at `lot+0x2C8`; who reads their x, y, z is unread. A lot whose list is not empty (more than 8 bytes unpacked: u32 1,
u32 n, n x 76 bytes) is refused, `lot-points-frame`. The list is rare: 35 entries in all EA and MTS worlds (docs/063
§3). Job J23 counts the refusals on the set.

**B4 / B5. The five items of EA's run-time create that the probe leaves out.** None refuses or skips a lot made after
the world load; three are marks for the save and two belong to the routing build.

| Item | What it is, who reads it | A shell needs it |
|---|---|---|
| `0x835110(RW, lot, 1)` | returns at once when `RW+0x974` is 0. Makes the planner entry when there is none (`0x630CF0`); then, when `0x631AA0` says so, builds the lot's routing from the live lot (`0xAB8DC0`, `0x8350C0`, `0x834240`, ..., `0x82B590`). Callers: the two run-time creates (`0x792E40`, `0xA48E2A`), `0x8361D9`, and the dirty-lot loop of `0xC6BCC0` for a lot without an entry (`0xC6BEC4`) | the entry: made by the load's own handler (above). The build of rooms and portals: with routing in the entered column, later |
| `0xC645F0(WM, 1, rect)` | `WM+0x46 = 1` and the rectangle on the list `WM+0x48`. One reader, the head of `0xC6BCC0` (`0xC6BCCC`), which runs at the save (`0xC6D529`; docs/022 §8.8.33) and from `World_BuildRoutingDataImpl 0x78AE40`: per dirty lot `0x835110` when it has no entry, then `0x82CC30` and `0x82B810` (rebuild lot) | to have its routing rebuilt at the next save: with saves and column routing, later |
| `0xAB22B0(lot, 1, 0)` | `lot+0xC8 = 1` and six flags; with the last argument also `lot+0xBA` and one imposter job. 44 callers: the "lot changed" mark of build and buy. `Lot_Load` ends with `+0xC8 = 0` and `+0xBA = 0` | no: a loaded lot is unchanged. With saves, later |
| `WM+0x40` | set by the run-time create (`0x792D1F`); one reader, `0xC6CCD3` in `0xC6CC40` (one caller, `0x742E96`), which clears it (`0xC6CEB4`); cleared also at `0xC6D433` and `0xC671F8` | no: "world changed since the last save". With saves, later |
| `node+0x76` | cleared by the node constructor (`0xC71A30`), the layer loads (`0xAA90E5`, `0xAA9FFD`) and the lot loads (`0xACC5FC`, `0xACF898`); set by the bulldoze (`0xB04BB9`) and by the run-time create on the layer; one reader, `0xC6486B`, in the node walk beside the node list code | no: "node changed" for the save [reader's role inferred]. With saves, later |

`Lot_Load` and finish-load do not read `WM+0x41`; neither loads the world manager [verified for the two functions;
their callees are unread]. The gates a late lot meets are `BornThunk`'s own, and `RW+0x974` / `RW+0x976` / the config
byte above.

**B8. Leaving strip: built.** The probe's shell is an empty shell for the R-9 gate (`EaR9Shell` asks
`AtlasLotEnteredShell`) and for the script half (`Rebase.LeavingLots` asks `BornMark` op 7 and hands the answer to
`SlideParkCore.LeavingLot` as a born-empty lot). It leaves with the step and comes back with it. No re-born and no
page-in: the shell holds no object and has no born entry.

**Blockers after this read.** B1, B2, B3, B4, B8: settled and built or read. B1b: lot routing built, point list
refused when not empty. Open: B5 (never run; jobs J22, J23, J11, J24), B6 (a born-skip list per region file), B7
(saves; brings `WM+0x40`, `node+0x76`, `0xAB22B0` back), B9 (page-in; brings `0x835110`'s build and `0xC645F0` back).

**The config byte and other threads** (2026-12-04, asked because ts3native plans routes on a background thread).
The byte `[0x1166054]` is 0 from just before the shell's lot load to just after it.

| Reference | Where | Can it see the cleared byte |
|---|---|---|
| write `0x829464` | the setter `0x829460`; one caller, the config read `0xEC99B3` | it is the writer; the probe calls it twice |
| read `0x82CAE8` | `0x82CA10`, reached only through `0xAB4995` (`0xAB4920`) <- `0xACF22C` (finish-load) <- `0xACF8D8` (`Lot_Load`) <- `0xACF9DF` (lot vtable `+0x18`), each the one direct caller; vtable `+0x18` is called at `0xC67D0F` and `0xC71C03`, both in the world load | only in a lot load. In the window that is the shell's own load, on the sim thread: the intended reader. P1's page-in, loader A and born call vtable `+0x24`, never `+0x18` (pagedlots.cpp `In`), so streaming does not reach it |
| read `0x835C4E` | the routing world's message handler `0x835300` (vtable slot at `0x1022680`), the case of messages `0x5542B06` and `0x3175AE42` (`0x8357DA`, `0x835BDB`). Senders: `0xAEB8AE`, `0xAF277B`; `0xA82A34`, `0xA836C1`, `0xA984AC`, `0xA9BE5D` (lot build and lot render code; their thread is unread) | the case may run off the sim thread, but it reads the byte only when `RW+0x980` is not 0: `0x835C45` tests `RW+0x980` and `0x835C4C` jumps past the byte's compare. The shell load is refused while `RW+0x980` is set |

These are all the references: a scan of the whole image for the four address bytes finds the three above and none
to `0x1166050..0x1166057` besides them [verified]. The image has no relocation table, so an access through a base
pointer and an offset cannot be ruled out by a scan [inferred: none]. No route planner code (world search `0x676260`,
the planner `0x62xxxx..0x67xxxx`) refers to the byte, so a background plan in flight does not read it.

`RW+0x980` is set at one place, `0x8353EC`, the handler's case of message `0x38E3C0E` (`0x835359`), and cleared at
`0x835AFF` and `0x82FBE3` [verified]. That message is pushed at `0xC6D14F` in the world load function and at
`0xC622EC` [verified pushes; that only the start of a world load sends it, and that no world load starts while the sim
thread is inside the probe's call: inferred]. So with `RW+0x980` at 0 no thread reads the byte in the window except
the shell's own load, and no lock or planner pause is taken. The shell line gives `RW+0x980 0 -> n` after the load:
job J11 requires `-> 0`.
