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
}
