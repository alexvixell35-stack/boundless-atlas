// MW-10, first piece: the slot table and the InSameSlot predicate (docs/049 §3.5; docs/handoff/mw-next-1204.md). Pure,
// offline-tested (tools/selftest/multiwindow). Every leakage hook of docs/049 (H1 LotManager picks, H2 services, H3 the
// road search wrapper, H4 meta autonomy, H5 opportunities, H6 inline sites, CanSeeObject) asks one question: may a decision
// made at point a see a candidate at point b? The table is an immutable snapshot of the live rectangles (locations and
// pockets) in EA metres, so a hook on any thread (s3's autonomy shadow worker) reads it without a lock.
//   true  = do not filter: no table or fewer than two slots (a single window is the vanilla town), a table of slots
//           that no masked slide has moved yet (MW-2: the rectangles still lie in one real world, may overlap, and
//           the lots between two of them are in no slot but really are near), a position that is
//           not a number (unknown: never filter on a guess), one slot holds both points, or neither point is in any slot
//           (nothing outside the windows is ours to separate).
//   false = one point is in a slot and the other is not in that slot.
// Household rule: the predicate has no household exemption on purpose (docs/049 §3.5): when the vanilla town lies in one
// window the candidate lists are unchanged for everyone. No hook calls it yet; the lot pager's distance rules do
// (PagedLots.SameSlot).
using System;

namespace Atlas
{
    public static class MwSameSlotCore
    {
        public const int kVersion = 1;

        public struct Entry
        {
            public int Id;
            public float X0, Z0, X1, Z1;   // live rectangle, EA metres, half open
            public bool Has(float x, float z) { return x >= X0 && x < X1 && z >= Z0 && z < Z1; }
        }

        public sealed class Table
        {
            readonly Entry[] mE;
            public readonly bool Moved;   // a masked slide has moved content into slots (the slide's per-cell table exists)
            public Table(Entry[] e, int n, bool moved) { mE = new Entry[n]; Array.Copy(e, mE, n); Moved = moved; }
            public int N { get { return mE.Length; } }
            public Entry this[int i] { get { return mE[i]; } }
        }

        // the first slot holding the point, 0 = none
        public static int SlotOf(Table t, float x, float z)
        {
            if (t == null) return 0;
            for (int i = 0; i < t.N; i++) if (t[i].Has(x, z)) return t[i].Id;
            return 0;
        }

        // H1 pick order (MwLotPicks): indices by distance, nearest first or farthest first, equal distances in list order
        // (EA's strict compare keeps the first of equals)
        public static int[] Order(float[] d, bool farthest)
        {
            int[] ix = new int[d.Length];
            for (int i = 0; i < ix.Length; i++) ix[i] = i;
            Array.Sort(ix, delegate(int a, int b)
            {
                int c = d[a].CompareTo(d[b]);
                if (farthest) c = -c;
                return c != 0 ? c : a.CompareTo(b);
            });
            return ix;
        }
        public static bool InSameSlot(Table t, float ax, float az, float bx, float bz)
        {
            if (t == null || t.N < 2 || !t.Moved) return true;
            if (float.IsNaN(ax) || float.IsNaN(az) || float.IsNaN(bx) || float.IsNaN(bz)) return true;
            bool any = false;
            for (int i = 0; i < t.N; i++)
            {
                bool a = t[i].Has(ax, az), b = t[i].Has(bx, bz);
                if (a && b) return true;
                any |= a || b;
            }
            return !any;
        }
    }
}
