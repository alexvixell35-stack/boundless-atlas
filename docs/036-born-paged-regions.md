# 036. Born-paged region loads: skip far lots at load, page them in later (2026-11-26)

Question (Rodney, 2026-11-26): when a region world loads, can far lots start out paged (pages on disk from the
tools or an earlier visit) instead of EA creating every lot and object and Atlas paging them out afterwards?
docs/033 puts lot and object instantiation at about 26% (~10 s) of a 36-43 s region switch, so this looked like
the main lever. Conditions: the save stays loadable without Atlas (every lot complete), household lots, the active
lot and lots with a household or selected Sim in or near them are never skipped, and the kill criterion is "no
guaranteed vanilla-loadable save".

Static only: no build, no game run. Read for this doc: docs/012 §4 (O7), 013, 016, 020, 022 (regions), 023 (Loader
A, §9.10), 029 (save guard), 031 §11 (SaveBracket v2), 033 (switch phases); `native/atlas/pagedlots.cpp`,
`loadera.inl`, `mods/atlas/src/PagedLots.cs`, `SaveBracket.cs` on main (0.3.6). Disassembly: capstone 5.0.7 on
`sims-3-modernization/game-copy/bin/TS3W.exe` (Steam 1.67, link stamp `0x52DEC247`, image size `0xE5A000`); xrefs by
a rel32 and immediate scan of the same image. Managed: decompiled ScriptCore in `game-copy/decompiled/` (local only).
EA app 1.69 is not checked.

Tags: **[verified]** = read in the disassembly or decompiled code in this pass; **[verified NNN]** = from that doc,
not re-checked; **[inferred]** = reasoning or estimate, not checked.

## 0. Verdict

**Stop after the doc: kill criterion met. Phase 1 is not built and no queue was written.**

1. **The skip itself is cheap and clean, but only for one kind of load.** EA loads a lot's objects through one
   virtual call, lot vtable `+0x24` (`0xC70320`), made from `Lot_LoadObjectLayer 0xACE0D0` after the empty object
   layer exists; one pointer swap at `0x0106528C` can skip it per lot (§1). That is safe only when the script state is
   per lot (script context `+0x42` = 0): a load from a `.world` file, so a new game or the **first** visit of a region.
   A load from a save (every revisit of a region, every normal load) carries one world-level script stream, and EA's
   managed reader creates **every** record of it eagerly and runs each one's post-load (§2). Skipping the native side
   there leaves unbound managed copies of the skipped objects that other objects may hold. Blocked until someone
   filters that stream, which is the transcoder docs/012 §4 says nobody has.
2. **A vanilla-loadable save cannot be guaranteed.** A skipped lot has an empty object layer, so EA's save would
   write it empty. The save cannot be written from the page either (§3.2): a save's script state is one world-level
   stream and a page's is a per-lot stream. So every skipped lot must be paged in before any save. A normal save can
   be refused while one is left (SaveBracket gate, kill-safe). **A travel save cannot be refused** (`SaveTravel`'s
   result is ignored by `GameStates` [verified 031]), and a region switch is an EA travel. If one page-in fails during
   the pre-travel drain, the source region's `.nhd` is written with that lot empty or partly created. P1's page-in
   has never run in a game (docs/020), so its failure rate is unknown, and no travel gate exists that could page in
   first and cancel the travel on failure. **This is the kill.**
3. **Even with a travel gate the gain is mostly a deferral, not a saving** (§5). EA always saves the source region
   before it loads the next one (phase S of docs/033, ~31%). Under the no-mod rule that save must page in every lot
   the previous load skipped, so the ~0.85 ms per object saved at load is paid back at the next switch. Net per round
   trip: about 0 ± 3 s on a 36-43 s switch [inferred]. What stays is a shorter first-visit load screen and fewer
   resident and ticking objects **between** load and the first save (or autosave).
4. **With the default rings a 2048 m class region has almost no D0 lots.** The D1 ring reaches 2,304-2,560 m
   (docs/019 §3, corrected by docs/021 §8). Only the far corners of a region can be D0, and only from a viewer in the
   opposite corner [inferred from the ring table]. On a filled 8192 m world most lots are D0, but there the first save
   would page every lot in, which is exactly the memory docs/012 says does not fit.

**What would change the verdict** (Rodney's call, not an agent's):

- **Relax the no-mod rule for regions** to docs/012 §4's earlier wording ("the save holds resident lots only; a save
  opened without the mod shows far lots unfurnished", accepted there). Then born paged is a real saving, not a
  deferral, but phase 2 (world-level loads, §2) is still needed for revisits.
- **A travel gate:** page in every skipped lot when travel is committed (Atlas's own region switch, EA vacation,
  university, the travel phone) and cancel the travel on any failure. Only that makes the guarantee hold for travel
  saves. Even then the gain is the deferral of point 3.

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
removed from the stream before `BeginLoadObjects`, with every index in the stream renumbered: a transcoder. Not
attempted here.

## 3. The save

### 3.1 Requirement

The no-mod rule: a save loaded without Atlas must be complete. EA saves a lot with lot vtable `+0x28` (`0xC6F520`)
from its live object vector (docs/016 §1 [verified 016]). A skipped lot's vector is empty, so the lot is saved empty.

### 3.2 Writing the lot from its page instead: not possible

- Native part: a lot's object list resource could be copied from the source package into the save package.
- Script part: no. The save holds one world-level script stream with indices across all lots; a page (or a world
  file) has per-lot script state or none at all (world files carry no script indices for lots, docs/013, docs/016
  [verified 016]). Objects created from a world file get fresh script objects by class name at load (host `+0xE4`),
  so their saved state does not exist anywhere until they are instantiated. Merging needs the same transcoder as §2.

### 3.3 Paging in before the save

| Save path | Mechanism | Guaranteed? |
|---|---|---|
| Normal save (menu, autosave, NRaas Saver, harness) | SaveBracket gate (docs/031 §11): page in every skipped lot inside the gate; any left returns `kRefuseCode` 4281420, EA shows its save-failed dialog, the file is untouched [verified 031]. Native backstop: a save-guard source in rings (`AtlasSaveBlock`) while a lot is skipped, which `0x742A50` refuses with `SaveGuard=1` | **yes**: an incomplete save is never written |
| Travel save (`SaveTravel`: region switch, vacation, university) | the same gate runs, but a nonzero code is logged as `travel-unrefusable` and the save goes on [verified 031, `SaveBracket.TravelHook`] | **no**: one failed page-in writes that lot empty or partial into the source region's `.nhd` |
| Saves outside SaveBracket | none known; SaveBracket's header says every path calls the two forwarders [verified 031] | as above |

Loader A's drain (docs/023 §9.10.1) is not the tool for this: it releases parked proxies of a page-in already in
flight, it does not start page-ins, and it also cannot refuse a travel save.

**Guarantee for travel needs a gate before the travel is committed:** page in every skipped lot when the player (or
Atlas's switch, docs/022 S-1) commits to the travel, and cancel the travel if one fails. Nothing like it exists in
Atlas or sims3-modernization. Without it the kill criterion is met.

## 4. Household rule and no-mod rule (as designed, for the record)

- **Never skipped:** the active lot (`lot+0xC1`, natively in the thunk) and anything the native side cannot judge.
  At `LoadLots` time the active household is not known to native code, so the skip list is the script half's,
  written with P1's `Refusal` rules (household home and property, a household living there, houseboats, rabbit holes,
  urnstones) and armed for the next load only. A lot that a household or selected Sim nears or refers to, or that
  becomes active or owned, is paged in at once (loader A's `HurryReason`). With no active household (a new game before
  the household is picked) every skipped lot is paged in at once: unknown scope counts as household.
- **No-mod:** §3. A world-file first visit is the only skippable case, and the save after it must contain every lot.

## 5. Expected gain

| Item | Size | Tag |
|---|---|---|
| Object part of a lot load at world load | ~0.85 ms per object, 85-120 ms per lot including the renderer, which the skip keeps | [measured 033] |
| Load-screen time saved on a first visit | far share of lots x ~9.7-10.5 s; with default rings on a 2048 m region about 0-10% of lots are D0, so 0-1 s | [inferred] |
| Paid back before the next save | page-in through P1's path, docs/023 §4: 20-80 ms per ordinary lot | [inferred 023] |
| Net per region round trip (A save + B load, B save + A load) | about 0 ± 3 s on 36-43 s: B's skipped lots are paged in at B's source save, and A loads from a save (world-level, no skip) | [inferred] |
| Memory and per-tick cost between load and the first save or autosave | far lots' objects not resident and not ticking (docs/012: 115-253 MB per town of lot content at D2) | [inferred 012/019] |

Born paged pays off only if the save is allowed to hold resident lots only (docs/012 §4's earlier rule), and for
revisits only once §2 is solved.

## 6. Packages, if Rodney reopens it

| Package | Work | Needs |
|---|---|---|
| BP-0 | decision: no-mod rule for region saves (complete vs resident only) | Rodney |
| BP-1 | travel gate: page in all skipped lots when travel is committed, cancel on failure; EA travel entry points mapped | static RE first; 1-2 h static, 2-4 h build |
| BP-2 | skip thunk (`0x0106528C` swap, per-lot mode only, armed list, active-lot check), page-in from `lot+0x3A8`, SaveBracket gate, save-guard source, `[PagedLots] BornPaged=0` | P1 run first (its page-in has never run); 2-3 h build |
| BP-3 | queue: Sunset Valley new game with N far lots armed, load time on vs off, census after page-in vs the off arm, save, reload with Atlas off | BP-2; 2 game jobs |
| BP-4 | world-level loads: filter the save's script stream for skipped lots | transcoder, open research |

## 7. Claims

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
| I-036-1 | The package behind `lot+0x3A8` stays alive while the world is loaded, so a deferred `+0x24` call from it equals EA's load of that lot | [inferred] |
| I-036-2 | A deferred per-lot load without the world-load events gives the same objects and state as at world load | [inferred]; P1 has the same open question |
| I-036-3 | A 2048 m class region has 0-10% D0 lots under default rings | [inferred] from the docs/019 ring table |
| I-036-4 | Net gain per region round trip is about zero under the no-mod rule | [inferred] from docs/033 phases and docs/023 §4 |
