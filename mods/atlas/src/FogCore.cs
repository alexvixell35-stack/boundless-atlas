using System;
using System.Collections.Generic;

namespace Atlas
{
    // Pure part of the progressive fog, the crossing gate and prefetch (docs/022 §8.8.29 item 5, handoff steps 4-6 and 7c;
    // game binder Fog.cs). No game types, so tools/selftest/fog checks it offline.
    //
    // Tiles are the 2048 m region unit of the window frame (docs/022 §2.1: every grid divides it, the rebase step).
    // Stage per tile: general (terrain not ready: heightmap, paint, water, roads, terrain routing), terrain (ground ready,
    // each pending lot keeps its own cloud), lot-ready (nothing pending). A tile nobody marked and with no pending lot is
    // lot-ready and is not tracked.
    //
    // Household rule: the gate only holds or lets a route go; it never moves a Sim. Household, selected and unknown-scope
    // Sims are held at most kHouseholdCeilingMs (then their route goes as in vanilla) and give the lot top priority after
    // kHouseholdTopMs; NPCs wait up to kNpcGiveUpMs and then their route fails (EA's own failure path: they replan).
    public static class FogCore
    {
        public const int kVersion = 1;
        public const float kTileM = 2048f;
        public const int kGeneral = 0, kTerrain = 1, kReady = 2;
        static readonly string[] kStage = { "general", "terrain", "lot-ready" };
        public static string StageName(int s) { return s >= 0 && s < kStage.Length ? kStage[s] : "?"; }

        public static int Tile(float m) { return (int)Math.Floor(m / kTileM); }
        // a coordinate read at window shift s0, now at shift s1: a slide adds its step to every position and to the shift
        public static float Follow(float m, float s0, float s1) { return m + (s1 - s0); }
        public static long Key(int tx, int tz) { return ((long)tx << 32) | (uint)tz; }
        public static int KeyX(long k) { return (int)(k >> 32); }
        public static int KeyZ(long k) { return (int)(uint)k; }
        public static string TileName(int tx, int tz) { return tx + "," + tz; }

        public static int Stage(bool terrainPending, int lotsPending)
        {
            return terrainPending ? kGeneral : lotsPending > 0 ? kTerrain : kReady;
        }

        // metres from (x, z) to the tile's square, 0 inside
        public static float TileDist(int tx, int tz, float x, float z)
        {
            float x0 = tx * kTileM, z0 = tz * kTileM;
            float dx = x < x0 ? x0 - x : x > x0 + kTileM ? x - x0 - kTileM : 0f;
            float dz = z < z0 ? z0 - z : z > z0 + kTileM ? z - z0 - kTileM : 0f;
            return (float)Math.Sqrt(dx * dx + dz * dz);
        }

        // ---- crossing gate ----
        public const int kGo = 0, kHold = 1, kTop = 2, kGiveUp = 3, kCeiling = 4;
        public const double kHouseholdTopMs = 10000, kHouseholdCeilingMs = 30000, kNpcGiveUpMs = 60000;

        // unknown scope (no description or no household) counts as household
        public static bool HouseholdScope(bool selected, bool inActiveHousehold, bool hasDescription, bool hasHousehold)
        {
            return selected || inActiveHousehold || !hasDescription || !hasHousehold;
        }

        // What the gate does with a route about to run, after heldMs of holding. Only crossing into pending content holds:
        // a destination in a terrain-pending tile the Sim is not in, or on a pending lot the Sim is not on. Cleared
        // terrain and roads, and the tile or lot the Sim already stands in, always go.
        public static int Gate(bool terrainPending, bool inTile, bool lotPending, bool onLot, bool household, double heldMs)
        {
            if (!((terrainPending && !inTile) || (lotPending && !onLot))) return kGo;
            if (household) return heldMs >= kHouseholdCeilingMs ? kCeiling : heldMs >= kHouseholdTopMs ? kTop : kHold;
            return heldMs >= kNpcGiveUpMs ? kGiveUp : kHold;
        }

        // ---- the route's path (gap fix 2026-12-04: not only its end) ----
        public const float kPathStepM = 4f;       // sample spacing along the pathway
        public const float kApproachMinM = 8f;    // a Sim walks to the edge only when it is farther than this
        public const float kEdgeBackM = 3f;       // and stops this far before it
        public sealed class Area { public ulong Lot; public float[] Xs, Zs; }   // a pending lot's corners
        public delegate bool TilePending(int tx, int tz);

        // The first sample (index into px / pz, 0 = where the Sim stands) that enters pending content the Sim is not already
        // in: a terrain-pending tile other than the start tile, or a pending lot other than one the start lies on. -1 none.
        public static int FirstBlocked(float[] px, float[] pz, int n, TilePending tile, List<Area> lots, out ulong lot, out bool terrain)
        {
            lot = 0; terrain = false;
            if (n <= 0) return -1;
            int sx = Tile(px[0]), sz = Tile(pz[0]);
            List<Area> here = new List<Area>();
            foreach (Area a in lots) if (LotFootprint.RectDist(a.Xs, a.Zs, px[0], pz[0]) == 0f) here.Add(a);
            for (int i = 1; i < n; i++)
            {
                int tx = Tile(px[i]), tz = Tile(pz[i]);
                if ((tx != sx || tz != sz) && tile(tx, tz)) { terrain = true; return i; }
                foreach (Area a in lots)
                    if (!here.Contains(a) && LotFootprint.RectDist(a.Xs, a.Zs, px[i], pz[i]) == 0f) { lot = a.Lot; return i; }
            }
            return -1;
        }

        // ---- the DoRoute swap chain read-back (ts3fixes BlockedUse swaps SimRoutingComponent.DoRoute too) ----
        // Read from the MonoMethod structs, not reflection (GetMethodBody caches the body per method, so a body read before
        // the swap, as the swap's own inline-shape check does, stays the pre-swap IL). A header swap (FreezeSwap and
        // ts3fixes Patch, same mechanism) copies the body's identity, class word +8 and token +4 [verified s3 docs/04,
        // docs/107 §2.4], onto the target and the target's old identity onto the hook's stub; a hook method itself is never
        // swapped. So the bodies one call runs are: the target's identity, then for each hook body its stub's identity.
        public static long MethodId(int klass, int token) { return ((long)(uint)klass << 32) | (uint)token; }
        public static int IdClass(long id) { return (int)(id >> 32); }

        // Bodies a call to the method runs, top first (at most 4: a loop cannot form, a stub never holds its own hook).
        // buHook / buStub 0 when ts3fixes is not loaded.
        public static List<long> ChainWalk(long target, long ourHook, long ourStub, long buHook, long buStub)
        {
            List<long> r = new List<long>();
            long at = target;
            for (int i = 0; i < 4; i++)
            {
                r.Add(at);
                if (at == ourHook) at = ourStub;
                else if (buHook != 0 && at == buHook) at = buStub;
                else break;
            }
            return r;
        }

        // The read-back text: chained in either order, alone, or NOT CHAINED naming what a call runs. eaBottom: the last
        // body's class is the game's own SimRoutingComponent.
        public static string ChainState(List<long> walk, long ourHook, long buHook, bool eaBottom)
        {
            string[] n = new string[walk.Count];
            for (int i = 0; i < walk.Count; i++)
                n[i] = walk[i] == ourHook ? "ours" : buHook != 0 && walk[i] == buHook ? "BlockedUse" : i == walk.Count - 1 && eaBottom ? "EA" : "other";
            string path = string.Join(" -> ", n);
            int ours = Array.IndexOf(n, "ours"), bu = Array.IndexOf(n, "BlockedUse");
            bool ea = n[n.Length - 1] == "EA";
            if (ea && ours >= 0 && bu >= 0 && n.Length == 3) return "chained: " + path;
            if (ea && ours == 0 && n.Length == 2) return "alone: " + path + (buHook == 0 ? " (ts3fixes not loaded)" : " (ts3fixes BlockedUse not on DoRoute)");
            return "NOT CHAINED: " + path;
        }

        // ---- prefetch: terrain first, then lots, nearest first ----
        public sealed class Want
        {
            public bool Terrain;        // a terrain tile (else a lot)
            public ulong Lot;
            public int Tx, Tz;
            public float Dist;          // metres to the nearest viewer (camera, household, selected, unknown scope)
            public bool TilePending;    // a lot whose tile's terrain is still pending
        }

        // Within horizonM: pending terrain tiles, then lots on ready ground, then lots whose ground is still pending (they
        // cannot clear before it); nearest first in each class, ties by id.
        public static List<Want> PrefetchOrder(List<Want> wants, float horizonM)
        {
            List<Want> r = new List<Want>();
            foreach (Want w in wants) if (w.Dist <= horizonM) r.Add(w);
            r.Sort(delegate(Want a, Want b)
            {
                int ca = a.Terrain ? 0 : a.TilePending ? 2 : 1, cb = b.Terrain ? 0 : b.TilePending ? 2 : 1;
                if (ca != cb) return ca.CompareTo(cb);
                if (a.Dist != b.Dist) return a.Dist.CompareTo(b.Dist);
                if (a.Lot != b.Lot) return a.Lot.CompareTo(b.Lot);
                return Key(a.Tx, a.Tz).CompareTo(Key(b.Tx, b.Tz));
            });
            return r;
        }

        // ---- stage tracker ----
        sealed class TileRec
        {
            public int Stage = kReady, Lots, Pending;
            public bool TerrainPending, Touched;
            public double Since, GeneralSince = -1;          // stage start; start of the general stage of this episode
            public int TerrainMs = -1, RoutingMs = -1;       // reported by the producer (R-9 strip build, tile-local load)
            public double MeasuredTerrainMs = -1;
            public int EpisodeLots, Holds, HhMaxMs, Hits; public double HoldMs;
            public bool InEpisode;
        }
        sealed class LotRec { public long Tile; public bool Pending, Touched, Changed, First; public double CloudedAt; }

        // One per world. Every update: Begin, Tile per producer mark, Lot per lot, Commit. Holds and prefetch hits are
        // added as they happen and go on the tile's cost line when it reaches lot-ready.
        public sealed class Tracker
        {
            readonly Dictionary<long, TileRec> mTiles = new Dictionary<long, TileRec>();
            readonly Dictionary<ulong, LotRec> mLots = new Dictionary<ulong, LotRec>();
            readonly Dictionary<ulong, bool> mPrefetched = new Dictionary<ulong, bool>();
            readonly Dictionary<long, bool> mPrefetchedTiles = new Dictionary<long, bool>();
            public int Rev;                       // bumps when a stage or a lot's cloud changes
            public int Holds, HhMaxMs, Hits; public double HoldMs;   // session totals

            TileRec T(long k) { TileRec t; if (!mTiles.TryGetValue(k, out t)) { t = new TileRec(); mTiles[k] = t; } return t; }

            public void Begin()
            {
                foreach (TileRec t in mTiles.Values) { t.Touched = false; t.TerrainPending = false; t.Lots = 0; t.Pending = 0; }
                foreach (LotRec l in mLots.Values) l.Touched = false;
            }

            // a producer's mark: terrain of this tile pending, or done with the producer's own times (-1 unknown)
            public void Tile(int tx, int tz, bool terrainPending, int terrainMs, int routingMs)
            {
                TileRec t = T(Key(tx, tz));
                t.Touched = true; t.TerrainPending = terrainPending;
                if (terrainMs >= 0) t.TerrainMs = terrainMs;
                if (routingMs >= 0) t.RoutingMs = routingMs;
            }

            public void Lot(ulong id, int tx, int tz, bool pending)
            {
                long k = Key(tx, tz);
                TileRec t = T(k);
                t.Touched = true; t.Lots++; if (pending) t.Pending++;
                LotRec l;
                if (!mLots.TryGetValue(id, out l)) { l = new LotRec(); l.First = true; l.Changed = true; mLots[id] = l; }
                else if (l.Pending != pending) l.Changed = true;
                l.Tile = k; l.Touched = true; l.Pending = pending;
            }

            // Stage transitions and lot clears since the last commit, as log lines; the cost line when a tile reaches
            // lot-ready after a fog episode.
            public void Commit(double nowMs, List<string> lines)
            {
                List<ulong> gone = new List<ulong>();
                foreach (KeyValuePair<ulong, LotRec> kv in mLots)
                {
                    LotRec l = kv.Value;
                    if (!l.Touched) { gone.Add(kv.Key); continue; }   // the lot left the world
                    if (!l.Changed) continue;
                    string at = "0x" + kv.Key.ToString("X16") + ": ", tile = " (tile " + TileName(KeyX(l.Tile), KeyZ(l.Tile)) + ")";
                    if (l.Pending) { l.CloudedAt = nowMs; T(l.Tile).EpisodeLots++; if (!l.First) lines.Add("Fog lot " + at + "clouded" + tile); }
                    else if (!l.First) lines.Add("Fog lot " + at + "clear after " + (long)(nowMs - l.CloudedAt) + " ms" + tile);
                    l.Changed = false; l.First = false; Rev++;
                }
                foreach (ulong id in gone) { mLots.Remove(id); Rev++; }
                List<long> drop = new List<long>();
                foreach (KeyValuePair<long, TileRec> kv in mTiles)
                {
                    TileRec t = kv.Value;
                    int s = Stage(t.TerrainPending, t.Pending);
                    string name = TileName(KeyX(kv.Key), KeyZ(kv.Key));
                    if (s != t.Stage)
                    {
                        if (!t.InEpisode)
                        {
                            t.InEpisode = true; t.Holds = 0; t.HoldMs = 0; t.HhMaxMs = 0; t.Hits = 0; t.GeneralSince = -1; t.MeasuredTerrainMs = -1;
                            if (t.EpisodeLots < t.Pending) t.EpisodeLots = t.Pending;
                            lines.Add("Fog tile " + name + ": stage " + StageName(s) + " (lots pending " + t.Pending + "/" + t.Lots + ")");
                        }
                        else
                            lines.Add("Fog tile " + name + ": stage " + StageName(s) + " after " + (long)(nowMs - t.Since) + " ms (lots pending " + t.Pending + "/" + t.Lots + ")");
                        if (s == kGeneral) t.GeneralSince = nowMs;
                        else if (t.Stage == kGeneral && t.GeneralSince >= 0) t.MeasuredTerrainMs = nowMs - t.GeneralSince;
                        t.Stage = s; t.Since = nowMs; Rev++;
                        if (s == kReady)
                        {
                            lines.Add(CostLine(name, t));
                            t.InEpisode = false; t.EpisodeLots = 0; t.TerrainMs = -1; t.RoutingMs = -1;
                        }
                    }
                    if (!t.Touched && t.Stage == kReady && !t.InEpisode) drop.Add(kv.Key);
                }
                foreach (long k in drop) mTiles.Remove(k);
            }

            static string Ms(double v) { return v < 0 ? "-" : ((long)v).ToString(); }
            static string CostLine(string name, TileRec t)
            {
                double terrain = t.TerrainMs >= 0 ? t.TerrainMs : t.MeasuredTerrainMs;
                return "Fog cost: tile " + name + " terrain " + Ms(terrain) + " ms, routing " + Ms(t.RoutingMs) + " ms, lots " + t.EpisodeLots + "/" + t.Lots
                    + ", prefetch hits " + t.Hits + ", edge holds " + t.Holds + " (" + (long)t.HoldMs + " ms, household max " + t.HhMaxMs + " ms)";
            }

            public int StageOf(int tx, int tz) { TileRec t; return mTiles.TryGetValue(Key(tx, tz), out t) ? t.Stage : kReady; }
            public bool TerrainPending(int tx, int tz) { TileRec t; return mTiles.TryGetValue(Key(tx, tz), out t) && t.Stage == kGeneral; }
            public bool LotPending(ulong id) { LotRec l; return mLots.TryGetValue(id, out l) && l.Pending; }
            public int TilesTracked { get { return mTiles.Count; } }

            // every lot with a cloud now (pending), with its tile
            public void Clouded(List<ulong> ids, List<long> tiles)
            {
                foreach (KeyValuePair<ulong, LotRec> kv in mLots) if (kv.Value.Pending) { ids.Add(kv.Key); tiles.Add(kv.Value.Tile); }
            }
            public void GeneralTiles(List<long> into) { foreach (KeyValuePair<long, TileRec> kv in mTiles) if (kv.Value.Stage == kGeneral) into.Add(kv.Key); }

            // a finished edge hold in tile (tx, tz)
            public void Hold(int tx, int tz, double ms, bool household)
            {
                TileRec t = T(Key(tx, tz));
                t.Holds++; t.HoldMs += ms; Holds++; HoldMs += ms;
                if (household) { if (ms > t.HhMaxMs) t.HhMaxMs = (int)ms; if (ms > HhMaxMs) HhMaxMs = (int)ms; }
            }

            // prefetch asked for this lot / tile; a hit is counted when it is first needed and already ready
            public void Prefetched(ulong lot) { mPrefetched[lot] = true; }
            public void PrefetchedTile(int tx, int tz) { mPrefetchedTiles[Key(tx, tz)] = true; }
            public bool Need(ulong lot, int tx, int tz, bool lotPending, bool terrainPending)
            {
                bool hit = false; long k = Key(tx, tz);
                if (lot != 0 && mPrefetched.ContainsKey(lot)) { mPrefetched.Remove(lot); hit |= !lotPending; }
                if (mPrefetchedTiles.ContainsKey(k)) { mPrefetchedTiles.Remove(k); hit |= !terrainPending; }
                if (hit) { T(k).Hits++; Hits++; }
                return hit;
            }

            public void Clear()
            {
                mTiles.Clear(); mLots.Clear(); mPrefetched.Clear(); mPrefetchedTiles.Clear();
                Holds = 0; HhMaxMs = 0; Hits = 0; HoldMs = 0; Rev++;
            }
        }
    }
}
