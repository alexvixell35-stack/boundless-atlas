using System;
using System.Collections.Generic;
using Atlas;

static partial class MwTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    static MwSlotsCore.Loc L(int id, int tier, float x, float z) { return new MwSlotsCore.Loc { Id = id, Tier = tier, Pocket = tier == 0, MinX = x, MaxX = x, MinZ = z, MaxZ = z }; }

    // every slot inside Q, pairwise guard, one slot per location, cap kept
    static bool Valid(MwSlotsCore.Plan p)
    {
        if (!p.Ok) return false;
        int g = MwSlotsCore.GuardCells, real = 0;
        if (p.Slots.Length != p.Locs.Count) return false;
        foreach (MwSlotsCore.Loc l in p.Locs) if (!l.Pocket) real++;
        if (real > MwSlotsCore.kCap) return false;
        for (int i = 0; i < p.Slots.Length; i++)
        {
            MwSlotsCore.Slot a = p.Slots[i];
            if (a.X < 0 || a.Z < 0 || a.X + a.Side > p.QX || a.Z + a.Side > p.QZ) return false;
            for (int j = i + 1; j < p.Slots.Length; j++) if (!MwSlotsCore.GuardOk(a, p.Slots[j], g)) return false;
        }
        return true;
    }

    // geometry only (no cap): how many slots of one tier the packer fits in Q
    static int MaxWindows(float world, int tier)
    {
        float lo; int q, k = 0;
        MwSlotsCore.Quadrant(world, out lo, out q);
        while (k <= 64)
        {
            MwSlotsCore.Loc[] l = new MwSlotsCore.Loc[k + 1];
            int[] sides = new int[k + 1];
            for (int i = 0; i <= k; i++) { l[i] = L(i + 1, tier, 0, 0); sides[i] = MwSlotsCore.SideCells(tier); }
            MwSlotsCore.Slot[] s;
            if (!MwSlotsCore.Pack(q, q, MwSlotsCore.GuardCells, l, sides, out s)) return k;
            k++;
        }
        return k;
    }

    static int Main()
    {
        float lo; int c;
        // ---- MW-1: Q from the world extents ----
        Chk(MwSlotsCore.Quadrant(8192, out lo, out c) && lo == 4096 && c == 16, "8192 m: Q [4096, 8192), 16 cells");
        Chk(MwSlotsCore.Quadrant(4096, out lo, out c) && lo == 2048 && c == 8, "4096 m: Q [2048, 4096), 8 cells");
        Chk(MwSlotsCore.Quadrant(2048, out lo, out c) && lo == 1024 && c == 4, "2048 m: Q [1024, 2048), 4 cells");
        Chk(MwSlotsCore.Quadrant(5000, out lo, out c) && lo == 4096 && c == 3, "5000 m: Q [4096, 5000), 3 whole cells");
        Chk(MwSlotsCore.Quadrant(65536, out lo, out c) && lo == 32768 && c == 128, "65536 m: no world-size constant");
        Chk(!MwSlotsCore.Quadrant(200, out lo, out c) && !MwSlotsCore.Quadrant(0, out lo, out c), "under one cell or unknown: no Q");
        Chk(MwSlotsCore.GuardCells == 1 && MwSlotsCore.SideCells(512) == 2 && MwSlotsCore.SideCells(1024) == 4 && MwSlotsCore.SideCells(2048) == 8 && MwSlotsCore.SideCells(0) == 2, "guard 1 cell; tiers 2 / 4 / 8 cells; pocket 2");
        Chk(MwSlotsCore.TierFor(0) == 512 && MwSlotsCore.TierFor(600) == 2048 && MwSlotsCore.TierFor(1536) == 2048 && MwSlotsCore.TierFor(1537) == 4096, "TierFor: span + one lot disc each side");

        // ---- packings for 1..8 locations on 8192: camera 2048 + secondaries ----
        for (int k = 1; k <= 8; k++)
        {
            List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc>();
            l.Add(L(1, 2048, 5000, 5000));
            for (int i = 2; i <= k; i++) l.Add(L(i, 512, i * 3000f, 0));
            MwSlotsCore.Plan p = MwSlotsCore.Place(8192, 8192, l);
            Chk(Valid(p) && p.Merges.Count == 0, "8192: 2048 + " + (k - 1) + " x 512 packs: " + MwSlotsCore.Describe(p));
        }
        for (int k = 1; k <= 8; k++)
        {
            List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc>();
            for (int i = 1; i <= k; i++) l.Add(L(i, 1024, i * 3000f, 0));
            MwSlotsCore.Plan p = MwSlotsCore.Place(8192, 8192, l);
            Chk(Valid(p) && p.Merges.Count == 0, "8192: " + k + " x 1024 packs (9 fit: 3 per axis)");
        }
        {
            List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc> { L(1, 2048, 0, 0) };
            for (int i = 2; i <= 5; i++) l.Add(L(i, 1024, i * 3000f, 0));
            Chk(Valid(MwSlotsCore.Place(8192, 8192, l)), "8192: 2048 + 4 x 1024 (docs/049 §3.1 table) packs");
            l.Add(L(6, 0, 7000, 7000)); l.Add(L(7, 0, 9000, 9000));
            MwSlotsCore.Plan p = MwSlotsCore.Place(8192, 8192, l);
            Chk(Valid(p), "8192: 2048 + 4 x 1024 + 2 pockets packs");
        }
        {   // §3.1 table says 2048 + 2 x 2048 fits by area (243 of 256 cells); as squares with a guard it does not
            List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc> { L(1, 2048, 0, 0), L(2, 2048, 9000, 0), L(3, 2048, 0, 9000) };
            MwSlotsCore.Plan p = MwSlotsCore.Place(8192, 8192, l);
            Chk(!p.Ok && p.WorldSwitch, "8192: 3 x 2048 do not pack as squares; far apart: world switch");
            l = new List<MwSlotsCore.Loc> { L(1, 2048, 0, 0), L(2, 2048, 9000, 0) };
            Chk(!MwSlotsCore.Place(8192, 8192, l).Ok, "8192: 2 x 2048 do not pack either (8 + 1 + 8 > 16)");
        }
        // ---- refusal = the §6.5 policy ----
        {
            List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc>();
            for (int i = 1; i <= 9; i++) l.Add(L(i, 512, i * 3000f, 0));
            l[8].MinX = l[8].MaxX = l[7].MinX + 300;   // the 9th 300 m from the 8th
            MwSlotsCore.Plan p = MwSlotsCore.Place(8192, 8192, l);
            Chk(Valid(p) && p.Merges.Count == 1 && p.Locs.Count == 8 && p.Merges[0].StartsWith("L8+L9"), "9 locations: the nearest pair merges, 8 pack: " + MwSlotsCore.Describe(p));
            l[8].MinX = l[8].MaxX = 40000;
            for (int i = 0; i < 9; i++) { l[i].MinX = l[i].MaxX = i * 3000f; }
            p = MwSlotsCore.Place(8192, 8192, l);
            Chk(!p.Ok && p.WorldSwitch && p.Why.Contains("over the cap"), "9 locations 3 km apart: no merge fits 2048: world switch");
        }
        {
            List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc> { L(1, 2048, 2969, 1220), L(2, 1024, 3500, 1500) };
            MwSlotsCore.Plan p = MwSlotsCore.Place(4096, 4096, l);
            Chk(Valid(p) && p.Merges.Count == 1 && p.Locs[0].Tier == 2048, "4096: 2048 + 1024 do not fit; 600 m apart: merged to 2048");
            l = new List<MwSlotsCore.Loc> { L(1, 2048, 2969, 1220), L(2, 1024, 437, 2968) };
            p = MwSlotsCore.Place(4096, 4096, l);
            Chk(!p.Ok && p.WorldSwitch && p.Why.Contains("needs"), "4096: 2048 + 1024 3 km apart: world switch");
        }
        {   // a lone location takes at most the whole Q
            MwSlotsCore.Plan p = MwSlotsCore.Place(2048, 2048, new List<MwSlotsCore.Loc> { L(1, 2048, 1000, 1000) });
            Chk(Valid(p) && p.Slots[0].Side == 4, "2048 world: a lone 2048 location takes the whole Q (4 cells)");
            p = MwSlotsCore.Place(1000, 1000, new List<MwSlotsCore.Loc> { L(1, 512, 500, 500) });
            Chk(Valid(p) && p.QX == 1 && p.Slots[0].Side == 1, "1000 m world: Q [512, 1000) is 1 cell; the location clamps to it");
        }
        // ---- prior slots are kept (no move) when they still fit ----
        {
            List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc> { L(1, 1024, 0, 0), L(2, 512, 3000, 0) };
            MwSlotsCore.Plan a = MwSlotsCore.Place(8192, 8192, l);
            l[0].PrevX = 10; l[0].PrevZ = 10; l[1].PrevX = 3; l[1].PrevZ = 7;
            l.Add(L(3, 512, 6000, 0));
            MwSlotsCore.Plan b = MwSlotsCore.Place(8192, 8192, l);
            Chk(Valid(a) && Valid(b) && b.Slots[0].X == 10 && b.Slots[0].Z == 10 && b.Slots[1].X == 3 && b.Slots[1].Z == 7, "prior slots kept on a split");
            l[0].PrevX = 14;   // no longer fits at x 14 (4 cells)
            b = MwSlotsCore.Place(8192, 8192, l);
            Chk(Valid(b), "a prior slot that no longer fits is re-packed");
        }
        // ---- fuzz: random worlds and locations; guard never violated, never outside Q, refusal = world switch ----
        {
            Random rnd = new Random(1204);
            float[] worlds = { 2048, 3000, 4096, 6000, 8192, 16384 };
            int[] tiers = { 0, 512, 512, 1024, 1024, 2048 };
            int ok = 0, sw = 0, merges = 0, bad = 0;
            for (int it = 0; it < 3000; it++)
            {
                float w = worlds[rnd.Next(worlds.Length)];
                List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc>();
                int k = 1 + rnd.Next(11);
                for (int i = 0; i < k; i++) l.Add(L(i + 1, tiers[rnd.Next(tiers.Length)], (float)rnd.NextDouble() * w, (float)rnd.NextDouble() * w));
                MwSlotsCore.Plan p = MwSlotsCore.Place(w, w, l);
                merges += p.Merges.Count;
                if (p.Ok) { ok++; if (!Valid(p)) bad++; }
                else if (p.WorldSwitch) sw++;
                else bad++;
            }
            Chk(bad == 0 && ok > 0 && sw > 0 && merges > 0, "fuzz 3000 plans: " + ok + " fit, " + sw + " world switch, " + merges + " merges, " + bad + " bad");
        }
        // ---- small-scale test mode: 512 m windows in 4096 and 2048 worlds ----
        int w4 = MaxWindows(4096, 512), w2 = MaxWindows(2048, 512), w4k = MaxWindows(4096, 1024), w8 = MaxWindows(8192, 512);
        Console.WriteLine("fit: 512 m windows: 4096 world " + w4 + ", 2048 world " + w2 + ", 8192 world " + w8 + "; 1024 m windows in 4096: " + w4k);
        Chk(w4 == 9 && w2 == 1 && w4k == 1 && w8 == 25, "fit numbers (2 + 1 guard cells per 512 window)");
        {
            List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc> { L(1, 512, 2969, 1220), L(2, 512, 437, 2968) };
            MwSlotsCore.Plan p = MwSlotsCore.Place(4096, 4096, l);
            Chk(Valid(p) && p.Merges.Count == 0, "4096: two 512 windows 3 km apart pack: " + MwSlotsCore.Describe(p));
            p = MwSlotsCore.Place(2048, 2048, new List<MwSlotsCore.Loc> { L(1, 512, 200, 200), L(2, 512, 1900, 1900) });
            Chk(!p.Ok && p.WorldSwitch, "2048: two 512 windows 2.4 km apart: world switch");
        }

        // ---- MW-3: tracker ----
        MwTrackCore.Tracker t = new MwTrackCore.Tracker();
        MwTrackCore.SimPos[] s = new MwTrackCore.SimPos[4];
        s[0] = new MwTrackCore.SimPos { Id = 1, X = 1000, Z = 1000, Selected = true };
        s[1] = new MwTrackCore.SimPos { Id = 2, X = 1300, Z = 1000 };
        MwTrackCore.SimPos[] copy = (MwTrackCore.SimPos[])s.Clone();
        t.Update(s, 2, 0, 2000, 0, 0, 0, 0);
        Chk(t.Locations.Count == 1 && t.Locations[0].Sims.Count == 2 && t.Locations[0].Camera && t.Locations[0].Tier == 2048, "300 m apart: one location, camera tier 2048");
        Chk(s[0].X == copy[0].X && s[1].X == copy[1].X && s[0].Selected == copy[0].Selected, "positions only read");
        t.Clear();
        s[1].X = 2500;
        t.Update(s, 2, 0, 2000, 0, 0, 0, 0);
        Chk(t.Locations.Count == 2 && t.Locations[1].Tier == 1024 && !t.Locations[1].Camera, "1500 m apart: two locations, the other 1024");
        t.Update(s, 2, 0, 500, 0, 0, 0, 0);
        Chk(t.Locations[1].Target == 512 && t.Locations[1].Tier == 1024, "memory pressure: target 512, held by the dwell");
        t.Update(s, 2, 121, 500, 0, 0, 0, 0);
        Chk(t.Locations[1].Tier == 512 && t.Locations[0].Tier == 2048, "after 120 sim-minutes: 512; the camera stays 2048");
        t.Update(s, 2, 122, 2000, 0, 0, 0, 0);
        Chk(t.Locations[1].Tier == 1024, "pressure gone: up at once");
        t.Update(s, 2, 123, -1, 0, 0, 0, 0);
        Chk(t.Locations[1].Tier == 1024, "free memory unknown: the normal tier");
        // the camera leaves: 2048 -> 1024 after 30 sim-minutes
        s[0].Selected = false; s[1].Selected = true;
        t.Update(s, 2, 200, 2000, 0, 0, 0, 0);
        MwTrackCore.Location a0 = t.Locations[0].Sims.Contains(1) ? t.Locations[0] : t.Locations[1];
        Chk(a0.Tier == 2048 && a0.Target == 1024, "camera left: held at 2048");
        t.Update(s, 2, 231, 2000, 0, 0, 0, 0);
        a0 = t.Locations[0].Sims.Contains(1) ? t.Locations[0] : t.Locations[1];
        Chk(a0.Tier == 1024, "after 30 sim-minutes: 1024");
        // hysteresis: R = 512 (1024 tier), split past R + 512
        t.Clear(); s[0].Selected = true; s[1].Selected = false;
        s[1].X = 1400; t.Update(s, 2, 0, 2000, 0, 0, 0, 0);
        Chk(t.Locations.Count == 1, "400 m: together");
        s[1].X = 1900; t.Update(s, 2, 1, 2000, 0, 0, 0, 0);
        Chk(t.Locations.Count == 1 && t.Splits == 0, "900 m (inside R + 2 x guard): still one");
        s[1].X = 2100; t.Update(s, 2, 2, 2000, 0, 0, 0, 0);
        Chk(t.Locations.Count == 2 && t.Splits == 1, "1100 m: split");
        Chk(t.Locations[0].Id == 1 && t.Locations[0].Sims.Contains(1) || t.Locations[1].Id == 1, "the split keeps id 1 on one side");
        s[1].X = 1600; t.Update(s, 2, 3, 2000, 0, 0, 0, 0);
        Chk(t.Locations.Count == 2 && t.Merges == 0, "600 m after a split: still two (merge only inside R)");
        s[1].X = 1450; t.Update(s, 2, 4, 2000, 0, 0, 0, 0);
        Chk(t.Locations.Count == 1 && t.Merges == 1, "450 m: merged");
        // pockets
        t.Clear();
        s[1] = new MwTrackCore.SimPos { Id = 2, X = 3000, Z = 3000, InHole = true, HoleLot = 0xAB };
        s[2] = new MwTrackCore.SimPos { Id = 3, X = 3001, Z = 3000, InHole = true, HoleLot = 0xAB };
        s[3] = new MwTrackCore.SimPos { Id = 4, X = 3500, Z = 500, InHole = true, HoleLot = 0xCD };
        t.Update(s, 4, 0, 2000, 0, 0x77, 1100, 1000);
        Chk(t.Locations.Count == 1 && t.Pockets.Count == 2 && t.Pockets[0].Sims == 2, "rabbit-hole Sims: pockets by lot, not locations; home covered: no home pocket");
        t.Update(s, 4, 0, 2000, 0, 0x77, 3800, 3800);
        Chk(t.Pockets.Count == 3 && t.Pockets[2].Home, "home far from every location: a home pocket");
        s[0].InHole = true; s[0].HoleLot = 0xAB;
        t.Update(s, 4, 0, 2000, 0, 0x77, 3800, 3800);
        Chk(t.Locations.Count == 0 && t.Pockets.Count == 3 && t.Pockets[0].Sims == 3, "everyone in rabbit holes: no location");
        // the selected Sim in a rabbit hole: the camera location is the one the camera target is on (§2.5)
        t.Clear();
        s[0] = new MwTrackCore.SimPos { Id = 1, X = 3000, Z = 3000, InHole = true, HoleLot = 0xAB, Selected = true };
        s[1] = new MwTrackCore.SimPos { Id = 2, X = 1000, Z = 1000 };
        s[2] = new MwTrackCore.SimPos { Id = 3, X = 1100, Z = 1000 };
        s[3] = new MwTrackCore.SimPos { Id = 4, X = 3800, Z = 1000 };
        t.Update(s, 4, 0, 2000, 0, 0, 0, 0, 1050, 1300);
        MwTrackCore.Location h0 = t.Locations[0].Sims.Contains(2) ? t.Locations[0] : t.Locations[1];
        MwTrackCore.Location h1 = h0 == t.Locations[0] ? t.Locations[1] : t.Locations[0];
        Chk(t.Locations.Count == 2 && h0.Camera && h0.Tier == 2048 && !h1.Camera && h1.Tier == 1024, "selected Sim in a pocket: the camera target's location keeps the camera tier");
        Chk(t.Pockets.Count == 1 && t.Pockets[0].Selected && t.Describe().Contains("sims 1*"), "the selected Sim's pocket is marked * in the log");
        t.Update(s, 4, 1, 2000, 0, 0, 0, 0, 3700, 1000);
        h0 = t.Locations[0].Sims.Contains(2) ? t.Locations[0] : t.Locations[1];
        h1 = h0 == t.Locations[0] ? t.Locations[1] : t.Locations[0];
        Chk(!h0.Camera && h0.Target == 1024 && h1.Camera && h1.Tier == 2048, "the target moves to the other location: it takes the camera");
        t.Update(s, 4, 2, 2000, 0, 0, 0, 0, 2400, 3000);
        Chk(!t.Locations[0].Camera && !t.Locations[1].Camera, "the target more than 1024 m from every location: none");
        t.Update(s, 4, 3, 2000, 0, 0, 0, 0, float.NaN, float.NaN);
        Chk(!t.Locations[0].Camera && !t.Locations[1].Camera, "target unknown: none (as before)");
        s[0].InHole = false; s[0].X = 3850; s[0].Z = 1000;
        t.Update(s, 4, 4, 2000, 0, 0, 0, 0, 1050, 1000);
        h0 = t.Locations[0].Sims.Contains(2) ? t.Locations[0] : t.Locations[1];
        h1 = h0 == t.Locations[0] ? t.Locations[1] : t.Locations[0];
        Chk(!h0.Camera && h1.Camera, "the selected Sim in a location: its location is the camera's, wherever the target is");
        // TestTier gate and the forced tier
        string why;
        Chk(MwTrackCore.TestTier(512, "C:\\x\\Worlds\\AtlasCawStitchedWN_4096.world", false, out why) == 512, "TestTier on an Atlas generated world");
        Chk(MwTrackCore.TestTier(512, "Sunset Valley.world", false, out why) == 0 && why.Contains("not an Atlas"), "TestTier refused on an EA world");
        Chk(MwTrackCore.TestTier(512, "AtlasWB_4096.world", true, out why) == 0 && why.Contains("release"), "TestTier refused with a release ini");
        Chk(MwTrackCore.TestTier(777, "AtlasWB_4096.world", false, out why) == 0 && MwTrackCore.TestTier(0, "AtlasWB_4096.world", false, out why) == 0 && why == null, "TestTier: other values refused, 0 off");
        // the small-scale test: 4096 world, two household Sims 3 km apart
        t.Clear();
        s[0] = new MwTrackCore.SimPos { Id = 1, X = 2969, Z = 1220, Selected = true };
        s[1] = new MwTrackCore.SimPos { Id = 2, X = 437, Z = 2968 };
        t.Update(s, 2, 0, 2000, 512, 0x77, 2969, 1220);
        MwSlotsCore.Plan tp = MwSlotsCore.Place(4096, 4096, t.ToSlots(null));
        Chk(t.Locations.Count == 2 && t.Locations[0].Tier == 512 && t.Locations[1].Tier == 512 && t.Pockets.Count == 0 && Valid(tp), "test mode: two 512 locations, both slots fit: " + t.Describe() + " | " + MwSlotsCore.Describe(tp));
        t.Clear();
        t.Update(s, 2, 0, 2000, 0, 0x77, 2969, 1220);
        tp = MwSlotsCore.Place(4096, 4096, t.ToSlots(null));
        Chk(tp.WorldSwitch, "same Sims, TestTier off: 2048 + 1024 in a 4096 world: world switch");
        s[1].X = 1600; s[1].Z = 1800;   // 1.5 km
        t.Clear(); t.Update(s, 2, 0, 2000, 512, 0x77, 2969, 1220);
        tp = MwSlotsCore.Place(4096, 4096, t.ToSlots(null));
        Chk(t.Locations.Count == 2 && Valid(tp), "test mode, 1.5 km apart: two 512 locations fit");

        PageTests();     // MW-4 (MwPageTest.cs)
        BudgetTests();   // MW-5 (MwBudgetTest.cs)
        SidecarTests();  // MW-8 (MwSidecarTest.cs)
        SameSlotTests(); // MW-10 first piece (MwSameSlotTest.cs)
        ArmTests();      // MW-2 script half (MwArmTest.cs)
        Console.WriteLine("multiwindow selftest: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
