using System;
using Atlas;

// Offline check of the long-route leg rule (mods/atlas/src/LongRouteCore.cs, docs/046 §4.10). The world is a strip of
// 512 m tiles along x; the window is 2048 m and slides in whole tiles. No game types, no state.
static class LongRouteTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    const float W = 2048f;
    static LongRouteCore.Leg P(float[] hops, float simX, float simZ, float goalX, float goalZ, float ox, float oz)
    {
        return LongRouteCore.Pick(hops, hops == null ? 0 : hops.Length / 2, simX, simZ, goalX, goalZ, ox, oz, W, W);
    }
    static bool Is(LongRouteCore.Leg l, int kind, int hop, float x, float z) { return l.Kind == kind && l.Hop == hop && l.X == x && l.Z == z; }

    static LongRouteDriveCore.Step N(LongRouteDriveCore.Trip t, bool queued, float simX, float simZ, int rc, float[] hops, float ox, long now)
    {
        return LongRouteDriveCore.Next(t, queued, simX, simZ, rc, hops, hops == null ? 0 : hops.Length / 2, ox, 0, W, W, now);
    }
    static bool Push(LongRouteDriveCore.Step s, float x, float z, bool final) { return s.Act == LongRouteDriveCore.kPush && s.X == x && s.Z == z && s.Final == final; }
    static bool End(LongRouteDriveCore.Step s, string why) { return s.Act == LongRouteDriveCore.kEnd && s.Why == why; }
    static LongRouteDriveCore.Trip T(float gx, float gz) { LongRouteDriveCore.Trip t = new LongRouteDriveCore.Trip(); t.GoalX = gx; t.GoalZ = gz; return t; }

    // the trip rule (docs/046 §4.11): one walk from (200, 1000) to (5000, 1000) with the window sliding under it
    static void Drive(float[] east, float[] fresh)
    {
        const int ok = 1;   // any answer of 0 or more is a corridor
        LongRouteDriveCore.Trip t = T(5000, 1000);
        Chk(Push(N(t, false, 200, 1000, ok, east, 0, 0), 1900, 1000, false) && t.InFlight && t.Legs == 1, "trip: first leg pushed");
        Chk(N(t, true, 900, 1000, ok, east, 0, 500).Act == LongRouteDriveCore.kIdle && t.Legs == 1, "trip: EA is routing, nothing pushed");
        Chk(Push(N(t, false, 1900, 1000, ok, east, 0, 1000), 2048, 1000, false) && t.Legs == 2, "trip: at the leg point, next is the window-side entrance");
        Chk(N(t, false, 2048, 1000, ok, east, 0, 2000).Act == LongRouteDriveCore.kIdle && !t.InFlight && t.WaitSince == 2000, "trip: on the edge, waiting for the slide");
        Chk(N(t, false, 2048, 1000, ok, east, 0, 2000 + LongRouteDriveCore.kWaitMs).Act == LongRouteDriveCore.kIdle, "trip: still waiting at the limit");
        Chk(Push(N(t, false, 2048, 1000, ok, fresh, 1024, 50000), 1536, 1000, false) && t.Legs == 3 && t.WaitSince == -1, "trip: the window slid, next leg in the new frame");
        Chk(Push(N(t, false, 2560, 1000, ok, new float[] { 2560, 1000, 3072, 1000, 3584, 1000 }, 1024, 60000), 2048, 1000, false), "trip: arrival is tested in world metres (2560), then the edge of the slid window");
        Chk(Push(N(t, false, 3072, 1000, ok, new float[] { 3072, 1000, 3584, 1000 }, 3072, 70000), 1928, 1000, true) && t.Final, "trip: the goal is in the window: EA's own plan to the goal");
        Chk(N(t, true, 4000, 1000, ok, null, 3072, 71000).Act == LongRouteDriveCore.kIdle, "trip: final plan running");
        Chk(End(N(t, false, 4998, 1001, ok, null, 3072, 80000), "arrived"), "trip: arrived at the goal");

        // a go-here that ends short is EA's failure or the player's cancel: the trip ends, nothing is pushed again
        t = T(5000, 1000);
        N(t, false, 200, 1000, ok, east, 0, 0);
        Chk(End(N(t, false, 700, 1000, ok, east, 0, 1000), "leg-ended-short") && !t.InFlight, "trip: a leg that ended short ends the trip (no retry over a cancel)");
        t = T(1500, 1000);
        Chk(Push(N(t, false, 200, 1000, -2, null, 0, 0), 1500, 1000, true), "trip: a goal in the window needs no corridor");
        Chk(End(N(t, false, 900, 1000, -2, null, 0, 1000), "final-ended-short"), "trip: a final plan that ended short is not an arrival");
        t = T(5000, 1000);
        N(t, false, 200, 1000, ok, east, 0, 0);
        Chk(End(N(t, false, float.NaN, 1000, ok, east, 0, 1000), "leg-ended-short"), "trip: an unreadable position is not an arrival");

        // waiting has an end; a slide restarts the clock
        t = T(5000, 1000);
        float[] edge = { 2048, 1000, 2560, 1000 };
        Chk(N(t, false, 2048, 1000, ok, edge, 0, 1000).Act == LongRouteDriveCore.kIdle, "trip: starts on the edge: wait");
        Chk(End(N(t, false, 2048, 1000, ok, edge, 0, 1001 + LongRouteDriveCore.kWaitMs), "slide-timeout"), "trip: no slide within the limit: ends");
        t = T(9000, 1000);
        float[] edge2 = { 2048, 1000, 2060, 1000, 2560, 1000 };
        N(t, false, 2048, 1000, ok, edge2, 0, 1000);
        Chk(N(t, false, 2048, 1000, ok, new float[] { 2048, 1000, 2560, 1000 }, -512, 100000).Act == LongRouteDriveCore.kIdle && t.WaitSince == 100000, "trip: the window moved while waiting: the clock restarts");

        // no answer, no corridor, too many legs, no trip
        t = T(5000, 1000);
        Chk(End(N(t, false, 200, 1000, -3, east, 0, 0), "route-refused") && t.Legs == 0, "trip: a refused call never uses the hops left in the buffer");
        Chk(End(N(T(5000, 1000), false, 200, 1000, ok, new float[0], 0, 0), "no-corridor"), "trip: no corridor: ends, EA's result stands");
        t = T(5000, 1000); t.Legs = LongRouteDriveCore.kMaxLegs;
        Chk(End(N(t, false, 200, 1000, ok, east, 0, 0), "too-many-legs"), "trip: leg cap");
        Chk(End(LongRouteDriveCore.Next(null, false, 0, 0, ok, east, 6, 0, 0, W, W, 0), "no-trip"), "trip: none");
    }

    // the auto-start rule (docs/046 §4.12): which of EA's plan requests opens a trip
    static void Auto()
    {
        const int pass = LongRouteAutoCore.kPass, npc = LongRouteAutoCore.kNpc, same = LongRouteAutoCore.kSame, start = LongRouteAutoCore.kStart;
        Chk(!LongRouteAutoCore.Far(0, 0, W, W) && !LongRouteAutoCore.Far(1000, 1000, W, W) && !LongRouteAutoCore.Far(W, W, W, W), "auto: in the window, its edge lines included: not far (as Pick's direct)");
        Chk(LongRouteAutoCore.Far(W + 0.5f, 10, W, W) && LongRouteAutoCore.Far(10, W + 0.5f, W, W), "auto: past the east or the north edge: far");
        Chk(LongRouteAutoCore.Far(-0.5f, 10, W, W) && LongRouteAutoCore.Far(10, -0.5f, W, W), "auto: past the west or the south edge: far");
        Chk(!LongRouteAutoCore.Far(float.NaN, 10, W, W) && !LongRouteAutoCore.Far(10, float.PositiveInfinity, W, W) && !LongRouteAutoCore.Far(5000, 10, float.NaN, W), "auto: bad numbers are never far");
        Chk(!LongRouteAutoCore.Far(5000, 10, 0, W) && !LongRouteAutoCore.Far(5000, 10, W, -1), "auto: an empty window (no world) makes nothing far");
        Chk(LongRouteAutoCore.Far(5000, 10, 4096, 4096) && !LongRouteAutoCore.Far(4000, 10, 4096, 4096) && LongRouteAutoCore.Far(300, 10, 256, 256), "auto: the window size is the one read, not 2048");

        Chk(LongRouteAutoCore.Decide(true, true, true, false, 0, 0, 5000, 1000) == start, "auto: household Sim, far goal, no trip: start");
        Chk(LongRouteAutoCore.Decide(false, true, true, false, 0, 0, 1000, 1000) == pass, "auto: a goal in the window is EA's alone");
        Chk(LongRouteAutoCore.Decide(true, false, true, false, 0, 0, 5000, 1000) == pass, "auto: a follower that is no Sim (car, boat): pass");
        Chk(LongRouteAutoCore.Decide(true, true, false, false, 0, 0, 5000, 1000) == npc, "auto: an NPC's far goal is refused");
        Chk(LongRouteAutoCore.Decide(true, true, false, true, 5000, 1000, 5000, 1000) == npc, "auto: an NPC with a trip left over is still refused");
        Chk(LongRouteAutoCore.Decide(true, true, true, true, 5000, 1000, 5002, 1001) == same, "auto: the open trip already goes there (within the reached distance)");
        Chk(LongRouteAutoCore.Decide(true, true, true, true, 5000, 1000, 5005, 1000) == start, "auto: another far goal replaces the trip");
        Chk(LongRouteAutoCore.Decide(true, true, true, false, 0, 0, -1, 1) == start, "auto: no trip: the trip fields are not read");
        Chk(LongRouteAutoCore.Decide(true, true, true, true, float.NaN, 1000, 5000, 1000) == start, "auto: a trip with an unreadable goal is not the same");
        Chk(LongRouteAutoCore.Decide(true, true, true, false, 0, 0, float.NaN, 1000) == pass && LongRouteAutoCore.Decide(true, true, true, false, 0, 0, 5000, float.NegativeInfinity) == pass, "auto: an unreadable goal opens nothing");
    }

    static int Main()
    {
        // a trip east along z = 1000 from (200, 1000) to (5000, 1000): entrances on every tile border, the last ones outside
        float[] east = { 1000, 1000, 1900, 1000, 2000, 1000, 2048, 1000, 2560, 1000, 3072, 1000 };

        // the goal inside the window: EA's own plan, whatever the hops say
        Chk(Is(P(east, 200, 1000, 1500, 1600, 0, 0), LongRouteCore.kDirect, -1, 1500, 1600), "goal in the window: direct, EA's plan");
        Chk(Is(P(null, 200, 1000, 1500, 1600, 0, 0), LongRouteCore.kDirect, -1, 1500, 1600), "direct needs no corridor");
        Chk(Is(P(east, 1200, 1000, 1500, 1600, 1024, 1024), LongRouteCore.kDirect, -1, 476, 576), "direct goal handed over in the window frame");
        Chk(P(east, 200, 1000, 2048, 0, 0, 0).Kind == LongRouteCore.kDirect && P(east, 200, 1000, 2048.5f, 0, 0, 0).Kind != LongRouteCore.kDirect, "the window's edge line is inside, past it is not");

        // the goal outside: the last hop of the first run in the window that sits a margin (3 chunks, 96 m) inside
        Chk(Is(P(east, 200, 1000, 5000, 1000, 0, 0), LongRouteCore.kLeg, 1, 1900, 1000), "leg to the last hop a margin inside (1900 of 1952)");
        Chk(LongRouteCore.kMarginChunks * LongRouteCore.kChunkM == 96f, "margin is 3 routing chunks");
        float[] onLine = { 1000, 1000, 1952, 1000, 1953, 1000, 2560, 1000 };
        Chk(Is(P(onLine, 200, 1000, 5000, 1000, 0, 0), LongRouteCore.kLeg, 1, 1952, 1000), "a hop on the margin line counts, one metre past it does not");

        // arrived at that hop: the hops ahead are in the window but inside the margin: go to the window-side entrance
        Chk(Is(P(east, 1900, 1000, 5000, 1000, 0, 0), LongRouteCore.kEdge, 3, 2048, 1000), "at the leg hop: edge, the last hop in the window");
        Chk(Is(P(east, 1903, 1002, 5000, 1000, 0, 0), LongRouteCore.kEdge, 3, 2048, 1000), "within the reached distance of the hop counts as there");
        Chk(Is(P(east, 1905, 1000, 5000, 1000, 0, 0), LongRouteCore.kLeg, 1, 1900, 1000), "5 m short of the hop: not there yet, same leg");

        // on the last hop in the window: wait for the slide; the Sim is never sent past the window
        Chk(Is(P(east, 2048, 1000, 5000, 1000, 0, 0), LongRouteCore.kWait, -1, 0, 0), "on the window-side entrance: wait");

        // the window slid +1024 m: the same trip goes on, coordinates in the new window frame
        float[] fresh = { 2048, 1000, 2560, 1000, 3072, 1000, 3584, 1000 };   // a new query from the Sim's spot
        Chk(Is(P(fresh, 2048, 1000, 5000, 1000, 1024, 0), LongRouteCore.kLeg, 1, 1536, 1000), "after the slide: next leg, window frame (2560 - 1024)");
        Chk(Is(P(east, 2048, 1000, 5000, 1000, 1024, 0), LongRouteCore.kLeg, 4, 1536, 1000), "an answer kept from the earlier leg gives the same point");
        Chk(Is(P(fresh, 2048, 1000, 5000, 1000, 2048, 0), LongRouteCore.kLeg, 3, 1536, 1000), "a larger slide: a later hop (3584 of the window 2048..4096)");

        // the goal comes into the window: direct again
        Chk(P(fresh, 3072, 1000, 5000, 1000, 3072, 0).Kind == LongRouteCore.kDirect, "goal inside after the last slide: direct");

        // a corridor that leaves the window and comes back: only the run before the exit is this leg
        float[] back = { 1000, 1000, 2100, 1000, 1500, 1500, 1500, 3000 };
        Chk(Is(P(back, 200, 1000, 1500, 5000, 0, 0), LongRouteCore.kLeg, 0, 1000, 1000), "re-entry after an exit is not used");

        // west and north, a window that does not start at 0
        float[] west = { 2500, 2500, 2100, 2500, 2048, 2500, 1536, 2500 };
        Chk(Is(P(west, 3000, 2500, 100, 2500, 2048, 2048), LongRouteCore.kLeg, 0, 452, 452), "west: last hop a margin inside the west edge");
        Chk(Is(P(west, 2500, 2500, 100, 2500, 2048, 2048), LongRouteCore.kEdge, 2, 0, 452), "west: then the entrance on the west edge");

        // nothing usable: EA's own result stands, the Sim is never told to wait away from the edge
        Chk(P(new float[0], 200, 1000, 5000, 1000, 0, 0).Kind == LongRouteCore.kNone, "no hops, goal outside: none");
        Chk(P(new float[] { 2560, 1000, 3072, 1000 }, 200, 1000, 5000, 1000, 0, 0).Kind == LongRouteCore.kNone, "first hop already outside and none reached: none, not wait");
        Chk(P(new float[] { 1000, 1000, float.NaN, 1000 }, 200, 1000, 5000, 1000, 0, 0).Kind == LongRouteCore.kNone, "a NaN hop: none");
        Chk(P(new float[] { 1000, 1000, 2560, float.PositiveInfinity }, 200, 1000, 5000, 1000, 0, 0).Kind == LongRouteCore.kNone, "an infinite hop past the exit: none (damaged answer)");
        Chk(P(east, float.NaN, 1000, 5000, 1000, 0, 0).Kind == LongRouteCore.kNone && P(east, 200, 1000, 5000, float.NaN, 0, 0).Kind == LongRouteCore.kNone, "NaN Sim or goal: none");
        Chk(P(east, 200, 1000, 5000, 1000, float.NaN, 0).Kind == LongRouteCore.kNone, "NaN window: none");
        Chk(LongRouteCore.Pick(east, 6, 200, 1000, 5000, 1000, 0, 0, 0, W).Kind == LongRouteCore.kNone && LongRouteCore.Pick(east, 6, 200, 1000, 5000, 1000, 0, 0, W, -1).Kind == LongRouteCore.kNone, "empty window: none");
        Chk(LongRouteCore.Pick(east, 6, 200, 1000, 0, 500, 0, 0, 0, W).Kind == LongRouteCore.kNone, "a goal on the line of an empty window is not in it: none, not direct");
        float[] twin = { 1000, 1000, 1900, 1000, 1902, 1000, 2048, 1000, 2560, 1000 };
        Chk(Is(P(twin, 1901, 1000, 5000, 1000, 0, 0), LongRouteCore.kEdge, 3, 2048, 1000), "two entrances within reach: both are behind the Sim");
        Chk(LongRouteCore.Pick(east, 7, 200, 1000, 5000, 1000, 0, 0, W, W).Kind == LongRouteCore.kNone, "count past the array: none");
        Chk(LongRouteCore.Pick(east, -1, 200, 1000, 5000, 1000, 0, 0, W, W).Kind == LongRouteCore.kNone, "negative count: none");
        Chk(LongRouteCore.Pick(new float[2 * 65], 65, 200, 1000, 5000, 1000, 0, 0, W, W).Kind == LongRouteCore.kNone, "more hops than one answer holds: none");
        Chk(LongRouteCore.Pick(new float[] { 90, 90 }, 1, 10, 10, 5000, 90, 0, 0, 192, 192).Kind == LongRouteCore.kNone, "a window no larger than two margins: none");

        // any window size: nothing depends on 2048
        float[] big = { 4000, 4000, 16000, 4000, 16300, 4000, 16384, 4000, 17000, 4000 };
        Chk(Is(LongRouteCore.Pick(big, 5, 100, 4000, 30000, 4000, 0, 0, 16384, 16384), LongRouteCore.kLeg, 1, 16000, 4000), "a 16384 m window: same rule");

        // same input, same answer
        LongRouteCore.Leg a = P(east, 200, 1000, 5000, 1000, 0, 0), b = P(east, 200, 1000, 5000, 1000, 0, 0);
        Chk(a.Kind == b.Kind && a.Hop == b.Hop && a.X == b.X && a.Z == b.Z, "deterministic");
        Chk(LongRouteCore.kKinds.Length == 5 && LongRouteCore.kKinds[LongRouteCore.kWait] == "wait", "kind names");

        Drive(east, fresh);
        Auto();
        Console.WriteLine("longroute selftest: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
