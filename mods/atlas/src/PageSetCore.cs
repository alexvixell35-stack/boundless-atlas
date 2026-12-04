using System.Collections.Generic;

namespace Atlas
{
    // P1 page set (docs/handoff/p1-inventory-page-set-1204.md, option B "keep contents loaded"): the one rule Seed, drop,
    // census, the id clash guard and verify all read. Pure, offline-tested (tools/selftest/pageset).
    //
    // Paged = the native lot vector, exactly what EA's lot save writes and what the drop destroys. Slotted children in the
    // vector go with their parent's Destroy (EA's GameObject.Destroy destroys every containment-slot child [verified,
    // script read]) and come back from the page.
    // Kept live = everything else the drop would reach: the direct inventory contents of a paged container (EA's dispose
    // would destroy them: InventoryComponent.Dispose -> Inventory.Dispose -> DestroyItems [verified, script read]) and a
    // containment-slot child of a paged object that is not in the vector itself. Drop detaches them first; page-in hands
    // the same live objects back to the new container (token) and reattaches them. docs/011 §1: inventories stay resident.
    // Riding = reached only through a kept object (a box in a bookshelf, the box's own contents): untouched, the kept
    // object takes them along. Household = the chain meets a Sim or an owner of unknown scope: untouched, never paged.
    // Every class but Paged gets a token in the page, so nothing outside the vector is ever written inline.
    public sealed class PageNode
    {
        public bool InVector, IsSim;
        public ulong InvOwner;   // owner object id of the inventory this object is in, 0 none
        public ulong Parent;     // slot parent object id, 0 none
    }

    public static class PageSetCore
    {
        public const int kOutside = 0, kPaged = 1, kKeptInventory = 2, kKeptSlotted = 3, kRiding = 4, kHousehold = 5;
        public static readonly string[] kNames = { "outside", "paged", "kept inventory", "kept slotted", "riding", "household" };
        const int kMaxHops = 64;

        public static int Classify(ulong id, Dictionary<ulong, PageNode> nodes)
        {
            PageNode n;
            if (!nodes.TryGetValue(id, out n)) return kHousehold; // unknown scope counts as household
            if (n.InVector) return kPaged;
            if (n.IsSim) return kHousehold;
            PageNode cur = n;
            for (int hop = 0; hop < kMaxHops; hop++)
            {
                bool viaInv = cur.InvOwner != 0;
                ulong up = viaInv ? cur.InvOwner : cur.Parent;
                if (up == 0) return hop == 0 ? kOutside : kRiding; // chain ends without a paged object: not the drop's business
                PageNode u;
                if (!nodes.TryGetValue(up, out u) || u.IsSim) return kHousehold;
                if (u.InVector) return hop > 0 ? kRiding : viaInv ? kKeptInventory : kKeptSlotted;
                cur = u;
            }
            return kHousehold; // chain too long or a cycle: unknown scope
        }

        public static Dictionary<ulong, int> ClassifyAll(Dictionary<ulong, PageNode> nodes)
        {
            Dictionary<ulong, int> r = new Dictionary<ulong, int>();
            foreach (ulong id in nodes.Keys) r[id] = Classify(id, nodes);
            return r;
        }

        // the page writes an object inline only when the drop destroys it and EA's lot save writes its native object
        public static bool Token(int kind) { return kind != kPaged; }

        // one inventory slot of a kept item: "<container>:<stack>:<index>:<item>", sorted lists compare as the layout
        public static string Slot(ulong container, uint stack, int index, ulong item)
        {
            return container.ToString("X16") + ":" + stack + ":" + index + ":" + item.ToString("X16");
        }

        // lines in a and not in b (a multiset difference); empty both ways = equal
        public static List<string> Missing(List<string> a, List<string> b)
        {
            Dictionary<string, int> have = new Dictionary<string, int>();
            foreach (string s in b) { int c; have.TryGetValue(s, out c); have[s] = c + 1; }
            List<string> r = new List<string>();
            foreach (string s in a)
            {
                int c;
                if (have.TryGetValue(s, out c) && c > 0) { have[s] = c - 1; continue; }
                r.Add(s);
            }
            return r;
        }

        // Save gate (docs/071 order of work 1): the page is the only copy of a dropped lot's objects and it is session
        // data, so a save written while the lot is dropped holds the lot empty for good. True = refuse the save or the
        // trip. stage as in PagedLots (2 = dropped); loaderInFlight = loader A is paging the lot in, its save drain
        // finishes the lot before EA writes (docs/023 §9.10.1). A travel save cannot be refused: the trip gate
        // ("travel-start") refuses before it. parked = dropped lots whose cycle is parked (PagedLots.Park): each is empty
        // and nothing is paging it in, so any refuses.
        public const int kStageDropped = 2;
        public static bool SaveRefused(int stage, bool loaderInFlight, int parked) { return parked != 0 || (stage == kStageDropped && !loaderInFlight); }
    }
}
