// MW-8 checks (mods/atlas/src/MwSidecarCore.cs): the `slots` line and its strict reader, the geometry check, the load
// rebuild with the missing-sidecar fallback and the damaged-session rule (G-574).
using System;
using System.Collections.Generic;
using Atlas;

static partial class MwTest
{
    const string kKey = "0123456789abcdef-89abcdef";

    static MwSidecarCore.Slot SS(int id, bool cam, bool pocket, int tier, float x0, float z0, float x1, float z1, params ulong[] sims)
    {
        MwSidecarCore.Slot s = new MwSidecarCore.Slot { Id = id, Camera = cam, Pocket = pocket, Tier = tier, X0 = x0, Z0 = z0, X1 = x1, Z1 = z1 };
        s.Sims.AddRange(sims);
        return s;
    }
    static MwSidecarCore.File SF(bool moved, params MwSidecarCore.Slot[] slots)
    {
        MwSidecarCore.File f = new MwSidecarCore.File { Key = kKey, Ticks = 123456789012L, Moved = moved };
        f.Slots.AddRange(slots);
        return f;
    }
    static MwSidecarCore.SimAt At(ulong id, float x, float z) { return new MwSidecarCore.SimAt { Id = id, X = x, Z = z, Placed = true }; }
    static bool SameFile(MwSidecarCore.File a, MwSidecarCore.File b)
    {
        if (a.Key != b.Key || a.Ticks != b.Ticks || a.Moved != b.Moved || a.Slots.Count != b.Slots.Count) return false;
        for (int i = 0; i < a.Slots.Count; i++)
        {
            MwSidecarCore.Slot x = a.Slots[i], y = b.Slots[i];
            if (x.Id != y.Id || x.Tier != y.Tier || x.Ax != y.Ax || x.Az != y.Az || x.Camera != y.Camera || x.Pocket != y.Pocket
                || x.X0 != y.X0 || x.Z0 != y.Z0 || x.X1 != y.X1 || x.Z1 != y.Z1 || x.Sims.Count != y.Sims.Count) return false;
            for (int k = 0; k < x.Sims.Count; k++) if (x.Sims[k] != y.Sims[k]) return false;
        }
        return true;
    }

    static void SidecarTests()
    {
        string why;
        // ---- the line: pinned format, exact round trip ----
        MwSidecarCore.File one = SF(false, SS(1, true, false, 2048, 100.5f, -20, 2148.5f, 2028, 0xABCDEF0123456789UL, 5));
        string pinned = "{\"v\":1,\"key\":\"0123456789abcdef-89abcdef\",\"ticks\":123456789012,\"moved\":0,\"slots\":[{\"id\":1,\"cam\":1,\"pocket\":0,\"tier\":2048,\"rect\":[100.5,-20,2148.5,2028],\"off\":[0,0],\"sims\":[\"abcdef0123456789\",\"0000000000000005\"]}]}";
        Chk(MwSidecarCore.Line(one) == pinned, "sidecar: line format: " + MwSidecarCore.Line(one));
        MwSidecarCore.File three = SF(true, SS(1, true, false, 2048, 4096, 4096, 6144, 6144, 1, 2, ulong.MaxValue), SS(2, false, false, 1024, 6400, 4096, 7424, 5120, 7), SS(100, false, true, 0, 4096, 6400, 4608, 6912));
        three.Slots[0].Ax = -12; three.Slots[0].Az = 40; three.Slots[1].Ax = 2147483647; three.Slots[2].Az = -2147483647;
        MwSidecarCore.File odd = SF(false, SS(3, false, false, 512, 1234.5678f, -0.1f, 3.4e7f, 1e-3f));
        string line3 = MwSidecarCore.Line(three);
        Chk(SameFile(MwSidecarCore.Parse(line3, out why), three) && why == null && SameFile(MwSidecarCore.Parse(MwSidecarCore.Line(odd), out why), odd) && SameFile(MwSidecarCore.Parse(MwSidecarCore.Line(SF(false)), out why), SF(false)),
            "sidecar: write then read gives the same slots, offsets, Sims and floats bit for bit");
        bool prefixes = true;
        for (int i = 0; i < line3.Length; i++) if (MwSidecarCore.Parse(line3.Substring(0, i), out why) != null) prefixes = false;
        Chk(prefixes && MwSidecarCore.Parse(null, out why) == null && MwSidecarCore.Parse("{}", out why) == null && why == "format", "sidecar: every cut line is refused (" + line3.Length + " prefixes)");
        Chk(MwSidecarCore.Parse(line3 + "x", out why) == null && MwSidecarCore.Parse(line3.Replace("\"v\":1", "\"v\":2"), out why) == null && why == "version"
            && MwSidecarCore.Parse(line3.Replace("\"cam\":1", "\"cam\":2"), out why) == null && MwSidecarCore.Parse(line3.Replace("\"0000000000000007\"", "\"7\""), out why) == null
            && MwSidecarCore.Parse(line3.Replace(",\"off\"", ", \"off\""), out why) == null && MwSidecarCore.Parse(line3.Replace("6144", "NaN"), out why) == null, "sidecar: trailing text, another version, a bad flag, a short id, a space, NaN: refused");
        MwSidecarCore.File big = SF(false);
        for (int i = 0; i < 65; i++) big.Slots.Add(SS(i + 1, false, true, 0, i, 0, i + 1, 1));
        MwSidecarCore.File crowd = SF(false, SS(1, true, false, 512, 0, 0, 512, 512));
        for (int i = 0; i < 257; i++) crowd.Slots[0].Sims.Add((ulong)i + 1);
        Chk(MwSidecarCore.Line(big) == null && MwSidecarCore.Line(crowd) == null, "sidecar: over 64 slots or 256 Sims: no line");

        // ---- geometry ----
        Chk(MwSidecarCore.Check(one, 2048, 2048) == null && MwSidecarCore.Check(SF(false, SS(1, true, false, 512, 0, 0, 512, 512), SS(2, false, false, 512, 100, 100, 612, 612)), 2048, 2048) == null,
            "sidecar: not moved: any rectangles (one real world), offsets 0");
        MwSidecarCore.File off = SF(false, SS(1, true, false, 512, 0, 0, 512, 512)); off.Slots[0].Az = 1;
        Chk(MwSidecarCore.Check(off, 2048, 2048) != null && MwSidecarCore.Check(SF(false, SS(1, true, false, 512, 5, 0, 5, 512)), 2048, 2048) != null
            && MwSidecarCore.Check(SF(false, SS(1, true, false, 512, 0, 0, 512, 512), SS(1, false, false, 512, 600, 0, 700, 10)), 2048, 2048) != null
            && MwSidecarCore.Check(SF(false, SS(1, true, false, 512, 0, 0, 512, 512, 9), SS(2, false, false, 512, 600, 0, 700, 10, 9)), 2048, 2048) != null,
            "sidecar: refused: an offset with nothing moved, an empty rectangle, a slot twice, a Sim in two slots");
        Chk(MwSidecarCore.Check(three, 8192, 8192) == null, "sidecar: moved: slots on the cell grid in Q with a guard: " + MwSidecarCore.Check(three, 8192, 8192));
        Chk(MwSidecarCore.Check(three, 4096, 4096) != null && MwSidecarCore.Check(three, 200, 200) != null
            && MwSidecarCore.Check(SF(true, SS(1, true, false, 512, 4096, 4096, 4608, 4608), SS(2, false, false, 512, 4608, 4096, 5120, 4608)), 8192, 8192) != null
            && MwSidecarCore.Check(SF(true, SS(1, true, false, 512, 4100, 4096, 4612, 4608)), 8192, 8192) != null
            && MwSidecarCore.Check(SF(true, SS(1, true, false, 512, 3840, 4096, 4352, 4608)), 8192, 8192) != null,
            "sidecar: moved, refused: outside Q (a 4096 world), no Q, no guard, off the grid, below Q");
        MwSidecarCore.File far = SF(true, SS(1, true, false, 512, 32768, 32768, 33280, 33280), SS(2, false, false, 512, 65024, 65024, 65536, 65536));
        Chk(MwSidecarCore.Check(far, 65536, 65536) == null, "sidecar: Q from the world extents (65536 m): no world-size constant");
        MwSidecarCore.File nine = SF(true);
        for (int i = 0; i < 9; i++) nine.Slots.Add(SS(i + 1, i == 0, false, 512, 4096 + (i % 5) * 768, 4096 + (i / 5) * 768, 4608 + (i % 5) * 768, 4608 + (i / 5) * 768));
        string capWhy = MwSidecarCore.Check(nine, 8192, 8192);
        nine.Slots[8].Pocket = true;
        Chk(capWhy != null && capWhy.Contains("cap") && MwSidecarCore.Check(nine, 8192, 8192) == null, "sidecar: 9 locations over the cap of 8; 8 and a pocket fit");

        // ---- load rebuild ----
        MwSidecarCore.File two = SF(false, SS(1, true, false, 1024, 0, 0, 1024, 1024, 11, 12), SS(2, false, false, 512, 2000, 2000, 2512, 2512, 21), SS(100, false, true, 0, 3000, 3000, 3128, 3128, 31));
        string line2 = MwSidecarCore.Line(two);
        long tk = two.Ticks;
        MwSidecarCore.SimAt[] s = { At(11, 500, 500), At(12, 0, 1023.9f), At(21, 2100, 2100), At(31, 3064, 3064) };
        MwSidecarCore.Rebuilt r = MwSidecarCore.Rebuild(line2, kKey, tk, s, 4, 4096, 4096);
        Chk(r.State == MwSidecarCore.kOk && r.Listed == 4 && r.Members[1].Count == 2 && r.Members[2][0] == 21 && r.Members[100][0] == 31 && r.Gone + r.Unplaced + r.Joined + r.Strays == 0, "sidecar: load: every listed Sim in its slot: ok");
        r = MwSidecarCore.Rebuild(null, kKey, tk, s, 4, 4096, 4096);
        MwSidecarCore.Rebuilt r2 = MwSidecarCore.Rebuild(line2, "0123456789abcdef-00000000", tk, s, 4, 4096, 4096), r3 = MwSidecarCore.Rebuild(line2, kKey, tk + 1, s, 4, 4096, 4096),
            r4 = MwSidecarCore.Rebuild(line2.Substring(1), kKey, tk, s, 4, 4096, 4096), r5 = MwSidecarCore.Rebuild(MwSidecarCore.Line(off), kKey, tk, s, 4, 4096, 4096);
        Chk(r.State == MwSidecarCore.kMissing && r.Why == "no sidecar" && r2.State == MwSidecarCore.kMissing && r2.Why.Contains("key") && r3.State == MwSidecarCore.kMissing && r3.Why.Contains("stale")
            && r4.State == MwSidecarCore.kMissing && r5.State == MwSidecarCore.kMissing && r2.Members.Count == 0, "sidecar: none, another save, another clock, cut, bad geometry: missing (EA-coordinate clusters)");
        s[2] = At(21, 600, 600);   // the Sim of slot 2 stands in slot 1
        r = MwSidecarCore.Rebuild(line2, kKey, tk, s, 4, 4096, 4096);
        Chk(r.State == MwSidecarCore.kDamaged && r.Why.Contains("slot 2") && r.Members.Count == 0, "sidecar: a listed Sim outside its slot: damaged session: " + r.Why);
        s[2] = At(21, 2512, 2100);  // on the high edge: outside (half open)
        bool edge = MwSidecarCore.Rebuild(line2, kKey, tk, s, 4, 4096, 4096).State == MwSidecarCore.kDamaged;
        s[2] = At(21, 2000, 2000);  // on the low edge: inside
        Chk(edge && MwSidecarCore.Rebuild(line2, kKey, tk, s, 4, 4096, 4096).State == MwSidecarCore.kOk, "sidecar: rectangles are half open");
        s[2] = new MwSidecarCore.SimAt { Id = 21 };   // listed, no position
        MwSidecarCore.SimAt[] s6 = { s[0], s[2], At(77, 2200, 2200), At(78, 3900, 100), At(79, 3050, 3050), new MwSidecarCore.SimAt { Id = 80 } };
        r = MwSidecarCore.Rebuild(line2, kKey, tk, s6, 6, 4096, 4096);
        Chk(r.State == MwSidecarCore.kOk && r.Listed == 1 && r.Unplaced == 1 && r.Gone == 2 && r.Joined == 2 && r.Strays == 1 && r.Members[2].Count == 1 && r.Members[2][0] == 77 && r.Members[100][0] == 79,
            "sidecar: a gone or unplaced listed Sim proves nothing; an unlisted Sim joins the slot it stands in or is a stray");
        MwSidecarCore.File nest = SF(false, SS(100, false, true, 0, 400, 400, 528, 528), SS(1, true, false, 1024, 0, 0, 1024, 1024, 11));
        r = MwSidecarCore.Rebuild(MwSidecarCore.Line(nest), kKey, tk, new MwSidecarCore.SimAt[] { At(11, 10, 10), At(90, 450, 450) }, 2, 4096, 4096);
        Chk(r.State == MwSidecarCore.kOk && r.Members[1].Count == 2 && r.Members[100].Count == 0, "sidecar: an unlisted Sim inside a pocket and a location joins the location");

        // ---- MW-2: the offsets stand on the R-1 window of the same save (docs/049 §7) ----
        string l3 = MwSidecarCore.Line(three);
        MwSidecarCore.SimAt[] none = new MwSidecarCore.SimAt[0];
        MwSidecarCore.Rebuilt m0 = MwSidecarCore.Rebuild(l3, kKey, three.Ticks, none, 0, 8192, 8192, false), m1 = MwSidecarCore.Rebuild(l3, kKey, three.Ticks, none, 0, 8192, 8192, true);
        Chk(l3 != null && m0.State == MwSidecarCore.kMissing && m0.Why.Contains("R-1") && m0.File == null && m1.State == MwSidecarCore.kOk, "sidecar: moved slots without the R-1 window of this save count as missing: " + m0.Why + " / " + m1.Why);
        Chk(MwSidecarCore.Rebuild(MwSidecarCore.Line(nest), kKey, tk, new MwSidecarCore.SimAt[] { At(11, 10, 10), At(90, 450, 450) }, 2, 4096, 4096, false).State == MwSidecarCore.kOk,
            "sidecar: a line that moved nothing needs nothing from R-1 (the single window)");

        // ---- fuzz: random files round trip; Sims at their slot centres rebuild ok ----
        Random rnd = new Random(574);
        int bad = 0;
        for (int i = 0; i < 400 && bad == 0; i++)
        {
            MwSidecarCore.File f = SF(false);
            f.Ticks = (long)(rnd.NextDouble() * 1e15);
            int ns = rnd.Next(9);   // at most the cap of 8 locations
            List<MwSidecarCore.SimAt> sims = new List<MwSidecarCore.SimAt>();
            ulong next = 1;
            for (int k = 0; k < ns; k++)
            {
                float x = (float)(rnd.NextDouble() * 60000 - 100), z = (float)(rnd.NextDouble() * 60000 - 100), w = 64 + (float)rnd.NextDouble() * 4000;
                MwSidecarCore.Slot t = SS(k + 1, k == 0, rnd.Next(4) == 0, 512 << rnd.Next(3), x, z, x + w, z + w);
                for (int q = rnd.Next(4); q > 0; q--) { ulong id = next++ * 0x9E3779B97F4A7C15UL; t.Sims.Add(id); sims.Add(At(id, x + w / 2, z + w / 2)); }
                f.Slots.Add(t);
            }
            string l = MwSidecarCore.Line(f);
            MwSidecarCore.File g = MwSidecarCore.Parse(l, out why);
            if (g == null || !SameFile(f, g) || MwSidecarCore.Line(g) != l) { bad++; continue; }
            MwSidecarCore.Rebuilt rb = MwSidecarCore.Rebuild(l, kKey, f.Ticks, sims.ToArray(), sims.Count, 65536, 65536);
            if (rb.State != MwSidecarCore.kOk || rb.Listed != sims.Count) bad++;
        }
        Chk(bad == 0, "sidecar fuzz: 400 random files read back equal and rebuild (" + bad + " bad)");
    }
}
