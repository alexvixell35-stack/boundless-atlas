using System;
using System.Collections.Generic;
using Atlas;

// Offline self-check of route-aware paging (mods/atlas/src/RouteAwareCore.cs). Checks the rules, not EA's route manager:
// whether EA's impassable footprint makes a running route go around is for the in-game queue.
static class RouteAwareTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    // a 20 x 20 m lot at (100..120, 100..120)
    static readonly float[] Xs = { 100f, 120f, 120f, 100f }, Zs = { 100f, 100f, 120f, 120f };

    // a straight path from (x0, z0) to (x1, z1), sampled every 4 m (index 0 = the Sim, last = the end)
    static int Path(float x0, float z0, float x1, float z1, out float[] px, out float[] pz)
    {
        float len = (float)Math.Sqrt((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
        int k = Math.Max(2, (int)Math.Ceiling(len / 4f) + 1);
        px = new float[k]; pz = new float[k];
        for (int i = 0; i < k; i++) { float t = i / (float)(k - 1); px[i] = x0 + (x1 - x0) * t; pz[i] = z0 + (z1 - z0) * t; }
        return k;
    }
    static int Cls(float x0, float z0, float x1, float z1, bool destObj)
    {
        float[] px, pz; int k = Path(x0, z0, x1, z1, out px, out pz);
        return RouteAwareCore.Classify(px, pz, k, Xs, Zs, destObj);
    }

    static void Classification()
    {
        Chk(Cls(50, 110, 110, 110, false) == RouteAwareCore.kTarget, "route ending on the lot = target");
        Chk(Cls(50, 50, 60, 60, true) == RouteAwareCore.kTarget, "destination object on the lot = target, wherever the path ends");
        Chk(Cls(50, 110, 170, 110, false) == RouteAwareCore.kThrough, "route crossing the lot = through");
        Chk(Cls(50, 90, 170, 90, false) == RouteAwareCore.kNone, "route passing 10 m south = none");
        Chk(Cls(110, 110, 170, 110, false) == RouteAwareCore.kNone, "route starting on the lot and leaving it: the start sample is not a crossing");
        Chk(Cls(50, 50, 60, 60, false) == RouteAwareCore.kNone, "far route = none (distance is no longer a reason)");
        Chk(RouteAwareCore.Classify(null, null, 0, Xs, Zs, false) == RouteAwareCore.kUnknown, "no path = unknown");
        // a route around the lot (an L along its outside) is none: what a replan with the mark live must give
        float[] px = { 50, 98, 98, 170 }, pz = { 110, 98, 122, 122 };
        Chk(RouteAwareCore.Classify(px, pz, 4, Xs, Zs, false) == RouteAwareCore.kNone, "a route around the lot = none");
    }

    static void Decisions()
    {
        int T = RouteAwareCore.kThrough, G = RouteAwareCore.kTarget, N = RouteAwareCore.kNone, U = RouteAwareCore.kUnknown;
        Chk(RouteAwareCore.Decide(new int[0], new bool[0], true) == null, "no routes: page");
        Chk(RouteAwareCore.Decide(new int[] { N, N }, new bool[] { true, true }, true) == null, "only unrelated routes: page");
        Chk(RouteAwareCore.Decide(new int[] { N, T }, new bool[] { true, true }, true) == null, "through with a way around: page (the Sim goes around)");
        Chk(RouteAwareCore.Decide(new int[] { T }, new bool[] { false }, true) != null, "through with no way around: defer");
        Chk(RouteAwareCore.Decide(new int[] { N, G }, new bool[] { true, true }, true) != null, "a route targets the lot: defer");
        Chk(RouteAwareCore.Decide(new int[] { U }, new bool[] { true }, true) != null, "unknown route state: defer (safety net)");
        // household Sims (Rodney 2026-12-04): a non-destination lot is routed around like an NPC's; the decision takes no
        // scope, so a household through route with a way around pages and one with none defers, the same as an NPC's
        int hhThroughAround = Cls(50, 110, 170, 110, false);
        Chk(RouteAwareCore.Decide(new int[] { hhThroughAround }, new bool[] { true }, true) == null, "household Sim passing through a non-destination lot: goes around, lot pages");
        Chk(RouteAwareCore.Decide(new int[] { hhThroughAround }, new bool[] { false }, true) != null, "household Sim with no way around: defer, never stranded");
        Chk(RouteAwareCore.Decide(new int[] { Cls(50, 110, 110, 110, false) }, new bool[] { true }, true) != null, "household Sim heading to the lot: never paged out while it heads there");
        // the mark is refused (EA's route manager said no, or no owner point): a through route never pages out
        Chk(RouteAwareCore.Decide(new int[] { T }, new bool[] { true }, false) != null, "mark refused, through route: page-out deferred");
        Chk(RouteAwareCore.Decide(new int[] { N, T }, new bool[] { true, true }, false).IndexOf("mark is not live") >= 0, "mark refused: the deferral names the mark");
        Chk(RouteAwareCore.Decide(new int[] { N, N }, new bool[] { true, true }, false) == null, "mark refused, no through route: page");
        Chk(RouteAwareCore.Decide(new int[] { hhThroughAround }, new bool[] { true }, false) != null, "household through route, mark refused: deferred, never paged under it");
        // household destination always wins, whatever the mark did (job atlas-p1-ra-hh-target, 2026-12-04)
        int hhTarget = Cls(50, 110, 110, 110, false);
        Chk(RouteAwareCore.Decide(new int[] { hhTarget }, new bool[] { true }, false) == "a route targets the lot", "household Sim heading to the lot, mark refused: deferred as target");
        Chk(RouteAwareCore.Decide(new int[] { hhTarget }, new bool[] { true }, true) == "a route targets the lot", "household Sim heading to the lot, mark live: still deferred as target");
        Chk(RouteAwareCore.Decide(new int[] { RouteAwareCore.kThrough, hhTarget }, new bool[] { true, true }, true) == "a route targets the lot", "a through route never hides a household target");
    }

    static void Shape()
    {
        // corners in any order (a lot's Corners come in its own order): the ring is the 4 corners in angle order
        float[] xs = { 120f, 100f, 100f, 120f }, zs = { 120f, 100f, 120f, 100f }, rx, rz;
        Chk(RouteAwareCore.Ring(xs, zs, out rx, out rz) && rx.Length == 4, "ring of 4 points");
        double area = 0; bool corners = true;
        for (int i = 0; i < 4; i++)
        {
            int j = (i + 1) % 4; area += rx[i] * rz[j] - rx[j] * rz[i];
            bool hit = false; for (int k = 0; k < 4; k++) if (xs[k] == rx[i] && zs[k] == rz[i]) hit = true;
            corners &= hit;
        }
        Chk(corners, "ring points are exactly the lot's corners");
        Chk(Math.Abs(Math.Abs(area / 2) - 400) < 0.01, "ring is simple (not a bow tie): area of the 20 x 20 lot");
        Chk(area > 0, "ring winds one way (angle order)");
        // a rotated lot (45 degrees)
        float[] rxs = { 110f, 124.142f, 110f, 95.858f }, rzs = { 95.858f, 110f, 124.142f, 110f };
        Chk(RouteAwareCore.Ring(rzs, rxs, out rx, out rz), "rotated lot ring");
        Chk(!RouteAwareCore.Ring(new float[3], new float[3], out rx, out rz), "not 4 corners: no ring");
        // owner points: every candidate is off the lot, about kOwnerOutM from its corner
        float[] ox = new float[4], oz = new float[4];
        RouteAwareCore.OwnerCandidates(Xs, Zs, ox, oz);
        bool off = true;
        for (int i = 0; i < 4; i++) off &= LotFootprint.RectDist(Xs, Zs, ox[i], oz[i]) > 0.5f;
        Chk(off, "the mark's owner stands off the lot (never in its object vector)");
        Chk(Math.Abs(Math.Sqrt((ox[0] - Xs[0]) * (ox[0] - Xs[0]) + (oz[0] - Zs[0]) * (oz[0] - Zs[0])) - RouteAwareCore.kOwnerOutM) < 0.01, "owner kOwnerOutM from its corner");
    }

    static void Marks()
    {
        RouteAwareCore.Marks m = new RouteAwareCore.Marks();
        List<ulong> add = new List<ulong>(), rem = new List<ulong>();
        List<ulong> want = new List<ulong> { 1, 2, 3 }, none = new List<ulong>();
        m.Plan(want, none, add, rem);
        Chk(add.Count == 3 && rem.Count == 0, "plan marks every wanted lot");
        foreach (ulong l in add) m.Add(l);
        Chk(m.Count == 3 && m.Has(2), "marked");
        m.Plan(want, none, add, rem);
        Chk(add.Count == 0 && rem.Count == 0, "plan is idempotent");
        // page-in of lot 2: no longer wanted, its mark goes (restore)
        want.Remove(2);
        m.Plan(want, none, add, rem);
        Chk(rem.Count == 1 && rem[0] == 2 && add.Count == 0, "page-in restores routability of exactly that lot");
        foreach (ulong l in rem) m.Drop(l);
        Chk(!m.Has(2) && m.Count == 2, "restored");
        // a route needs lot 3 (no way around): left routable while needed, marked again once not needed
        List<ulong> needed = new List<ulong> { 3 };
        m.Plan(want, needed, add, rem);
        Chk(rem.Count == 1 && rem[0] == 3, "a needed lot is unmarked");
        foreach (ulong l in rem) m.Drop(l);
        m.Plan(want, needed, add, rem);
        Chk(add.Count == 0, "a needed lot is not marked again");
        m.Plan(want, none, add, rem);
        Chk(add.Count == 1 && add[0] == 3, "marked again once no route needs it");
        // bounded
        RouteAwareCore.Marks big = new RouteAwareCore.Marks();
        List<ulong> many = new List<ulong>();
        for (ulong l = 1; l <= 200; l++) many.Add(l);
        big.Plan(many, none, add, rem);
        Chk(add.Count == RouteAwareCore.kMaxMarks, "plan bounded by kMaxMarks");
        foreach (ulong l in add) big.Add(l);
        Chk(!big.Add(999) && big.Count == RouteAwareCore.kMaxMarks, "add bounded by kMaxMarks");
        Chk(!big.Add(0), "lot 0 is never marked");
        // quit: every mark is handed back for removal and none stays
        big.Clear(rem);
        Chk(rem.Count == RouteAwareCore.kMaxMarks && big.Count == 0, "quit leaves no marks");
        m.Clear(rem);
        Chk(m.Count == 0 && !m.Has(1), "quit leaves no marks (small)");
    }

    static void Deferral()
    {
        RouteAwareCore.Deferral d = new RouteAwareCore.Deferral();
        Chk(d.Step(0, false) == RouteAwareCore.kGo && d.Count == 0, "nothing blocks: go, no deferral counted");
        Chk(d.Step(1000, true) == RouteAwareCore.kWait && d.Active && d.Count == 1, "blocked: wait, one deferral");
        Chk(d.Step(1100, true) == RouteAwareCore.kWait && d.Count == 1, "retried, still the same deferral");
        Chk(d.Step(4000, false) == RouteAwareCore.kGo && !d.Active, "the blocking route ended: go");
        Chk(d.TotalMs == 3000 && d.MaxMs == 3000, "deferral ms counted");
        Chk(d.Step(10000, true) == RouteAwareCore.kWait, "second deferral");
        Chk(d.Step(10000 + RouteAwareCore.kMaxDeferMs, true) == RouteAwareCore.kGiveUp && d.GiveUps == 1 && !d.Active, "never an infinite wait: gives up at kMaxDeferMs");
        Chk(d.Count == 2 && d.MaxMs == RouteAwareCore.kMaxDeferMs, "counts after give-up");
        Chk(d.Step(int.MaxValue, true) == RouteAwareCore.kWait && d.Step(unchecked(int.MaxValue + 1000), false) == RouteAwareCore.kGo, "tick count wrap");
        Chk(d.TotalMs == 3000 + RouteAwareCore.kMaxDeferMs + 1000, "wrap measured as 1000 ms");
    }

    static int Main()
    {
        Classification(); Decisions(); Shape(); Marks(); Deferral();
        Console.WriteLine((fail == 0 ? "PASS" : "FAIL") + " routeaware self-check: " + (n - fail) + "/" + n);
        return fail == 0 ? 0 : 1;
    }
}
