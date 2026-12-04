// MW-8 sidecar `slots`, pure part (docs/049 §7, G-574; docs/handoff/mw-next-1204.md). Offline-tested
// (tools/selftest/multiwindow). Nothing of this goes into the .sims3: one JSON line beside the save says, per live slot,
// its rectangle in EA metres, its EA -> Atlas offset in whole 256 m cells and the household-scope Sims that were in it.
//   Line / Parse: the line and its strict reader (our own writer is the only source: any other shape is "format").
//   Check: the geometry a line must have. Not moved (no masked slide has run, MW-2): every offset 0. Moved: every
//     rectangle on the cell grid inside Q of the loaded world, any two a guard apart, at most kCap locations.
//   Rebuild: the load rule. Missing or mismatched line (none, format, another save's key, another clock, bad geometry):
//     kMissing, the caller clusters the household Sims in EA coordinates as without a sidecar and counts
//     mwSidecarMissing. A line of this very save that names a Sim which now stands outside its slot: kDamaged (the
//     R-1 WindowCheck rule: the saved positions cannot be placed in the Atlas world). Else kOk with each slot's members.
// The R-1 line and this one (settled 2026-12-04, docs/049 §7): two files of one save, <key>.rebase.jsonl and
//   <key>.slots.jsonl, joined by the key and the clock. The R-1 line keeps its format ({"atlasRebase":2,..}): its file
//   already has a key "slots" (the atlasWindow line's string of region per terrain cell) and its readers find fields by
//   name anywhere in a line, so an array of slots there could be taken for another field. `off` is a slot's extra shift
//   in cells on top of the R-1 line's shift (the per-cell site H table of the slide). So a line that moved nothing
//   needs nothing from R-1, and a moved line can be placed only on the R-1 window of the same save: without it the line
//   counts as missing.
// Household rule: only a Sim the line itself lists can prove damage. A household-scope Sim the line does not list joins
// the slot it stands in, or is a stray (its own location in EA coordinates); a listed Sim that is gone or has no
// position proves nothing. Unknown scope counts as household on both sides (the caller's list).
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Atlas
{
    public static class MwSidecarCore
    {
        public const int kVersion = 1;
        public const int kOk = 0, kMissing = 1, kDamaged = 2;
        public const int kMaxSlots = 64, kMaxSims = 256, kMaxChars = 16000;

        public sealed class Slot
        {
            public int Id, Tier, Ax, Az;      // A: Atlas = EA + A * 256 m
            public bool Camera, Pocket;
            public float X0, Z0, X1, Z1;      // live rectangle, EA metres, half open
            public List<ulong> Sims = new List<ulong>();   // SimDescription ids
            public bool Has(float x, float z) { return x >= X0 && x < X1 && z >= Z0 && z < Z1; }
        }

        public sealed class File
        {
            public string Key = "";           // ParkCore.PlaceKey of the save
            public long Ticks;                // the sim clock at the save
            public bool Moved;                // a masked slide has moved content into slots
            public List<Slot> Slots = new List<Slot>();
        }

        static string F(float v) { return v.ToString("R", CultureInfo.InvariantCulture); }

        // null when the line would not fit (too many slots or Sims): the caller writes nothing and says so
        public static string Line(File f)
        {
            if (f.Slots.Count > kMaxSlots) return null;
            StringBuilder s = new StringBuilder();
            s.Append("{\"v\":" + kVersion + ",\"key\":\"" + f.Key + "\",\"ticks\":" + f.Ticks + ",\"moved\":" + (f.Moved ? 1 : 0) + ",\"slots\":[");
            int sims = 0;
            for (int i = 0; i < f.Slots.Count; i++)
            {
                Slot t = f.Slots[i];
                s.Append((i > 0 ? "," : "") + "{\"id\":" + t.Id + ",\"cam\":" + (t.Camera ? 1 : 0) + ",\"pocket\":" + (t.Pocket ? 1 : 0) + ",\"tier\":" + t.Tier
                    + ",\"rect\":[" + F(t.X0) + "," + F(t.Z0) + "," + F(t.X1) + "," + F(t.Z1) + "],\"off\":[" + t.Ax + "," + t.Az + "],\"sims\":[");
                for (int k = 0; k < t.Sims.Count; k++) s.Append((k > 0 ? "," : "") + "\"" + t.Sims[k].ToString("x16") + "\"");
                s.Append("]}");
                sims += t.Sims.Count;
            }
            s.Append("]}");
            return sims > kMaxSims || s.Length > kMaxChars ? null : s.ToString();
        }

        // a strict cursor over our own line
        sealed class Cur
        {
            public string S; public int I;
            public bool Lit(string t) { if (string.CompareOrdinal(S, I, t, 0, t.Length) != 0) return false; I += t.Length; return true; }
            string Num()
            {
                int j = I;
                while (j < S.Length && (char.IsDigit(S[j]) || S[j] == '-' || S[j] == '+' || S[j] == '.' || S[j] == 'E' || S[j] == 'e')) j++;
                string t = S.Substring(I, j - I); I = j;
                return t;
            }
            public bool Long(out long v) { return long.TryParse(Num(), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out v); }
            public bool Int(out int v) { long l; bool ok = Long(out l) && l >= int.MinValue && l <= int.MaxValue; v = ok ? (int)l : 0; return ok; }
            public bool Bit(out bool v) { int i; bool ok = Int(out i) && (i == 0 || i == 1); v = ok && i == 1; return ok; }
            public bool Flt(out float v) { return float.TryParse(Num(), NumberStyles.Float, CultureInfo.InvariantCulture, out v) && !float.IsNaN(v) && !float.IsInfinity(v); }
            public bool Str(out string v)
            {
                v = null;
                if (I >= S.Length || S[I] != '"') return false;
                int e = S.IndexOf('"', I + 1);
                if (e < 0) return false;
                v = S.Substring(I + 1, e - I - 1); I = e + 1;
                return v.IndexOf('\\') < 0;
            }
        }

        // null + why ("format", "version") when the line is not one of ours
        public static File Parse(string line, out string why)
        {
            why = "format";
            if (string.IsNullOrEmpty(line) || line.Length > kMaxChars) return null;
            Cur c = new Cur { S = line.Trim() };
            File f = new File();
            int v;
            if (!c.Lit("{\"v\":") || !c.Int(out v)) return null;
            if (v != kVersion) { why = "version"; return null; }
            if (!c.Lit(",\"key\":") || !c.Str(out f.Key) || !c.Lit(",\"ticks\":") || !c.Long(out f.Ticks) || !c.Lit(",\"moved\":") || !c.Bit(out f.Moved) || !c.Lit(",\"slots\":[")) return null;
            while (!c.Lit("]"))
            {
                Slot t = new Slot();
                if (f.Slots.Count >= kMaxSlots || (f.Slots.Count > 0 && !c.Lit(","))) return null;
                if (!c.Lit("{\"id\":") || !c.Int(out t.Id) || !c.Lit(",\"cam\":") || !c.Bit(out t.Camera) || !c.Lit(",\"pocket\":") || !c.Bit(out t.Pocket) || !c.Lit(",\"tier\":") || !c.Int(out t.Tier)
                    || !c.Lit(",\"rect\":[") || !c.Flt(out t.X0) || !c.Lit(",") || !c.Flt(out t.Z0) || !c.Lit(",") || !c.Flt(out t.X1) || !c.Lit(",") || !c.Flt(out t.Z1)
                    || !c.Lit("],\"off\":[") || !c.Int(out t.Ax) || !c.Lit(",") || !c.Int(out t.Az) || !c.Lit("],\"sims\":[")) return null;
                while (!c.Lit("]"))
                {
                    string h; ulong id;
                    if (t.Sims.Count >= kMaxSims || (t.Sims.Count > 0 && !c.Lit(",")) || !c.Str(out h) || h.Length != 16
                        || !ulong.TryParse(h, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out id)) return null;
                    t.Sims.Add(id);
                }
                if (!c.Lit("}")) return null;
                f.Slots.Add(t);
            }
            if (!c.Lit("}") || c.I != c.S.Length) return null;
            why = null;
            return f;
        }

        // null when the geometry holds, else why. worldX / worldZ: the loaded world's extents, read at use.
        public static string Check(File f, float worldX, float worldZ)
        {
            int real = 0;
            Dictionary<int, bool> ids = new Dictionary<int, bool>();
            Dictionary<ulong, bool> sims = new Dictionary<ulong, bool>();
            float lx = 0, lz = 0; int qx = 0, qz = 0;
            if (f.Moved && (!MwSlotsCore.Quadrant(worldX, out lx, out qx) || !MwSlotsCore.Quadrant(worldZ, out lz, out qz))) return "moved slots in a world with no Q";
            for (int i = 0; i < f.Slots.Count; i++)
            {
                Slot t = f.Slots[i];
                if (ids.ContainsKey(t.Id)) return "slot " + t.Id + " twice";
                ids[t.Id] = true;
                if (!t.Pocket) real++;
                if (!(t.X0 < t.X1) || !(t.Z0 < t.Z1)) return "slot " + t.Id + " has an empty rectangle";
                foreach (ulong s in t.Sims) { if (sims.ContainsKey(s)) return "a Sim in two slots"; sims[s] = true; }
                if (!f.Moved) { if (t.Ax != 0 || t.Az != 0) return "slot " + t.Id + " has an offset but nothing moved"; continue; }
                float c = MwSlotsCore.kCellM;
                if (t.X0 < lx || t.Z0 < lz || t.X1 > lx + qx * c || t.Z1 > lz + qz * c) return "slot " + t.Id + " outside Q";
                if ((t.X0 - lx) % c != 0 || (t.Z0 - lz) % c != 0 || (t.X1 - lx) % c != 0 || (t.Z1 - lz) % c != 0) return "slot " + t.Id + " off the cell grid";
                for (int j = 0; j < i; j++)
                {
                    Slot o = f.Slots[j];
                    float g = MwSlotsCore.kGuardM;
                    if (!(t.X1 + g <= o.X0 || o.X1 + g <= t.X0 || t.Z1 + g <= o.Z0 || o.Z1 + g <= t.Z0)) return "slots " + o.Id + " and " + t.Id + " closer than the guard";
                }
            }
            if (real > MwSlotsCore.kCap) return real + " locations over the cap";
            return null;
        }

        public struct SimAt { public ulong Id; public float X, Z; public bool Placed; }   // Id: the SimDescription id

        public sealed class Rebuilt
        {
            public int State = kMissing;
            public string Why = "";
            public File File;
            public Dictionary<int, List<ulong>> Members = new Dictionary<int, List<ulong>>();   // slot id -> the Sims in it now
            public int Listed, Joined, Strays, Gone, Unplaced;
        }

        // line: the sidecar's text or null. key / ticks: the loaded save's. sims: every household-scope Sim now.
        // r1Window: the R-1 window of this save is in place (its restore is on and the session is not damaged).
        public static Rebuilt Rebuild(string line, string key, long ticks, SimAt[] sims, int n, float worldX, float worldZ) { return Rebuild(line, key, ticks, sims, n, worldX, worldZ, true); }
        public static Rebuilt Rebuild(string line, string key, long ticks, SimAt[] sims, int n, float worldX, float worldZ, bool r1Window)
        {
            Rebuilt r = new Rebuilt();
            if (string.IsNullOrEmpty(line)) { r.Why = "no sidecar"; return r; }
            string why;
            File f = Parse(line, out why);
            if (f == null) { r.Why = why; return r; }
            if (f.Key != key) { r.Why = "another save's key"; return r; }
            if (f.Ticks != ticks) { r.Why = "stale (clock " + f.Ticks + ", save " + ticks + ")"; return r; }
            why = Check(f, worldX, worldZ);
            if (why != null) { r.Why = why; return r; }
            if (f.Moved && !r1Window) { r.Why = "moved slots without the R-1 window of this save"; return r; }
            r.File = f;
            Dictionary<ulong, int> at = new Dictionary<ulong, int>();
            for (int i = 0; i < n; i++) at[sims[i].Id] = i;
            Dictionary<ulong, bool> listed = new Dictionary<ulong, bool>();
            foreach (Slot t in f.Slots)
            {
                List<ulong> m = new List<ulong>();
                r.Members[t.Id] = m;
                foreach (ulong s in t.Sims)
                {
                    int i;
                    listed[s] = true;
                    if (!at.TryGetValue(s, out i)) { r.Gone++; continue; }
                    if (!sims[i].Placed) { r.Unplaced++; continue; }
                    if (!t.Has(sims[i].X, sims[i].Z))
                    {
                        r.State = kDamaged; r.Members.Clear();
                        r.Why = "Sim " + s.ToString("x16") + " of slot " + t.Id + " is outside it at (" + sims[i].X.ToString("F0", CultureInfo.InvariantCulture) + ", " + sims[i].Z.ToString("F0", CultureInfo.InvariantCulture) + ")";
                        return r;
                    }
                    m.Add(s); r.Listed++;
                }
            }
            for (int i = 0; i < n; i++)
            {
                if (listed.ContainsKey(sims[i].Id) || !sims[i].Placed) continue;
                Slot home = null;
                foreach (Slot t in f.Slots) if (t.Has(sims[i].X, sims[i].Z) && (home == null || (home.Pocket && !t.Pocket))) home = t;
                if (home == null) { r.Strays++; continue; }
                r.Members[home.Id].Add(sims[i].Id); r.Joined++;
            }
            r.State = kOk;
            return r;
        }
    }
}
