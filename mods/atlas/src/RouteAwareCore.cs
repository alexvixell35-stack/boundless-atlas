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
        // markLive: the lot's route mark is in EA's route manager now. A through route (Sim or vehicle) never pages out
        // without it: a refused mark defers like no way around (the deferral's kMaxDeferMs cap, then the safety net).
        public static string Decide(int[] cls, bool[] aroundOk, bool markLive)
        {
            for (int i = 0; i < cls.Length; i++)
            {
                if (cls[i] == kTarget) return "a route targets the lot";
                if (cls[i] == kUnknown) return "a routing Sim's route is not known (unknown state)";
                if (cls[i] == kThrough && !markLive) return "a route goes through the lot and its mark is not live";
                if (cls[i] == kThrough && !aroundOk[i]) return "the lot is the only way through for a route";
            }
            return null;
        }

        // The mark's shape: the lot's 4 corners as a point ring in angle order round their centre (EA's footprints are
        // point rings). rx / rz: the ring; returns false when the corners are not 4.
        public static bool Ring(float[] xs, float[] zs, out float[] rx, out float[] rz)
        {
            rx = rz = null;
            if (xs == null || zs == null || xs.Length != 4 || zs.Length != 4) return false;
            float cx = (xs[0] + xs[1] + xs[2] + xs[3]) / 4f, cz = (zs[0] + zs[1] + zs[2] + zs[3]) / 4f;
            int[] o = { 0, 1, 2, 3 };
            double[] a = new double[4];
            for (int i = 0; i < 4; i++) a[i] = System.Math.Atan2(zs[i] - cz, xs[i] - cx);
            System.Array.Sort(a, o);
            rx = new float[4]; rz = new float[4];
            for (int i = 0; i < 4; i++) { rx[i] = xs[o[i]]; rz[i] = zs[o[i]]; }
            return true;
        }

        // Where the mark's owner object stands: EA's route manager takes a footprint only for an object with a footprint
        // component (a hidden DynamicSlot, as EA's DynamicRegionBase does; a Lot's own id is refused). The owner stands
        // just outside the lot, so it is never in the lot's object vector (P1's census, page file and drop stay exact).
        // Candidates: each corner pushed kOwnerOutM outward along the centre -> corner diagonal; the caller takes the
        // first one that is on no lot.
        public const float kOwnerOutM = 1.5f;
        public static void OwnerCandidates(float[] xs, float[] zs, float[] ox, float[] oz)
        {
            float cx = (xs[0] + xs[1] + xs[2] + xs[3]) / 4f, cz = (zs[0] + zs[1] + zs[2] + zs[3]) / 4f;
            for (int i = 0; i < 4; i++)
            {
                float dx = xs[i] - cx, dz = zs[i] - cz, len = (float)System.Math.Sqrt(dx * dx + dz * dz);
                if (len < 0.01f) { dx = 1f; dz = 0f; len = 1f; }
                ox[i] = xs[i] + dx / len * kOwnerOutM; oz[i] = zs[i] + dz / len * kOwnerOutM;
            }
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
