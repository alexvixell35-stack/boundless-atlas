# Handoff: P1 page set with inventory contents (replaces the PR #14 refusal)

2026-12-04. Status: analysis done, nothing built. The PR #14 refusal (`PageSetGap` in `mods/atlas/src/PagedLots.cs`)
stays in place until the fix below is merged. Stopped here on purpose: the fix as specified needs native RE and a
design choice by Rodney (section 4).

## 1. What EA does with inventories

| # | Finding | Tag |
|---|---|---|
| 1 | Destroying a container destroys its contents: `GameObject.Dispose` disposes every object component; `InventoryComponent.Dispose` calls `Inventory.Dispose`, which calls `DestroyItems()` = `item.Object.Destroy()` for every item. | [verified] script DLL read; that the native destroy runs the managed `Dispose` is [inferred] |
| 2 | An item added to an inventory leaves the world: `RemoveItemFromWorld` = `UnParent`, `RemoveFromWorld`, position `Vector3.OutOfWorld`. This is why contents are not in the native lot vector (`lot+0x14..0x18`). | [verified] call sequence; the vector removal is [inferred] |
| 3 | In a world save, contents are saved in object groups without a lot record and point at their container's `Inventory` record (docs/013 V-013-5). | [verified] (docs/013) |
| 4 | EA has no per-lot unload of an inactive lot in TS3: every lot's objects stay resident until world quit. "What EA does on lot unload" therefore reduces to rows 1 and 3. | [inferred] (no unload path found in the script DLLs; native not searched) |
| 5 | `GameObject.LotCurrent` is a cached field (`mLotCurrent`) set by `InternalOnSetLotCurrent`; nothing in `RemoveFromWorld` resets it, so contents keep their container's lot. That is why `Seed` treats them as page objects (no token). | [inferred] from the script read and the PR #14 diagnosis |

## 2. Root cause of the SV dense-lot failure (rerun1-1204, own2, Condor Museum Lofts)

- `p1 in: objects in the lot vector 0 -> 167 (page 167)` right after page-in, but `verify` later found 169: the two
  extras (`ComputerLaptop`, `UberBoxPedestal`) entered the lot vector **during the 142 init ticks** after page-in, not
  from the page's object list [verified, atlas.log].
- docs/007 §1 row 6: a plain game object has no group affinity, so the page writer follows the container's
  `Inventory -> InventoryItem.mObject` and writes each content object **inline** as a script record. Its native object
  is not in the page's object list (only the lot vector is, row 8), so page-in creates a managed copy that no native
  object binds to [inferred from rows 6 and 8].
- After page-in, `Inventory.PostLoad`/`FixMyDataStructure` and NRaas ErrorTrap meet those unbound copies: "Bogus
  Inventory Item dropped", and items put back into the world land on the lot (the two extras) [inferred].

## 3. Page set (the one rule every step must use)

page set = native lot vector
         + every object whose `ItemComp.InventoryParent.Owner` is in the page set (recursively: a box in a box)
         + every object whose parent chain ends in the page set
         + every non-Sim object with `LotCurrent == lot` (row 5)
         - anything in a household Sim's inventory or held by a household Sim, the household's shared inventories,
           and anything of unknown scope (stays live, never paged: not part of the lot).

Seed (tokens), drop, census, the id-clash guard and verify must all read this set; today only Seed's test is close
to it and the other four read the lot vector.

## 4. Two ways to carry the gap objects (decision for Rodney)

**A. Page carries them, drop destroys them (as asked).** Native work, not small:
1. RE (Steam 1.67): an id -> native object lookup; confirm the lot save `0xC6F520` reads `lot+0x14..0x18` directly.
2. `OutWrite`: write the gap objects' native records too (temporarily extended lot vector around the `+0x28` call,
   or a second object-list resource written through `0x939220`).
3. Page-in (EA path `0xC70320` and loader A `loadera.inl`): they come back in the lot vector with their saved ids;
   then `RemoveFromWorld` each so the native state equals vanilla (contents outside the vector); loader A's
   park/release counts and the census expect page set, not vector.
4. Drop: destroy containers only; contents go through EA's own cascade (row 1); count them against the page set.
5. Cost: about 3-5 h of build plus 2 game runs (SV dense lot, then a lot with nested inventories). Risk: scene add of
   out-of-world objects, loader A changes, the next world save's group layout.

**B. Contents stay resident, the page refers to them (docs/011 §1 already says "inventories stay resident in every
case").** Managed only:
1. Seed: gap objects get object tokens like any outside object.
2. Drop: before destroying a container, detach its `Inventory` (the old container dies anyway) so EA's cascade does
   not destroy the contents; contents stay out of the world, alive, on the lot.
3. Page-in: the container's `InventoryItem.mObject` resolves through the token to the same live object; set each
   content's `ItemComp.InventoryParent` to the new `Inventory`.
4. Census/verify: page set (vector + contents); census equal by construction, no duplicate possible.
5. Cost: about 1-2 h plus 1 game run. Memory: contents stay resident (out-of-world objects, small).

Both remove the PR #14 refusal. A matches the brief; B is smaller and matches docs/011. Recommended: B now, A only if
a measurement shows resident contents cost real memory.

## 5. Self-tests either way

- union rule (pure core, offline): vector + inventory children + parented children + LotCurrent-only, household
  inventory and Sim-held objects excluded, unknown owner excluded;
- in game (queue `atlas-stream-reader-diag-rerun3-1204`, not written yet: it needs the build): dense lot out, drop,
  loadA, verify census equal with every container's inventory count equal before and after, no `Bogus Inventory`
  line in the NRaas log, household inventory counts unchanged.
