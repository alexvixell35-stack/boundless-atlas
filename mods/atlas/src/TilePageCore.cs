using System;
using System.Collections.Generic;

namespace Atlas
{
    // Layered tile page-out, pure part (docs/071; game half TilePage.cs). A tile pages out in three layers: Sims to
    // far-Sim state, lots to cloud (RecloudCore), then the tile's world-level holders. Page-in runs in reverse: holders,
    // then lots, then Sims. This file holds the tile key, the census, the activity rule, the step order and the idle
    // timer. Offline-tested with mutation runs (tools/selftest/tilepage).
    //
    // Household rule: a household, selected or unknown-scope Sim in a tile, or entering it, keeps the tile active, and an
    // unread Sim or lot makes its tile unknown scope, which counts as household. Interim rule (docs/071): until far-Sim
    // lands, a tile with any Sim stays active. No world size is used: tiles exist where a Sim or a lot is, keys are
    // floor(position / tile size), so any extent and negative coordinates work.
    public static class TilePageCore
    {
        public const int kVersion = 1;

        public static long Key(float x, float z, float tileM)
        {
            return ((long)(int)Math.Floor(x / tileM) << 32) | (uint)(int)Math.Floor(z / tileM);
        }
        public static int X(long key) { return (int)(key >> 32); }
        public static int Z(long key) { return (int)(uint)(key & 0xFFFFFFFFL); }

        // metres from a point to the tile's box, 0 inside
        public static float Dist(float x, float z, long key, float tileM)
        {
            float x0 = X(key) * tileM, z0 = Z(key) * tileM;
            float dx = Math.Max(Math.Max(x0 - x, x - (x0 + tileM)), 0f), dz = Math.Max(Math.Max(z0 - z, z - (z0 + tileM)), 0f);
            return (float)Math.Sqrt(dx * dx + dz * dz);
        }

        const int kMaxSamples = 4096;

        // A viewer enters a tile: it is within marginM of the tile's box, or its route goal is, or the straight line to
        // the goal passes within marginM. An unreadable number counts as entering.
        // shortcut: the route is taken as a straight line (sampled, error covered by half a step of extra margin); a
        // curved route is caught by the viewer's own margin as it nears. Upgrade to the route's points if a tile is
        // seen paging in late.
        public static bool Entering(float x, float z, bool routing, float destX, float destZ, long key, float tileM, float marginM)
        {
            if (float.IsNaN(x) || float.IsNaN(z) || float.IsNaN(marginM) || !(tileM > 0f)) return true;
            if (Dist(x, z, key, tileM) <= marginM) return true;
            if (!routing) return false;
            if (float.IsNaN(destX) || float.IsNaN(destZ)) return true;
            if (Dist(destX, destZ, key, tileM) <= marginM) return true;
            float dx = destX - x, dz = destZ - z, len = (float)Math.Sqrt(dx * dx + dz * dz), step = Math.Max(1f, tileM / 4f);
            int n = (int)Math.Ceiling(len / step);
            if (n > kMaxSamples) return true;   // a line too long to sample: unknown, counts as entering
            for (int i = 1; i < n; i++)
                if (Dist(x + dx * i / n, z + dz * i / n, key, tileM) <= marginM + step / 2f) return true;
            return false;
        }

        // holder kinds of layer 3 in page-out order; page-in runs the other way. Fog covers first and lifts last,
        // terrain goes last and comes back first [design]. A set bit = the kind is resident (fog: not covered).
        public const int kFog = 0, kEffects = 1, kStreetCloud = 2, kRouteGraph = 3, kLotShells = 4, kTerrain = 5, kKinds = 6;
        public static readonly string[] kKindNames = { "fog", "effects", "street-cloud", "route-graph", "lot-shells", "terrain" };
        public const int kAllKinds = (1 << kKinds) - 1;

        public sealed class Tile
        {
            public long Key;
            public bool Known = true;       // false: a Sim or a lot in the tile could not be read
            public int HouseholdSims;       // household, selected and unknown-scope Sims inside
            public int EnteringSims;        // such Sims entering (Entering)
            public int OtherSims;           // other Sims inside
            public int LotsLoaded;          // lots with their contents resident
            public int LotsKept;            // loaded lots that never re-cloud for a standing reason (household lot, active lot)
            public int LotsClouded;         // lots under cloud (born-pending or re-clouded)
            public int StreetObjects;       // off-lot world objects, the street cloud's load (counted, changes no rule)
            public int Holders = kAllKinds; // bit per holder kind still resident
        }

        // why a tile is active; kInactive = it may page out
        public const int kInactive = 0, kUnknownScope = 1, kHouseholdIn = 2, kHouseholdEntering = 3, kSimsNoFarSim = 4, kKeptLot = 5;
        public static readonly string[] kActive = { "inactive", "unknown-scope", "household-in", "household-entering", "sims-no-far-sim", "kept-lot" };

        // farSim: layer 1 exists (Sims can go to far-Sim state). Without it a tile with any Sim stays active.
        public static int Active(Tile t, bool farSim)
        {
            if (t == null || !t.Known || t.HouseholdSims < 0 || t.EnteringSims < 0 || t.OtherSims < 0 || t.LotsLoaded < 0 || t.LotsKept < 0) return kUnknownScope;
            if (t.HouseholdSims != 0) return kHouseholdIn;
            if (t.EnteringSims != 0) return kHouseholdEntering;
            if (t.OtherSims != 0 && !farSim) return kSimsNoFarSim;
            if (t.LotsKept != 0) return kKeptLot;
            return kInactive;
        }

        // steps: kStepHolder + kind for layer 3
        public const int kNone = 0, kStepSims = 1, kStepLots = 2, kBlocked = 3, kStepHolder = 16;

        public static string StepName(int step)
        {
            return step == kNone ? "none" : step == kStepSims ? "sims-to-far" : step == kStepLots ? "lots-to-cloud" : step == kBlocked ? "blocked"
                 : step >= kStepHolder && step < kStepHolder + kKinds ? "holder-" + kKindNames[step - kStepHolder] : "unknown";
        }

        // the resident holder kinds that have no actuator (bit set); 0 = layer 3 can run
        public static int Missing(int holders, int actuators) { return holders & kAllKinds & ~actuators; }

        // Page-out, one step at a time: layer 1 while a Sim is inside, layer 2 while a lot is loaded, layer 3 kind by
        // kind. Layer 3 starts only when every resident kind has an actuator: a tile is never left half out behind a
        // kind nothing can handle (docs/071: no refusal stopgaps, every holder kind gets handled).
        public static int NextOut(Tile t, bool farSim, int actuators)
        {
            if (Active(t, farSim) != kInactive) return kNone;
            if (t.OtherSims != 0) return kStepSims;
            if (t.LotsLoaded != 0) return kStepLots;
            if ((t.Holders & kAllKinds) == 0) return kNone;   // fully out
            if (Missing(t.Holders, actuators) != 0) return kBlocked;
            for (int k = 0; k < kKinds; k++) if ((t.Holders & (1 << k)) != 0) return kStepHolder + k;
            return kNone;
        }

        // a tile comes back as soon as a household reason holds, whatever far-Sim can do
        public static bool WantIn(Tile t)
        {
            int a = Active(t, true);
            return a == kUnknownScope || a == kHouseholdIn || a == kHouseholdEntering;
        }

        // Page-in, one step at a time: the holders in reverse order (terrain first, fog lifts last); kNone = all in.
        public static int NextIn(Tile t)
        {
            for (int k = kKinds - 1; k >= 0; k--) if ((t.Holders & (1 << k)) == 0) return kStepHolder + k;
            return kNone;
        }

        // layer 2 and layer 1 of the way back: a lot pages in only on a whole tile, a Sim returns only when no lot of
        // the tile is still clouded under it
        public static bool LotsMayPageIn(Tile t) { return t != null && (t.Holders & kAllKinds) == kAllKinds; }
        public static bool SimsMayReturn(Tile t) { return LotsMayPageIn(t) && t.LotsClouded == 0; }

        // lot states for the census
        public const int kLotUnknown = 0, kLotLoaded = 1, kLotKept = 2, kLotClouded = 3;

        public sealed class Viewer { public float X, Z, DestX, DestZ; public bool Routing; }

        // One census: every Sim and every lot once, then Close with the household viewers.
        public sealed class Census
        {
            public readonly Dictionary<long, Tile> Tiles = new Dictionary<long, Tile>();
            public readonly float TileM;
            public Census(float tileM) { TileM = tileM; }

            public Tile At(float x, float z)
            {
                long k = Key(x, z, TileM);
                Tile t;
                if (!Tiles.TryGetValue(k, out t)) { t = new Tile(); t.Key = k; Tiles[k] = t; }
                return t;
            }

            // household = household, selected or unknown scope; known = position and scope were read
            public void Sim(float x, float z, bool known, bool household)
            {
                if (float.IsNaN(x) || float.IsNaN(z)) return;   // no tile to charge: Close counts it against every tile
                Tile t = At(x, z);
                if (!known) t.Known = false;
                if (household || !known) t.HouseholdSims++; else t.OtherSims++;
            }

            public void Lot(float x, float z, int state)
            {
                if (float.IsNaN(x) || float.IsNaN(z)) return;
                Tile t = At(x, z);
                if (state == kLotLoaded || state == kLotKept) t.LotsLoaded++;
                if (state == kLotKept) t.LotsKept++;
                else if (state == kLotClouded) t.LotsClouded++;
                else if (state != kLotLoaded) t.Known = false;
            }

            // street cloud census (docs/071 claim 2): n off-lot world objects in a tile, from the last street scan. A
            // tile that holds only such objects is still a tile: its holders are resident.
            public void Street(long key, int n)
            {
                if (n <= 0) return;
                Tile t;
                if (!Tiles.TryGetValue(key, out t)) { t = new Tile(); t.Key = key; Tiles[key] = t; }
                t.StreetObjects += n;
            }

            // off-lot objects in all tiles, tiles holding any, the largest tile
            public int[] StreetCounts()
            {
                int[] r = new int[3];
                foreach (Tile t in Tiles.Values)
                {
                    if (t.StreetObjects <= 0) continue;
                    r[0] += t.StreetObjects; r[1]++; r[2] = Math.Max(r[2], t.StreetObjects);
                }
                return r;
            }

            // unplaced: Sims or lots whose position could not be read; any makes every tile unknown scope
            public void Close(List<Viewer> household, float marginM, int unplaced)
            {
                foreach (Tile t in Tiles.Values)
                {
                    if (unplaced != 0) t.Known = false;
                    foreach (Viewer v in household)
                        if (Entering(v.X, v.Z, v.Routing, v.DestX, v.DestZ, t.Key, TileM, marginM)) t.EnteringSims++;
                }
            }

            // tiles per activity code
            public int[] Counts(bool farSim)
            {
                int[] r = new int[kActive.Length];
                foreach (Tile t in Tiles.Values) r[Active(t, farSim)]++;
                return r;
            }
        }

        // How long each tile has been inactive in a row; a tile starts to page out only after idleNeedMs, so a Sim
        // walking the border does not cycle it.
        public sealed class Idle
        {
            readonly Dictionary<long, long> mSince = new Dictionary<long, long>();
            public int Count { get { return mSince.Count; } }

            public long Update(long key, bool inactive, long nowMs)
            {
                if (!inactive) { mSince.Remove(key); return 0; }
                long s;
                if (!mSince.TryGetValue(key, out s)) mSince[key] = s = nowMs;
                return nowMs - s;
            }

            // drop the tiles the census no longer holds (no growth over a long session)
            public void Keep(Dictionary<long, Tile> tiles)
            {
                List<long> gone = new List<long>();
                foreach (long k in mSince.Keys) if (!tiles.ContainsKey(k)) gone.Add(k);
                foreach (long k in gone) mSince.Remove(k);
            }

            public void Clear() { mSince.Clear(); }
        }

        public static bool MayStart(long idleMs, int idleNeedMs) { return idleMs >= idleNeedMs; }
    }
}
