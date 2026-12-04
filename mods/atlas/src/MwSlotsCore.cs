// MW-1 slot packer (docs/049 §3, §6.5; docs/069). Pure, offline-tested (tools/selftest/multiwindow). Places one square
// slot per household location (and per pocket) on the 256 m terrain cell grid of Q, the top binade quadrant of the loaded
// EA world, with a guard band between any two slots' content. Q is read from the world extents at use (no world-size
// constant). When the slots do not fit, or there are more than kCap locations, the docs/049 §6.5 policy answers: merge
// the two nearest locations when the merged window fits the 2048 m tier, else a world switch.
// Logging only today (MultiWindow.cs): nothing moves content into a slot until MW-2 (masked slide).
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class MwSlotsCore
    {
        public const int kVersion = 1;
        public const float kCellM = 256f;      // EA terrain cell: the step of every exact move (docs/022 §8.8), not a world size
        public const float kGuardM = 256f;     // §3.2: routing refs <= 4 chunks, goal snap band <= 200 m, physics, audio 200 m
        public const float kLotDiscM = 256f;   // §2.3: the 512 tier radius, the least a household Sim's window covers
        public const int kMergeMaxTier = 2048; // §6.5: a merged window must fit this tier
        public const int kCap = 8;             // §2.5, G-584: household locations; pockets do not count

        // Q on one axis: [p, min(2p, size)) with p the largest power of two below size (docs/049 fact 1: whole-cell moves
        // inside one binade are exact). size = the world's max coordinate (EA worlds start at 0). false: no whole cell.
        public static bool Quadrant(float size, out float lo, out int cells)
        {
            lo = 0; cells = 0;
            if (!(size > kCellM)) return false;
            float p = kCellM;
            while (p * 2 < size) p *= 2;
            lo = p;
            cells = (int)((Math.Min(2 * p, size) - p) / kCellM);
            return cells > 0;
        }

        public static int GuardCells { get { return (int)Math.Ceiling(kGuardM / kCellM); } }

        // slot side in cells for a tier (metres); tier <= 0 = a pocket: 2 x 2 cells hold a lot of <= 64 m at any offset
        public static int SideCells(int tierM) { return tierM <= 0 ? 2 : (int)Math.Ceiling(tierM / kCellM); }

        // the least standard tier (512, 1024, 2048, then doubling) whose diameter covers a span plus one lot disc each side
        public static int TierFor(float spanM)
        {
            int t = 512;
            while (t < spanM + 2 * kLotDiscM) t *= 2;
            return t;
        }

        public sealed class Loc
        {
            public int Id, Tier;            // Tier in metres; 0 = pocket
            public bool Pocket;
            public float MinX, MinZ, MaxX, MaxZ;   // members' extent in world metres (a pocket: its lot point)
            public int PrevX = -1, PrevZ = -1;     // last slot (cells in Q), kept when it still fits
            public float Cx { get { return (MinX + MaxX) / 2; } }
            public float Cz { get { return (MinZ + MaxZ) / 2; } }
            public float Span { get { return Math.Max(MaxX - MinX, MaxZ - MinZ); } }
        }

        public struct Slot { public int Id, X, Z, Side; }   // cells from Q's low corner

        public sealed class Plan
        {
            public bool Ok, WorldSwitch;
            public float QLoX, QLoZ; public int QX, QZ;
            public Slot[] Slots = new Slot[0];
            public List<Loc> Locs = new List<Loc>();          // after merges
            public List<string> Merges = new List<string>();
            public string Why = "";
        }

        // Pack sides into a qx x qz grid with g guard cells between slots: each slot takes side + g on +x / +z and the grid
        // grows by g, so slot contents stay >= g cells apart and inside Q. Prior positions first, then first fit largest
        // first; when that fails, a fresh pack (a re-pack by exact moves, §3.1).
        public static bool Pack(int qx, int qz, int g, Loc[] locs, int[] sides, out Slot[] slots)
        {
            if (TryPack(qx, qz, g, locs, sides, true, out slots)) return true;
            return TryPack(qx, qz, g, locs, sides, false, out slots);
        }

        static bool TryPack(int qx, int qz, int g, Loc[] locs, int[] sides, bool keep, out Slot[] slots)
        {
            int w = qx + g, h = qz + g, n = locs.Length;
            bool[] used = new bool[w * h];
            slots = new Slot[n];
            bool[] done = new bool[n];
            if (keep)
                for (int i = 0; i < n; i++)
                    if (locs[i].PrevX >= 0 && Put(used, w, h, locs[i].PrevX, locs[i].PrevZ, sides[i] + g)) { done[i] = true; slots[i] = new Slot { Id = locs[i].Id, X = locs[i].PrevX, Z = locs[i].PrevZ, Side = sides[i] }; }
            List<int> rest = new List<int>();
            for (int i = 0; i < n; i++) if (!done[i]) rest.Add(i);
            rest.Sort(delegate (int a, int b) { return sides[a] != sides[b] ? sides[b] - sides[a] : a - b; });
            foreach (int i in rest)
            {
                int s = sides[i] + g; bool put = false;
                for (int z = 0; z + s <= h && !put; z++)
                    for (int x = 0; x + s <= w && !put; x++)
                        if (Put(used, w, h, x, z, s)) { put = true; slots[i] = new Slot { Id = locs[i].Id, X = x, Z = z, Side = sides[i] }; }
                if (!put) return false;
            }
            return true;
        }

        static bool Put(bool[] used, int w, int h, int x, int z, int s)
        {
            if (x < 0 || z < 0 || x + s > w || z + s > h) return false;
            for (int j = z; j < z + s; j++) for (int i = x; i < x + s; i++) if (used[j * w + i]) return false;
            for (int j = z; j < z + s; j++) for (int i = x; i < x + s; i++) used[j * w + i] = true;
            return true;
        }

        // The packer with the §6.5 policy. worldX / worldZ: the loaded world's extents in metres, read at use.
        public static Plan Place(float worldX, float worldZ, List<Loc> input)
        {
            Plan p = new Plan();
            float lx, lz; int qx, qz;
            if (!Quadrant(worldX, out lx, out qx) || !Quadrant(worldZ, out lz, out qz)) { p.Why = "world smaller than one cell"; return p; }
            p.QLoX = lx; p.QLoZ = lz; p.QX = qx; p.QZ = qz;
            List<Loc> locs = new List<Loc>(input);
            while (true)
            {
                int real = 0;
                foreach (Loc l in locs) if (!l.Pocket) real++;
                Slot[] slots = null;
                bool fits = real <= kCap;
                if (fits)
                {
                    Loc[] a = locs.ToArray();
                    int[] sides = new int[a.Length];
                    // alone, a location takes at most the whole Q (the single window of docs/022)
                    for (int i = 0; i < a.Length; i++) sides[i] = Math.Min(SideCells(a[i].Tier), Math.Min(qx, qz));
                    fits = Pack(qx, qz, GuardCells, a, sides, out slots);
                }
                if (fits) { p.Ok = true; p.Slots = slots; p.Locs = locs; return p; }
                string why = real > kCap ? real + " locations over the cap of " + kCap : "slots do not fit Q " + qx + "x" + qz;
                int bi = -1, bj = -1; float best = float.MaxValue;
                for (int i = 0; i < locs.Count; i++)
                    for (int j = i + 1; j < locs.Count; j++)
                    {
                        if (locs[i].Pocket || locs[j].Pocket) continue;
                        float dx = locs[i].Cx - locs[j].Cx, dz = locs[i].Cz - locs[j].Cz, d = dx * dx + dz * dz;
                        if (d < best) { best = d; bi = i; bj = j; }
                    }
                if (bi < 0) { p.WorldSwitch = true; p.Why = why + "; no pair to merge"; p.Locs = locs; return p; }
                Loc m = Merge(locs[bi], locs[bj]);
                if (m.Tier > kMergeMaxTier)
                {
                    p.WorldSwitch = true; p.Locs = locs;
                    p.Why = why + "; nearest pair L" + locs[bi].Id + "+L" + locs[bj].Id + " needs " + m.Tier + " m > " + kMergeMaxTier;
                    return p;
                }
                p.Merges.Add("L" + locs[bi].Id + "+L" + locs[bj].Id + " -> " + m.Tier + " m (" + why + ")");
                locs.RemoveAt(bj); locs[bi] = m;
            }
        }

        public static Loc Merge(Loc a, Loc b)
        {
            Loc m = new Loc
            {
                Id = Math.Min(a.Id, b.Id),
                MinX = Math.Min(a.MinX, b.MinX), MinZ = Math.Min(a.MinZ, b.MinZ), MaxX = Math.Max(a.MaxX, b.MaxX), MaxZ = Math.Max(a.MaxZ, b.MaxZ),
            };
            m.Tier = Math.Max(Math.Max(a.Tier, b.Tier), TierFor(m.Span));
            m.PrevX = a.Id <= b.Id ? a.PrevX : b.PrevX; m.PrevZ = a.Id <= b.Id ? a.PrevZ : b.PrevZ;
            return m;
        }

        // content of two slots: inside Q and >= g cells apart on at least one axis (the self-check's invariant)
        public static bool GuardOk(Slot a, Slot b, int g)
        {
            return a.X + a.Side + g <= b.X || b.X + b.Side + g <= a.X || a.Z + a.Side + g <= b.Z || b.Z + b.Side + g <= a.Z;
        }

        public static string Describe(Plan p)
        {
            System.Text.StringBuilder s = new System.Text.StringBuilder();
            s.Append(p.Ok ? "fits" : p.WorldSwitch ? "world-switch (" + p.Why + ")" : "none (" + p.Why + ")");
            s.Append(" Q lo (" + p.QLoX + ", " + p.QLoZ + ") " + p.QX + "x" + p.QZ + " cells");
            foreach (string m in p.Merges) s.Append("; merge " + m);
            foreach (Slot sl in p.Slots) s.Append("; L" + sl.Id + "@(" + sl.X + "," + sl.Z + ")x" + sl.Side);
            return s.ToString();
        }
    }
}
