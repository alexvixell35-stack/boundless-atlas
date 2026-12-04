// Pure leg rule of long routes (docs/046 §3.1, §4.8 "LR-6", §4.10): the point a Sim's next in-window plan goes to when
// its goal lies past the live window. No game types, so tools/selftest/longroute checks it offline.
//
// The host's tile graph (op 31, LR-4) answers a corridor: the tile-border entrances on the way, in route order, in
// world metres. EA plans only inside the live window, so a long trip is cut into legs: each leg is EA's own plan to a
// point inside the window, the window follows the Sim (slide), and the next leg starts from there.
//
// Nothing here plans, moves, holds or refuses anything, and nothing here knows a Sim: the caller decides who gets legs
// (docs/046 §3.4, H-2). A goal inside the window is always kDirect, EA's own plan untouched (T-L4, vanilla equality).
// The window is its origin in world metres and its size, both read at use: no world-size constant.
using System;

namespace Atlas
{
    public static class LongRouteCore
    {
        public const float kChunkM = 32f;    // EA's routing chunk: 16 x 16 per 512 m tile (docs/046 §4.1)
        public const int kMarginChunks = 3;  // a leg goal sits this many chunks inside the window (docs/046 §4.8 LR-6)
        public const float kReachedM = 4f;   // a hop this near the Sim is behind it [inferred: EA's stop distance at a route end; read in T-L5]
        public const int kMaxHops = 64;      // hops in one answer of op 31

        public const int kDirect = 0;  // the goal is inside the window: EA's plan to the goal, unchanged
        public const int kLeg = 1;     // plan to hop Hop (X, Z in the window frame), then ask again
        public const int kEdge = 2;    // no hop ahead is a margin inside: go to the last hop in the window, then wait for the slide
        public const int kWait = 3;    // the Sim stands on its last hop in the window: wait for the slide
        public const int kNone = 4;    // nothing usable (bad numbers, no corridor in the window): EA's own result stands
        public static readonly string[] kKinds = { "direct", "leg", "edge", "wait", "none" };

        public struct Leg { public int Kind, Hop; public float X, Z; }

        static bool Bad(float v) { return float.IsNaN(v) || float.IsInfinity(v); }

        static bool In(float x, float z, float ox, float oz, float w, float h, float m)
        {
            return x >= ox + m && z >= oz + m && x <= ox + w - m && z <= oz + h - m;
        }

        // hops: x, z pairs in world metres, in route order (count of them), from a query that started at the Sim or
        // earlier on the same trip. sim and goal in world metres. The answer's X, Z are in the window frame.
        public static Leg Pick(float[] hops, int count, float simX, float simZ, float goalX, float goalZ, float ox, float oz, float w, float h)
        {
            Leg r = new Leg(); r.Kind = kNone; r.Hop = -1; r.X = 0f; r.Z = 0f;
            if (Bad(simX) || Bad(simZ) || Bad(goalX) || Bad(goalZ) || Bad(ox) || Bad(oz) || Bad(w) || Bad(h) || !(w > 0f) || !(h > 0f)) return r;
            if (In(goalX, goalZ, ox, oz, w, h, 0f)) { r.Kind = kDirect; r.X = goalX - ox; r.Z = goalZ - oz; return r; }
            float m = kMarginChunks * kChunkM;
            if (hops == null || count < 0 || count > kMaxHops || hops.Length < 2 * count || !(w > 2f * m) || !(h > 2f * m)) return r;
            for (int i = 0; i < 2 * count; i++) if (Bad(hops[i])) return r;   // a damaged answer is no corridor
            // hops up to the last one the Sim stands on are behind it (an answer kept from an earlier leg starts further back)
            int first = 0;
            for (int i = 0; i < count; i++)
            {
                float dx = hops[2 * i] - simX, dz = hops[2 * i + 1] - simZ;
                if (dx * dx + dz * dz <= kReachedM * kReachedM) first = i + 1;
            }
            int edge = -1, leg = -1;
            for (int i = first; i < count; i++)
            {
                float x = hops[2 * i], z = hops[2 * i + 1];
                if (!In(x, z, ox, oz, w, h, 0f)) break;   // the corridor leaves the window here: what comes back in later is another leg
                edge = i;
                if (In(x, z, ox, oz, w, h, m)) leg = i;
            }
            if (leg >= 0) { r.Kind = kLeg; r.Hop = leg; }
            else if (edge >= 0) { r.Kind = kEdge; r.Hop = edge; }
            else r.Kind = first > 0 ? kWait : kNone;   // waiting is for a Sim on an entrance at the window's edge, never away from it
            if (r.Hop >= 0) { r.X = hops[2 * r.Hop] - ox; r.Z = hops[2 * r.Hop + 1] - oz; }
            return r;
        }
    }

    // Pure trip rule of the leg driver (docs/046 §4.11): what happens next on one Sim's trip to a goal past the window.
    // The only answers are "queue EA's own go-here to this point", "keep waiting" and "end". No teleport, no fake, no
    // retry: when a pushed go-here ends short of its point (EA's route failure, or the player cancelled it), the trip
    // ends and EA's result stands.
    public static class LongRouteDriveCore
    {
        public const int kMaxLegs = 64;      // legs of one trip
        public const int kWaitMs = 120000;   // real ms on the window's edge without a slide before the trip ends
        public const int kPush = 0, kIdle = 1, kEnd = 2;

        public sealed class Trip
        {
            public float GoalX, GoalZ;       // world metres
            public bool InFlight, Final;     // a pushed go-here not yet seen finished; it is the plan to the goal itself
            public float LegX, LegZ;         // world metres of the pushed point
            public int Legs;
            public long WaitSince = -1;      // ms of the first wait answer on this window; -1 not waiting
            public float WaitOx, WaitOz;
        }

        public struct Step { public int Act; public float X, Z; public bool Final; public string Why; }

        static Step Make(int act, float x, float z, bool final, string why)
        {
            Step s = new Step(); s.Act = act; s.X = x; s.Z = z; s.Final = final; s.Why = why;
            return s;
        }

        // legQueued: the pushed go-here is still in the Sim's queue. routeRc, hops, count: the corridor asked now, read
        // only when no leg is in flight (routeRc below 0 = no answer). sim in world metres; the window as in
        // LongRouteCore.Pick; nowMs real time. A push answer's X, Z are in the window frame.
        public static Step Next(Trip t, bool legQueued, float simX, float simZ, int routeRc, float[] hops, int count, float ox, float oz, float w, float h, long nowMs)
        {
            if (t == null) return Make(kEnd, 0f, 0f, false, "no-trip");
            if (t.InFlight)
            {
                if (legQueued) return Make(kIdle, 0f, 0f, false, null);   // EA is routing
                t.InFlight = false;
                float dx = simX - t.LegX, dz = simZ - t.LegZ;
                bool there = dx * dx + dz * dz <= LongRouteCore.kReachedM * LongRouteCore.kReachedM;   // NaN: not there
                if (t.Final) return Make(kEnd, 0f, 0f, false, there ? "arrived" : "final-ended-short");
                if (!there) return Make(kEnd, 0f, 0f, false, "leg-ended-short");   // EA's failure or the player's cancel stands
            }
            bool ok = routeRc >= 0;
            LongRouteCore.Leg leg = LongRouteCore.Pick(ok ? hops : null, ok ? count : 0, simX, simZ, t.GoalX, t.GoalZ, ox, oz, w, h);
            if (leg.Kind == LongRouteCore.kDirect)
            {
                t.WaitSince = -1; t.InFlight = true; t.Final = true; t.LegX = t.GoalX; t.LegZ = t.GoalZ;
                return Make(kPush, leg.X, leg.Z, true, null);
            }
            if (leg.Kind == LongRouteCore.kLeg || leg.Kind == LongRouteCore.kEdge)
            {
                if (t.Legs >= kMaxLegs) return Make(kEnd, 0f, 0f, false, "too-many-legs");
                t.Legs++; t.WaitSince = -1; t.InFlight = true; t.Final = false; t.LegX = leg.X + ox; t.LegZ = leg.Z + oz;
                return Make(kPush, leg.X, leg.Z, false, null);
            }
            if (leg.Kind == LongRouteCore.kWait)
            {
                if (t.WaitSince < 0 || t.WaitOx != ox || t.WaitOz != oz) { t.WaitSince = nowMs; t.WaitOx = ox; t.WaitOz = oz; }   // a slide restarts the clock
                if (nowMs - t.WaitSince > kWaitMs) return Make(kEnd, 0f, 0f, false, "slide-timeout");
                return Make(kIdle, 0f, 0f, false, null);
            }
            return Make(kEnd, 0f, 0f, false, ok ? "no-corridor" : "route-refused");
        }
    }

    // Pure rule of the LR-6 auto-start (docs/046 §4.12): does one of EA's own plan requests open a trip? EA hands the
    // request's point to Route.AboutToPlanCallback before its planner runs. The point is in the window frame and the
    // window's size is read at the call: no world-size constant.
    public static class LongRouteAutoCore
    {
        public const int kPass = 0;   // EA's request as it is: goal in the window, bad numbers, or no Sim on foot
        public const int kNpc = 1;    // far goal of a Sim outside household scope: refused, EA unchanged (docs/046 §3.3)
        public const int kSame = 2;   // the Sim's open trip already goes there
        public const int kStart = 3;  // open a trip to the goal

        static bool Bad(float v) { return float.IsNaN(v) || float.IsInfinity(v); }

        // the point lies outside the window (its edge line is inside, as in LongRouteCore.Pick). Bad numbers are never
        // far: EA's own result stands
        public static bool Far(float px, float pz, float w, float h)
        {
            if (Bad(px) || Bad(pz) || Bad(w) || Bad(h) || !(w > 0f) || !(h > 0f)) return false;
            return px < 0f || pz < 0f || px > w || pz > h;
        }

        // far: Far() of the request's point. walker: the route's follower is a Sim. household: household, selected or
        // unknown scope. gx, gz the goal and tripX, tripZ the goal of the Sim's open trip, world metres.
        public static int Decide(bool far, bool walker, bool household, bool hasTrip, float tripX, float tripZ, float gx, float gz)
        {
            if (!far || !walker || Bad(gx) || Bad(gz)) return kPass;
            if (!household) return kNpc;
            if (hasTrip)
            {
                float dx = tripX - gx, dz = tripZ - gz;
                if (dx * dx + dz * dz <= LongRouteCore.kReachedM * LongRouteCore.kReachedM) return kSame;   // NaN: not the same
            }
            return kStart;
        }
    }
}
