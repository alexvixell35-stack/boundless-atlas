// MW-4 content pager per 64 m square, pure part (docs/049 §4.3-§4.4, G-569; docs/handoff/mw-next-1204.md).
// Offline-tested (tools/selftest/multiwindow). Three pieces:
//   SquareMap: which lots (by the square of their centre: a lot is an atom of at most 64 m) and which world-lot objects
//     (trees, street objects: in no lot page, G-569) belong to each 64 m square. Sparse, keyed by square index: no world
//     size anywhere.
//   Pager.Plan: wanted = the union over locations of the discs of radius R around each household Sim (and the camera
//     target), clipped to the location's live rectangle; kept = the same with R + 64 m (one square of hysteresis). A
//     pocket (R = 0) wants the one square of its lot. Load order: class 0 the squares around a household Sim, class 1
//     the corridor of a planned route in route order, class 2 the rest nearest first. Drops go farthest first, and only
//     past R + 64 m, so no inner square is dropped while an outer one stays (§4.2 no holes).
//   Pager.Step: per tick at most a lot budget in and the same out (the feed of loader A's queue).
//   MW-11 first piece (§2.5 sim-only tier, [MultiWindow] SimOnly=1): a non-camera location wants R = kNearM (the lots its
//     Sims are on and EA's local autonomy reach) plus the 128 m corridor of each planned route, which then adds squares
//     instead of only reordering them; kept stays R + 64 m (one square) plus the corridor while the route lasts.
// Household rule: discs are built around every household-scope Sim the tracker gives (unknown scope included), so a
// household Sim never stands outside the wanted set. Logging only today (MultiWindow.cs, [MultiWindow] Pager=1): Loaded
// is the pager's own book, no lot or object is paged by it.
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class MwPageCore
    {
        public const int kVersion = 1;
        public const float kSquareM = 64f;        // the largest lot (docs/049 fact 15), not a world size
        public const float kNearM = 128f;         // class 0: 20 m local autonomy reach + 45 m lot half-diagonal + 45 m square half-diagonal = 110 m
        public const float kCorridorHalfM = 64f;  // §2.5: a route corridor is 128 m wide
        public const float kLotsPerSecAt2Ms = 1.3f;   // docs/049 fact 19, low end: ordinary lots per second at 2 ms per frame [inferred 023]

        public struct Rect
        {
            public float X0, Z0, X1, Z1;
            public Rect(float x0, float z0, float x1, float z1) { X0 = x0; Z0 = z0; X1 = x1; Z1 = z1; }
            public bool Has(float x, float z) { return x >= X0 && x < X1 && z >= Z0 && z < Z1; }
        }

        public static int Index(float m) { return (int)Math.Floor(m / kSquareM); }
        public static float Centre(int i) { return (i + 0.5f) * kSquareM; }
        public static long Key(int ix, int iz) { return ((long)iz << 32) | (uint)ix; }
        public static long KeyAt(float x, float z) { return Key(Index(x), Index(z)); }
        public static int KeyX(long k) { return (int)k; }
        public static int KeyZ(long k) { return (int)(k >> 32); }

        // a location's live rectangle while no masked slide has moved it (MW-2): its members' extent grown by the tier radius
        // MW-11 (§2.5 "the window the camera is on"): a location keeps full detail when it holds the selected Sim or its live
        // rectangle holds the camera target (the selected Sim may sit in a rabbit hole, a pocket, while the camera stays here)
        public static bool CameraOn(bool selectedHere, Rect live, float camX, float camZ) { return selectedHere || live.Has(camX, camZ); }
        public static Rect LiveRect(float minX, float minZ, float maxX, float maxZ, float r) { return new Rect(minX - r, minZ - r, maxX + r, maxZ + r); }

        // lots the pager may hand to loader A in one step of stepS seconds at a sim budget of budgetMs per tick; at least 1
        public static int LotsPerStep(float budgetMs, float stepS) { return Math.Max(1, (int)(kLotsPerSecAt2Ms * budgetMs / 2f * stepS)); }

        public sealed class Square { public List<ulong> Lots = new List<ulong>(), WorldObjs = new List<ulong>(); }

        public sealed class SquareMap
        {
            readonly Dictionary<long, Square> mSq = new Dictionary<long, Square>();
            public int Lots, WorldObjs;
            public int Squares { get { return mSq.Count; } }
            Square Get(float x, float z)
            {
                long k = KeyAt(x, z);
                Square s;
                if (!mSq.TryGetValue(k, out s)) { s = new Square(); mSq[k] = s; }
                return s;
            }
            public void AddLot(ulong id, float centreX, float centreZ) { Get(centreX, centreZ).Lots.Add(id); Lots++; }
            public void AddWorldObj(ulong id, float x, float z) { Get(x, z).WorldObjs.Add(id); WorldObjs++; }
            public Square At(long key) { Square s; return mSq.TryGetValue(key, out s) ? s : null; }   // null: nothing there
        }

        public sealed class Route { public float[] X, Z; public int N; }   // planned route points in order, [0] where the Sim is

        public sealed class Want
        {
            public int Id;
            public float R;                       // tier radius; 0 = a pocket: the square of each point only
            public bool Clip; public Rect Rect;   // the location's live rectangle (the slot once MW-2 moves content)
            public List<float> X = new List<float>(), Z = new List<float>();   // disc centres: household Sims, the camera target
            public List<Route> Routes = new List<Route>();
            public bool SimOnly;   // MW-11 (§2.5): a non-camera location's sim-only reach (R = kNearM); its route corridors add squares
        }

        public struct Pick { public long Key; public int Class; public float Order; }

        public static int Compare(Pick a, Pick b)
        {
            if (a.Class != b.Class) return a.Class - b.Class;
            int c = a.Order.CompareTo(b.Order);
            return c != 0 ? c : a.Key.CompareTo(b.Key);
        }

        public sealed class Pager
        {
            public readonly Dictionary<long, bool> Loaded = new Dictionary<long, bool>();
            public List<Pick> Queue = new List<Pick>();       // wanted and not loaded, in load order
            public List<Pick> DropQueue = new List<Pick>();   // loaded and outside every kept disc, farthest first
            public int Wanted, Loads, Drops, LotsLoaded, LotsDropped, WorldObjsLoaded;

            public void Plan(List<Want> wants)
            {
                Dictionary<long, Pick> want = new Dictionary<long, Pick>();
                Dictionary<long, bool> keep = new Dictionary<long, bool>();
                foreach (Want w in wants)
                {
                    float rk = w.R + kSquareM;
                    for (int d = 0; d < w.X.Count; d++)
                    {
                        float cx = w.X[d], cz = w.Z[d];
                        if (w.R <= 0f) { long pk = KeyAt(cx, cz); keep[pk] = true; want[pk] = new Pick { Key = pk }; continue; }
                        int x0 = Index(cx - rk), x1 = Index(cx + rk), z0 = Index(cz - rk), z1 = Index(cz + rk);
                        for (int iz = z0; iz <= z1; iz++)
                            for (int ix = x0; ix <= x1; ix++)
                            {
                                float sx = Centre(ix), sz = Centre(iz);
                                if (w.Clip && !w.Rect.Has(sx, sz)) continue;
                                float dx = sx - cx, dz = sz - cz, dist = (float)Math.Sqrt(dx * dx + dz * dz);
                                if (dist > rk) continue;
                                long k = Key(ix, iz);
                                keep[k] = true;
                                if (dist > w.R) continue;
                                Pick p = new Pick { Key = k, Class = dist <= kNearM ? 0 : 2, Order = dist }, q;
                                if (!want.TryGetValue(k, out q) || Compare(p, q) < 0) want[k] = p;
                            }
                    }
                }
                // corridor: a wanted square within kCorridorHalfM of a planned route moves to class 1, ordered along the route
                foreach (Want w in wants)
                    foreach (Route r in w.Routes)
                    {
                        float along = 0f;
                        for (int i = 0; i + 1 < r.N; i++)
                        {
                            float ax = r.X[i], az = r.Z[i], bx = r.X[i + 1], bz = r.Z[i + 1], ex = bx - ax, ez = bz - az;
                            float len = (float)Math.Sqrt(ex * ex + ez * ez);
                            int x0 = Index(Math.Min(ax, bx) - kCorridorHalfM), x1 = Index(Math.Max(ax, bx) + kCorridorHalfM);
                            int z0 = Index(Math.Min(az, bz) - kCorridorHalfM), z1 = Index(Math.Max(az, bz) + kCorridorHalfM);
                            for (int iz = z0; iz <= z1; iz++)
                                for (int ix = x0; ix <= x1; ix++)
                                {
                                    Pick q;
                                    long k = Key(ix, iz);
                                    bool fresh = !want.TryGetValue(k, out q);   // class 0 stays: Compare below
                                    // a full tier's corridor only reorders its discs; a sim-only reach adds the corridor (§2.5)
                                    if (fresh && (!w.SimOnly || (w.Clip && !w.Rect.Has(Centre(ix), Centre(iz))))) continue;
                                    float px = Centre(ix) - ax, pz = Centre(iz) - az;
                                    float t = len > 0f ? Math.Max(0f, Math.Min(1f, (px * ex + pz * ez) / (len * len))) : 0f;
                                    float qx = px - t * ex, qz = pz - t * ez;
                                    if (qx * qx + qz * qz > kCorridorHalfM * kCorridorHalfM) continue;
                                    Pick p = new Pick { Key = k, Class = 1, Order = along + t * len };
                                    if (fresh || Compare(p, q) < 0) { want[k] = p; keep[k] = true; }
                                }
                            along += len;
                        }
                    }
                Wanted = want.Count;
                Queue = new List<Pick>();
                foreach (Pick p in want.Values) if (!Loaded.ContainsKey(p.Key)) Queue.Add(p);
                Queue.Sort(Compare);
                DropQueue = new List<Pick>();
                foreach (long k in Loaded.Keys)
                {
                    if (keep.ContainsKey(k)) continue;
                    float sx = Centre(KeyX(k)), sz = Centre(KeyZ(k)), best = float.MaxValue;
                    foreach (Want w in wants)
                        for (int d = 0; d < w.X.Count; d++) { float dx = sx - w.X[d], dz = sz - w.Z[d]; best = Math.Min(best, dx * dx + dz * dz); }
                    DropQueue.Add(new Pick { Key = k, Order = best });
                }
                DropQueue.Sort(delegate (Pick a, Pick b) { return Compare(b, a); });   // farthest first
            }

            // One tick: loads in queue order up to maxLots lots, then drops up to maxLots lots. A square is whole, so the
            // first square of each list always goes (a dense square never stalls the queue); squares without lots are free.
            // shortcut: world-lot objects are counted, not costed, until the street cloud (docs/071) gives them a cost.
            public void Step(SquareMap map, int maxLots, List<long> loaded, List<long> dropped)
            {
                if (maxLots <= 0) return;
                int lots = 0, i = 0;
                for (; i < Queue.Count; i++)
                {
                    Square s = map != null ? map.At(Queue[i].Key) : null;
                    int n = s != null ? s.Lots.Count : 0;
                    if (lots > 0 && lots + n > maxLots) break;
                    lots += n; LotsLoaded += n; Loads++;
                    if (s != null) WorldObjsLoaded += s.WorldObjs.Count;
                    Loaded[Queue[i].Key] = true;
                    if (loaded != null) loaded.Add(Queue[i].Key);
                }
                Queue.RemoveRange(0, i);
                lots = 0;
                for (i = 0; i < DropQueue.Count; i++)
                {
                    Square s = map != null ? map.At(DropQueue[i].Key) : null;
                    int n = s != null ? s.Lots.Count : 0;
                    if (lots > 0 && lots + n > maxLots) break;
                    lots += n; LotsDropped += n; Drops++;
                    Loaded.Remove(DropQueue[i].Key);
                    if (dropped != null) dropped.Add(DropQueue[i].Key);
                }
                DropQueue.RemoveRange(0, i);
            }

            public void Clear() { Loaded.Clear(); Queue.Clear(); DropQueue.Clear(); Wanted = Loads = Drops = LotsLoaded = LotsDropped = WorldObjsLoaded = 0; }
        }
    }
}
