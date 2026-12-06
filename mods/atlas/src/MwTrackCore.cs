// MW-3 location tracker, pure part (docs/049 §2, §5, §6.2-6.3; docs/069). Offline-tested (tools/selftest/multiwindow).
// Groups household-scope Sims (the caller's list: every member of the active household, pets, babies and toddlers, the
// selected Sim and every Sim of unknown scope) into locations, splits off rabbit-hole and empty-home pockets, and picks a
// tier per location from free memory or an override. Reads positions only: it never moves or changes a Sim.
//   Link: two Sims belong together within R (the secondary tier radius); an existing pair stays together up to R + kHystM
//   (2 x guard, §6.2 / §6.3): split past R + kHystM, merge inside R.
//   Tier: forced (TestTier) for every location; else the selected Sim's location 2048, the others 1024, 512 under memory
//   pressure (§2.4 decision). Up at once, down only after a dwell (§2.3: 30 sim-minutes from 2048, 120 otherwise).
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class MwTrackCore
    {
        public const int kVersion = 1;
        public const float kHystM = 2 * MwSlotsCore.kGuardM;
        public const int kReserveMB = 900;       // §5: B = largest free block - 800 MB growth line - 100 MB save margin
        public const double kDwellFrom2048Min = 30, kDwellMin = 120;

        public struct SimPos { public ulong Id; public float X, Z; public bool InHole, Selected; public ulong HoleLot; }

        public sealed class Location
        {
            public int Id, Tier, Target;
            public bool Camera;
            public double DownSince = -1;   // sim minutes when the target first fell below Tier; -1 none
            public List<ulong> Sims = new List<ulong>();
            public float MinX, MinZ, MaxX, MaxZ;
        }

        public sealed class Pocket { public ulong Lot; public float X, Z; public bool Home, Selected; public int Sims; }

        // pressure: the free block is known and below the reserve. Unknown (-1) keeps the normal tier.
        public static bool Pressure(int freeMB) { return freeMB >= 0 && freeMB < kReserveMB; }
        public static int SecondaryTier(int freeMB) { return Pressure(freeMB) ? 512 : 1024; }

        // TestTier is honoured only on an Atlas generated test world (name "Atlas..."), never with a release ini
        public static int TestTier(int asked, string worldFile, bool releaseIni, out string why)
        {
            why = null;
            if (asked == 0) return 0;
            if (asked != 512 && asked != 1024 && asked != 2048) { why = "TestTier=" + asked + " is not 512, 1024 or 2048"; return 0; }
            if (releaseIni) { why = "release ini ([Kit] Release=1)"; return 0; }
            string f = worldFile ?? "";
            int cut = Math.Max(f.LastIndexOf('\\'), f.LastIndexOf('/'));
            if (cut >= 0) f = f.Substring(cut + 1);
            if (!f.StartsWith("Atlas", StringComparison.OrdinalIgnoreCase)) { why = "world '" + f + "' is not an Atlas generated test world"; return 0; }
            return asked;
        }

        public sealed class Tracker
        {
            public List<Location> Locations = new List<Location>();
            public List<Pocket> Pockets = new List<Pocket>();
            public int Splits, Merges, TierSteps;
            int mNextId = 1;
            Dictionary<ulong, int> mPrev = new Dictionary<ulong, int>();
            Dictionary<int, Location> mPrevLoc = new Dictionary<int, Location>();

            // sims: household scope only (the caller's predicate). forced: 0 or a TestTier already checked. home: the
            // active household's lot (homeLot 0 = none). nowMin: sim minutes, for the dwell.
            public void Update(SimPos[] sims, int n, double nowMin, int freeMB, int forced, ulong homeLot, float homeX, float homeZ)
            {
                Update(sims, n, nowMin, freeMB, forced, homeLot, homeX, homeZ, float.NaN, float.NaN);
            }

            // camX/camZ: the camera target (NaN = unknown). The camera location is the selected Sim's; while the selected Sim
            // is in a rabbit hole (no location, §2.2) it is the location the camera target is on (§2.5), so a household
            // location the player is looking at keeps the camera tier.
            public void Update(SimPos[] sims, int n, double nowMin, int freeMB, int forced, ulong homeLot, float homeX, float homeZ, float camX, float camZ)
            {
                int sec = forced > 0 ? forced : SecondaryTier(freeMB);
                float r = sec / 2f, rh = r + kHystM;
                // pockets: Sims inside a rabbit hole, one per rabbit-hole lot (§2.2)
                Pockets = new List<Pocket>();
                List<int> live = new List<int>();
                for (int i = 0; i < n; i++)
                {
                    if (!sims[i].InHole) { live.Add(i); continue; }
                    Pocket pk = null;
                    foreach (Pocket q in Pockets) if (!q.Home && q.Lot == sims[i].HoleLot) pk = q;
                    if (pk == null) { pk = new Pocket { Lot = sims[i].HoleLot, X = sims[i].X, Z = sims[i].Z }; Pockets.Add(pk); }
                    pk.Sims++;
                    if (sims[i].Selected) pk.Selected = true;
                }
                // single linkage with hysteresis: union-find over the live Sims
                int m = live.Count;
                int[] par = new int[m];
                for (int i = 0; i < m; i++) par[i] = i;
                for (int i = 0; i < m; i++)
                    for (int j = i + 1; j < m; j++)
                    {
                        SimPos a = sims[live[i]], b = sims[live[j]];
                        float dx = a.X - b.X, dz = a.Z - b.Z, d = (float)Math.Sqrt(dx * dx + dz * dz);
                        int pa, pb;
                        bool was = mPrev.TryGetValue(a.Id, out pa) && mPrev.TryGetValue(b.Id, out pb) && pa == pb;
                        if (d <= r || (was && d <= rh)) Union(par, i, j);
                    }
                Dictionary<int, List<int>> groups = new Dictionary<int, List<int>>();
                for (int i = 0; i < m; i++)
                {
                    int root = Find(par, i);
                    List<int> g;
                    if (!groups.TryGetValue(root, out g)) { g = new List<int>(); groups[root] = g; }
                    g.Add(live[i]);
                }
                List<List<int>> order = new List<List<int>>(groups.Values);
                List<int> camG = null;
                bool selLive = false;
                foreach (int i in live) if (sims[i].Selected) selLive = true;
                if (!selLive && !float.IsNaN(camX) && !float.IsNaN(camZ))
                {
                    float best = 2048 / 2f;   // the camera tier's radius round the location's Sims
                    foreach (List<int> g in groups.Values)
                    {
                        float x0 = float.MaxValue, z0 = float.MaxValue, x1 = float.MinValue, z1 = float.MinValue;
                        foreach (int i in g) { x0 = Math.Min(x0, sims[i].X); x1 = Math.Max(x1, sims[i].X); z0 = Math.Min(z0, sims[i].Z); z1 = Math.Max(z1, sims[i].Z); }
                        float d = Math.Max(Math.Max(x0 - camX, camX - x1), Math.Max(z0 - camZ, camZ - z1));   // square distance to the extent
                        if (d <= best) { best = d; camG = g; }
                    }
                }
                order.Sort(delegate (List<int> a, List<int> b) { return a.Count != b.Count ? b.Count - a.Count : a[0] - b[0]; });
                // identity: a group keeps the prior location id most of its Sims had (largest group first)
                Dictionary<int, bool> taken = new Dictionary<int, bool>();
                Dictionary<int, int> prevParts = new Dictionary<int, int>();   // prior id -> groups holding its Sims
                List<Location> next = new List<Location>();
                foreach (List<int> g in order)
                {
                    Dictionary<int, int> votes = new Dictionary<int, int>();
                    foreach (int i in g) { int pid; if (mPrev.TryGetValue(sims[i].Id, out pid)) { int v; votes.TryGetValue(pid, out v); votes[pid] = v + 1; } }
                    if (votes.Count > 1) Merges += votes.Count - 1;
                    foreach (int pid in votes.Keys) { int c; prevParts.TryGetValue(pid, out c); prevParts[pid] = c + 1; }
                    int id = -1, best = 0;
                    foreach (KeyValuePair<int, int> v in votes) if (!taken.ContainsKey(v.Key) && (v.Value > best || (v.Value == best && v.Key < id))) { id = v.Key; best = v.Value; }
                    if (id < 0) id = mNextId++;
                    taken[id] = true;
                    Location loc = new Location { Id = id, MinX = float.MaxValue, MinZ = float.MaxValue, MaxX = float.MinValue, MaxZ = float.MinValue };
                    foreach (int i in g)
                    {
                        loc.Sims.Add(sims[i].Id);
                        loc.MinX = Math.Min(loc.MinX, sims[i].X); loc.MaxX = Math.Max(loc.MaxX, sims[i].X);
                        loc.MinZ = Math.Min(loc.MinZ, sims[i].Z); loc.MaxZ = Math.Max(loc.MaxZ, sims[i].Z);
                        if (sims[i].Selected) loc.Camera = true;
                    }
                    if (g == camG) loc.Camera = true;
                    loc.Target = forced > 0 ? forced : Math.Max(loc.Camera ? 2048 : sec, MwSlotsCore.TierFor(Math.Max(loc.MaxX - loc.MinX, loc.MaxZ - loc.MinZ)));
                    Location old;
                    if (forced > 0 || !mPrevLoc.TryGetValue(id, out old)) loc.Tier = loc.Target;   // new: at its target
                    else if (loc.Target >= old.Tier) { loc.Tier = loc.Target; if (loc.Target > old.Tier) TierSteps++; }   // up at once
                    else
                    {
                        loc.DownSince = old.DownSince >= 0 ? old.DownSince : nowMin;
                        double dwell = old.Tier >= 2048 ? kDwellFrom2048Min : kDwellMin;
                        if (nowMin - loc.DownSince >= dwell) { loc.Tier = loc.Target; loc.DownSince = -1; TierSteps++; }
                        else loc.Tier = old.Tier;
                    }
                    next.Add(loc);
                }
                foreach (int c in prevParts.Values) if (c > 1) Splits += c - 1;
                // the home lot is a pocket when no location's disc covers it (§2.1 b)
                if (homeLot != 0)
                {
                    bool covered = false;
                    foreach (Location l in next)
                    {
                        float hr = l.Tier / 2f;
                        if (homeX >= l.MinX - hr && homeX <= l.MaxX + hr && homeZ >= l.MinZ - hr && homeZ <= l.MaxZ + hr) covered = true;
                    }
                    if (!covered) Pockets.Add(new Pocket { Lot = homeLot, X = homeX, Z = homeZ, Home = true });
                }
                Locations = next;
                mPrev = new Dictionary<ulong, int>();
                mPrevLoc = new Dictionary<int, Location>();
                foreach (Location l in next) { mPrevLoc[l.Id] = l; foreach (ulong s in l.Sims) mPrev[s] = l.Id; }
            }

            // the packer's input: locations, then pockets (ids from 100)
            public List<MwSlotsCore.Loc> ToSlots(Dictionary<int, MwSlotsCore.Slot> prevSlots)
            {
                List<MwSlotsCore.Loc> o = new List<MwSlotsCore.Loc>();
                foreach (Location l in Locations) o.Add(Prev(new MwSlotsCore.Loc { Id = l.Id, Tier = l.Tier, MinX = l.MinX, MinZ = l.MinZ, MaxX = l.MaxX, MaxZ = l.MaxZ }, prevSlots));
                int k = 100;
                foreach (Pocket p in Pockets) o.Add(Prev(new MwSlotsCore.Loc { Id = k++, Pocket = true, MinX = p.X, MaxX = p.X, MinZ = p.Z, MaxZ = p.Z }, prevSlots));
                return o;
            }

            static MwSlotsCore.Loc Prev(MwSlotsCore.Loc l, Dictionary<int, MwSlotsCore.Slot> prev)
            {
                MwSlotsCore.Slot s;
                if (prev != null && prev.TryGetValue(l.Id, out s) && s.Side == MwSlotsCore.SideCells(l.Tier)) { l.PrevX = s.X; l.PrevZ = s.Z; }
                return l;
            }

            public string Describe()
            {
                System.Text.StringBuilder s = new System.Text.StringBuilder();
                s.Append("locations " + Locations.Count + ", pockets " + Pockets.Count);
                foreach (Location l in Locations)
                    s.Append("; L" + l.Id + (l.Camera ? "*" : "") + " tier " + l.Tier + (l.Target != l.Tier ? "(->" + l.Target + ")" : "") + " sims " + l.Sims.Count
                        + " at (" + ((l.MinX + l.MaxX) / 2).ToString("F0") + ", " + ((l.MinZ + l.MaxZ) / 2).ToString("F0") + ") span " + Math.Max(l.MaxX - l.MinX, l.MaxZ - l.MinZ).ToString("F0"));
                foreach (Pocket p in Pockets) s.Append("; pocket " + (p.Home ? "home" : "hole") + " lot " + p.Lot.ToString("X") + " sims " + p.Sims + (p.Selected ? "*" : ""));
                return s.ToString();
            }

            public void Clear() { Locations.Clear(); Pockets.Clear(); mPrev.Clear(); mPrevLoc.Clear(); Splits = Merges = TierSteps = 0; mNextId = 1; }
        }

        static int Find(int[] p, int i) { while (p[i] != i) { p[i] = p[p[i]]; i = p[i]; } return i; }
        static void Union(int[] p, int a, int b) { a = Find(p, a); b = Find(p, b); if (a != b) p[Math.Max(a, b)] = Math.Min(a, b); }
    }
}
