using System.Collections.Generic;

namespace Atlas
{
    // Pure part of route-aware paging ([PagedLots] RouteAware=1, docs/020 §12; script half RouteAware.cs). No game types,
    // so tools/selftest/routeaware checks it offline.
    //
    // A routing Sim is classified against a lot by its own route (sampled path and end point), not by distance:
    //   target  - the route ends on the lot, or its destination object is on the lot: the page-out waits (deferral);
    //   through - the path crosses the lot: the lot is marked unroutable and the route goes around it (all Sims, household
    //             included, Rodney 2026-12-04); when no way around exists the page-out waits instead;
    //   none    - neither: no effect.
    // A routing Sim whose route is not known (started before the hooks, or unreadable) is unknown state: the page-out waits.
    public static class RouteAwareCore
    {
        public const int kNone = 0, kThrough = 1, kTarget = 2, kUnknown = 3;
        public const int kMaxDeferMs = 120000;   // a deferral never waits longer: then the page-out is refused (safety net)
        public const int kMaxMarks = 64;         // marks held at once (P1 page + born pending lots); more are left routable

        // px / pz: n path samples, index 0 = where the Sim stands, n - 1 = the route's end. xs / zs: the lot's corners.
        public static int Classify(float[] px, float[] pz, int n, float[] xs, float[] zs, bool destObjOnLot)
        {
            if (px == null || pz == null || n <= 0) return kUnknown;
            if (destObjOnLot || LotFootprint.RectDist(xs, zs, px[n - 1], pz[n - 1]) == 0f) return kTarget;
            int i = 1;
            while (i < n - 1 && LotFootprint.RectDist(xs, zs, px[i - 1], pz[i - 1]) == 0f) i++;   // a Sim on the lot first walks off it: no crossing
            for (; i < n - 1; i++) if (LotFootprint.RectDist(xs, zs, px[i], pz[i]) == 0f) return kThrough;
            return kNone;
        }

        // One page-out decision over every routing Sim's class (and, for `through`, whether a plan around the marked lot
        // succeeded). null = page it out; else the deferral reason.
        public static string Decide(int[] cls, bool[] aroundOk)
        {
            for (int i = 0; i < cls.Length; i++)
            {
                if (cls[i] == kTarget) return "a route targets the lot";
                if (cls[i] == kUnknown) return "a routing Sim's route is not known (unknown state)";
                if (cls[i] == kThrough && !aroundOk[i]) return "the lot is the only way through for a route";
            }
            return null;
        }

        // The marked set follows the wanted set (P1's page while written or dropped, born lots still empty), minus lots a
        // route needs (no way around: left routable, the gate holds and the lot pages in). Bounded by kMaxMarks.
        public sealed class Marks
        {
            readonly Dictionary<ulong, bool> mOn = new Dictionary<ulong, bool>();
            public int Count { get { return mOn.Count; } }
            public bool Has(ulong lot) { return mOn.ContainsKey(lot); }
            // what to change so the marks follow `want` minus `needed` (the caller applies each with Add / Drop)
            public void Plan(ICollection<ulong> want, ICollection<ulong> needed, List<ulong> add, List<ulong> remove)
            {
                add.Clear(); remove.Clear();
                foreach (ulong l in mOn.Keys) if (!want.Contains(l) || needed.Contains(l)) remove.Add(l);
                int room = kMaxMarks - mOn.Count + remove.Count;
                foreach (ulong l in want) if (l != 0 && !mOn.ContainsKey(l) && !needed.Contains(l) && add.Count < room) add.Add(l);
            }
            public bool Add(ulong lot) { if (lot == 0 || mOn.ContainsKey(lot) || mOn.Count >= kMaxMarks) return false; mOn[lot] = true; return true; }
            public void Drop(ulong lot) { mOn.Remove(lot); }
            public void Clear(List<ulong> remove) { remove.Clear(); remove.AddRange(mOn.Keys); mOn.Clear(); }
        }

        // One deferral at a time (P1 pages one lot): retried every step until the blocking routes end; never longer than
        // kMaxDeferMs. Counters for the quit line and the harness.
        public const int kWait = 0, kGo = 1, kGiveUp = 2;
        public sealed class Deferral
        {
            public int Count, GiveUps; public long TotalMs; public int MaxMs;
            int mT0 = -1, mLast;
            public bool Active { get { return mT0 >= 0; } }
            public int Step(int now, bool blocked)
            {
                if (!blocked)
                {
                    if (mT0 >= 0) End(now);
                    return kGo;
                }
                if (mT0 < 0) { mT0 = now; mLast = now; Count++; }
                mLast = now;
                if (unchecked(now - mT0) >= kMaxDeferMs) { End(now); GiveUps++; return kGiveUp; }
                return kWait;
            }
            void End(int now) { int ms = System.Math.Max(0, unchecked(now - mT0)); TotalMs += ms; if (ms > MaxMs) MaxMs = ms; mT0 = -1; }
            public void Reset() { mT0 = -1; }
        }
    }
}
