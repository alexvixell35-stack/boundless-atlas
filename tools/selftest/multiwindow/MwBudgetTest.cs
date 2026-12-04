// MW-5 checks (mods/atlas/src/MwBudgetCore.cs): the §9 cost table, B, the tier ladder, sizing order with the real packer,
// rate limits, the high-water model (G-572), shrink order, required tiers under pressure, Busy, unknown B, fog follow.
using System;
using System.Collections.Generic;
using Atlas;

static partial class MwTest
{
    static bool Near(float a, float b, float tol) { return Math.Abs(a - b) <= tol; }
    static MwBudgetCore.Loc BL(int id, bool cam, int required) { return new MwBudgetCore.Loc { Id = id, Camera = cam, Required = required, Normal = cam ? 2048 : 1024 }; }
    static List<MwBudgetCore.Loc> BLs(params MwBudgetCore.Loc[] l) { return new List<MwBudgetCore.Loc>(l); }
    static MwBudgetCore.Inputs In(long now, int free, int growth) { return new MwBudgetCore.Inputs { NowMs = now, FreeBlockMB = free, GrowthMB = growth }; }

    // the real packer on an 8192 m world: locations 5 km apart, so nothing merges
    static bool Fits8192(Dictionary<int, int> tiers)
    {
        List<MwSlotsCore.Loc> l = new List<MwSlotsCore.Loc>();
        foreach (KeyValuePair<int, int> t in tiers) l.Add(L(t.Key, t.Value, t.Key * 5000, 0));
        MwSlotsCore.Plan p = MwSlotsCore.Place(8192, 8192, l);
        return p.Ok && p.Merges.Count == 0;
    }

    static void BudgetTests()
    {
        // ---- the docs/049 §9 table, low and high rates ----
        Chk(Near(MwBudgetCore.CostMB(2048, true, 0), 172, 1.5f) && Near(MwBudgetCore.CostMB(2048, true, 1), 440, 1.5f)
            && Near(MwBudgetCore.CostMB(4096, true, 0), 230, 1.5f) && Near(MwBudgetCore.CostMB(4096, true, 1), 480, 1.5f), "budget: camera 2048 = 172-440 MB, 4096 = 230-480 MB (§9)");
        Chk(Near(MwBudgetCore.CostMB(2048, false, 0), 132, 1.5f) && Near(MwBudgetCore.CostMB(2048, false, 1), 332, 1.5f)
            && Near(MwBudgetCore.CostMB(1024, false, 0), 36, 1.5f) && Near(MwBudgetCore.CostMB(1024, false, 1), 89, 1.5f)
            && Near(MwBudgetCore.CostMB(512, false, 0), 12, 1.5f) && Near(MwBudgetCore.CostMB(512, false, 1), 29, 1.5f)
            && MwBudgetCore.CostMB(0, false, 0) == 1 && MwBudgetCore.CostMB(0, false, 1) == 5, "budget: secondary 2048 / 1024 / 512 = 132-332 / 36-89 / 12-29 MB, pocket 1-5 (§9)");
        int b;
        Chk(MwBudgetCore.Budget(In(0, 2000, 100), out b) && b == 500 && MwBudgetCore.Budget(In(0, 1000, -1), out b) && b == 100
            && MwBudgetCore.Budget(In(0, -1, 650), out b) && b == -50 && !MwBudgetCore.Budget(In(0, -1, -1), out b), "budget: B = min(free - 800, 700 - growth) - 100; unknown terms dropped");
        Chk(MwBudgetCore.Up(512, 2048) == 1024 && MwBudgetCore.Up(1536, 2048) == 2048 && MwBudgetCore.Up(2048, 4096) == 4096 && MwBudgetCore.Up(2048, 2048) == 2048
            && MwBudgetCore.Down(4096, 2048) == 2048 && MwBudgetCore.Down(2048, 512) == 1536 && MwBudgetCore.Down(512, 512) == 512 && MwBudgetCore.Down(1024, 1024) == 1024, "budget: ladder 512 / 1024 / 1536 / 2048, then doubling");

        // ---- a lone camera window: 2048 at once, then the whole Q; fog follows ----
        MwBudgetCore.Controller c = new MwBudgetCore.Controller();
        c.Update(In(0, 3000, 0), BLs(BL(1, true, 512)), 0, 4096, Fits8192);
        Chk(c.Find(1).Tier == 4096 && c.BudgetMB == 600 && Near(c.HighWaterMB, 480, 1.5f) && c.D1 && c.FogStartM == 1920 && c.FogEndM == 2304 && !c.Pressure, "budget: lone camera takes the whole Q; fog 1920..2304: " + c.Describe());
        c.Clear();
        c.Update(In(0, 1450, 0), BLs(BL(1, true, 512)), 0, 4096, Fits8192);   // B 550: 2048 (440) leaves 110, 4096 (480) would leave 70
        Chk(c.Find(1).Tier == 2048 && !c.D1 && c.FogStartM == 896 && c.FogEndM == 1280 && c.RenderR == 1024, "budget: a grow must leave B above +100 MB; fog 896..1280");
        c.Clear();
        c.Update(In(0, 1439, 0), BLs(BL(1, true, 512)), 0, 4096, Fits8192);   // B 539: 2048 would leave 99
        Chk(c.Find(1).Tier == 1024 && !c.Pressure, "budget: no room for the normal tier: the camera window grows from its required tier by the steps that fit");

        // ---- camera + secondaries: order, the packer's veto, one step per 20 s ----
        c.Clear(); c.Rate = 0;   // low content rates: at the high ones a 2048 camera leaves no room for a 1024 secondary (§9)
        List<MwBudgetCore.Loc> two = BLs(BL(1, true, 512), BL(2, false, 512));
        c.Update(In(0, 3000, 0), two, 1, 4096, Fits8192);
        Chk(c.Find(1).Tier == 2048 && c.Find(2).Tier == 1536 && c.Pockets == 1, "budget: two locations: camera 2048, secondary 1024 then one step: " + c.Describe());
        c.Update(In(2000, 3000, 0), two, 1, 4096, Fits8192);
        Chk(c.Find(2).Tier == 1536 && c.Limited > 0, "budget: no second step of a window within 20 s");
        c.Update(In(20000, 3000, 0), two, 1, 4096, Fits8192);
        Chk(c.Find(2).Tier == 1536 && c.Find(1).Tier == 2048, "budget: 2048 + 2048 does not fit Q (docs/069): the secondary stays at 1536");
        // smallest first: budget for one step only
        c.Clear();
        List<MwBudgetCore.Loc> three = BLs(BL(1, true, 2048), BL(2, false, 1024), BL(3, false, 512), BL(4, false, 1024));
        c.Update(new MwBudgetCore.Inputs { NowMs = 0, FreeBlockMB = 3000, GrowthMB = 0, Busy = true }, three, 0, 4096, null);
        Chk(c.Find(3).Tier == 512 && c.Find(2).Tier == 1024 && c.Grows == 0, "budget: Busy (slide, save, travel, CAS, build): required tiers only");
        c.Update(In(1000, 1050, 0), three, 0, 4096, null);   // B 150: room for L3 512 -> 1024 (24 MB) or L2 1024 -> 1536 (40 MB), not both
        Chk(c.Find(3).Tier == 1024 && c.Find(2).Tier == 1024 && c.Find(4).Tier == 1024 && c.Find(1).Tier == 2048 && c.Grows == 1, "budget: the smallest secondary grows first: " + c.Describe());

        // ---- high-water model (G-572): a shrink returns no address space; regrowth under the mark is free ----
        c.Clear();
        c.Update(In(0, 3000, 0), two, 0, 4096, Fits8192);
        float hw = c.HighWaterMB, charged = c.ChargedMB;
        c.Update(In(30000, 870, 0), two, 0, 4096, Fits8192);                 // B -30
        Chk(c.Find(2).Tier == 1536 && c.Shrinks == 0, "budget: B < 0 shrinks nothing in the first 10 s");
        c.Update(In(39000, 870, 0), two, 0, 4096, Fits8192);
        Chk(c.Shrinks == 0, "budget: 9 s below zero: still nothing");
        c.Update(In(40000, 870, 0), two, 0, 4096, Fits8192);
        Chk(c.Find(2).Tier == 1024 && c.Find(1).Tier == 2048 && c.Shrinks == 1 && c.BudgetMB == -30 && c.HighWaterMB == hw && c.Headroom > 30 && !c.Pressure, "budget: after 10 s one step down, the secondary first; B and the high-water mark unchanged: " + c.Describe());
        c.Update(In(70000, 870, 0), two, 0, 4096, Fits8192);
        Chk(c.Find(2).Tier == 1024 && c.Shrinks == 1, "budget: B + headroom >= 0: the shrink stops");
        c.Update(In(71000, 3000, 0), two, 0, 4096, Fits8192);
        Chk(c.Find(2).Tier == 1536 && c.ChargedMB == charged && c.HighWaterMB == hw, "budget: regrowth up to the high-water mark charges nothing");
        c.Update(In(71000, 3000, 0), BLs(BL(1, true, 512), BL(2, false, 512), BL(3, false, 512)), 0, 4096, null);
        Chk(c.HighWaterMB > hw && c.ChargedMB > charged && Near(c.ChargedMB - charged, c.HighWaterMB - hw, 0.01f) && Near(c.ChargedMB, c.HighWaterMB, 0.01f), "budget: growth above the mark is charged, only its part above");

        // ---- shrink order down to the floors: secondaries, camera to 2048, render radius; never below required ----
        c.Clear();
        List<MwBudgetCore.Loc> lone = BLs(BL(1, true, 512));
        c.Update(In(0, 3000, 0), lone, 0, 4096, null);
        long t = 0;
        for (int i = 0; i < 12; i++) { t += 21000; c.Update(In(t, 0, 0), lone, 0, 4096, null); }
        Chk(c.Find(1).Tier == 2048 && c.RenderR == 768 && c.FogStartM == 640 && c.FogEndM == 1024 && c.Shrinks == 2 && c.Pressure, "budget: camera 4096 -> 2048, then the render radius to 768 m, no further: " + c.Describe());
        c.Clear();
        c.Update(In(0, 3000, 0), lone, 0, 4096, null);
        c.Update(In(1000, 0, 0), lone, 0, 4096, null); c.Update(In(21000, 0, 0), lone, 0, 4096, null);   // the grow at 0 holds the window to 20000
        int lim = c.Limited;
        c.Update(In(23000, 0, 0), lone, 0, 4096, null);
        bool held = c.Shrinks == 1 && c.Limited == lim + 1 && c.RenderCutM == 0 && !c.Pressure;   // B short, but the render radius can still go: no pressure yet
        c.Update(In(41000, 0, 0), lone, 0, 4096, null);
        Chk(held && c.Shrinks == 2 && c.RenderCutM == 256, "budget: no second shrink step of a window within 20 s");
        c.Clear();
        c.Update(In(0, 3000, 0), two, 0, 4096, Fits8192);
        c.Update(In(30000, 0, 0), two, 0, 4096, Fits8192); c.Update(In(40000, 0, 0), two, 0, 4096, Fits8192); c.Update(In(42000, 0, 0), two, 0, 4096, Fits8192);
        bool held2 = c.Find(2).Tier == 1024 && c.Shrinks == 1;
        c.Update(In(60000, 0, 0), two, 0, 4096, Fits8192);
        Chk(held2 && c.Find(2).Tier == 512 && c.Shrinks == 2, "budget: a secondary steps down once per 20 s");
        c.Clear();
        List<MwBudgetCore.Loc> req = BLs(BL(1, true, 512), BL(2, false, 1024), BL(3, false, 512));
        c.Update(In(0, 3000, 0), req, 0, 4096, null);
        t = 0;
        string order = "";
        for (int i = 0; i < 14; i++)
        {
            int a = c.Find(2).Tier, d = c.Find(3).Tier, e = c.Find(1).Tier, f = c.RenderCutM;
            t += 21000; c.Update(In(t, 0, 0), req, 0, 4096, null);
            order += c.Find(2).Tier != a ? "2" : c.Find(3).Tier != d ? "3" : c.Find(1).Tier != e ? "c" : c.RenderCutM != f ? "r" : "";
        }
        Chk(c.Find(2).Tier == 1024 && c.Find(3).Tier == 512 && c.Find(1).Tier == 2048 && order == "323r",
            "budget: shrink order: the largest optional secondary tier first, then the render radius; required tiers kept: " + order);

        // ---- required tiers whatever B; pending queue; unknown B; strip rate limit ----
        c.Clear();
        c.Update(In(0, 300, 0), BLs(BL(1, true, 2048), BL(2, false, 2048)), 0, 4096, Fits8192);
        Chk(c.Find(1).Tier == 2048 && c.Find(2).Tier == 2048 && c.Pressure && c.Grows == 0, "budget: required tiers are served under pressure (the §6.5 policy is asked), nothing optional");
        c.Clear();
        c.Update(In(0, 300, 0), BLs(BL(1, true, 2048)), 0, 4096, null);
        bool pr = c.Pressure && c.Find(1).Tier == 2048;
        c.Clear();
        c.Update(In(0, 3000, 0), BLs(BL(1, true, 2048)), 0, 4096, null);
        Chk(pr && !c.Pressure, "budget: Pressure when B does not cover the required tiers, not otherwise");
        c.Clear(); c.Rate = 1;
        MwBudgetCore.Inputs q = In(0, 3000, 0); q.QueueLots = 150;   // 455 MB still to come
        c.Update(q, lone, 0, 4096, null);
        Chk(c.Find(1).Tier == 512 && c.BudgetMB == 600 - 455 && Near(c.PendingMB, 454.5f, 0.1f), "budget: content queued for page-in is taken off B");
        c.Clear();
        c.Update(In(0, -1, -1), two, 0, 4096, Fits8192);
        long t2 = 0; for (int i = 0; i < 5; i++) { t2 += 30000; c.Update(In(t2, -1, -1), two, 0, 4096, Fits8192); }
        Chk(!c.Known && c.Find(1).Tier == 2048 && c.Find(2).Tier == 1024 && c.Shrinks == 0, "budget: unknown B: normal tiers, no optional step");
        Chk(c.TryCut(2, 1000) && !c.TryCut(2, 5999) && c.TryCut(2, 6000) && c.TryCut(1, 6000) && !c.TryCut(9, 0), "budget: one strip or tile cut per slot per 5 s");

        // ---- MW-2: a slide limited to one slot holds that window only ----
        c.Clear(); c.Rate = 0;
        List<MwBudgetCore.Loc> bPair = BLs(BL(1, true, 2048), BL(2, false, 512), BL(3, false, 512));
        MwBudgetCore.Inputs bBs = In(0, 3000, 0); bBs.BusySlot = 3;
        c.Update(bBs, bPair, 0, 4096, null);
        Chk(c.Find(3).Tier == 512 && c.Find(2).Tier > 512 && c.BusySlot == 3, "budget: the sliding slot keeps its tier, the other windows grow: " + c.Describe());
        Chk(!c.TryCut(3, 100000) && c.TryCut(2, 100000) && c.TryCut(1, 100000), "budget: no strip or tile cut in the sliding slot, the others cut");
        c.Update(In(30000, 3000, 0), bPair, 0, 4096, null);
        Chk(c.Find(3).Tier > 512 && c.BusySlot == 0 && c.TryCut(3, 200000), "budget: the slide over: the slot steps and cuts again");
        // shrink: the largest optional secondary is the sliding one, so the next one steps down
        c.Clear(); c.Rate = 1;
        List<MwBudgetCore.Loc> bSh = BLs(BL(1, true, 2048), BL(2, false, 512), BL(3, false, 512));
        c.Update(In(0, 5000, 0), bSh, 0, 4096, null);
        c.Update(In(30000, 5000, 0), bSh, 0, 4096, null);
        int bt2 = c.Find(2).Tier, bt3 = c.Find(3).Tier;
        MwBudgetCore.Inputs bLow = In(60000, 100, 0); bLow.BusySlot = 3;
        c.Update(bLow, bSh, 0, 4096, null);
        bLow.NowMs = 71000; c.Update(bLow, bSh, 0, 4096, null);
        Chk(bt2 > 512 && bt3 >= bt2 && c.Find(3).Tier == bt3 && c.Find(2).Tier < bt2 && c.Shrinks == 1, "budget: a shrink skips the sliding slot and takes the next window: " + c.Describe());
        // the camera slot slides: neither its tier nor its render radius steps, B short or not
        c.Clear(); c.Rate = 1;
        List<MwBudgetCore.Loc> bLone = BLs(BL(1, true, 512));
        MwBudgetCore.Inputs bCb = In(0, 5000, 0); bCb.BusySlot = 1;
        c.Update(bCb, bLone, 0, 4096, null);
        Chk(c.Find(1).Tier == 512 && c.Grows == 0, "budget: the camera slot slides: no grow, not even a new window's first sizing");
        for (int k = 0; k < 4; k++) c.Update(In(1000 + 20000 * k, 5000, 0), bLone, 0, 4096, null);   // 512 -> 4096, a step per 20 s
        int bCam = c.Find(1).Tier;
        MwBudgetCore.Inputs bCl = In(100000, 100, 0); bCl.BusySlot = 1;
        c.Update(bCl, bLone, 0, 4096, null); bCl.NowMs = 111000; c.Update(bCl, bLone, 0, 4096, null);
        Chk(bCam == 4096 && c.Find(1).Tier == bCam && c.RenderCutM == 0 && c.Shrinks == 0, "budget: the camera slot slides: no shrink of its tier or render radius");

        // ---- fuzz: tiers never below required, the mark never falls, live never above it ----
        Random rnd = new Random(572);
        int bad = 0;
        c.Clear();
        float mark = 0; long now = 0;
        for (int i = 0; i < 4000 && bad == 0; i++)
        {
            now += rnd.Next(30000);
            int n = 1 + rnd.Next(4);
            List<MwBudgetCore.Loc> ls = new List<MwBudgetCore.Loc>();
            for (int k = 0; k < n; k++) ls.Add(BL(k + 1, k == 0, 512 << rnd.Next(3)));
            MwBudgetCore.Inputs inp = In(now, rnd.Next(4) == 0 ? -1 : rnd.Next(3000), rnd.Next(4) == 0 ? -1 : rnd.Next(900));
            inp.Busy = rnd.Next(5) == 0; inp.QueueLots = rnd.Next(3) == 0 ? rnd.Next(60) : 0;
            c.Update(inp, ls, rnd.Next(3), 4096, Fits8192);
            foreach (MwBudgetCore.Win w in c.Wins) if (w.Tier < w.Required || (!w.Camera && w.Tier > Math.Max(w.Required, 2048)) || w.Tier > 4096) bad++;
            if (c.HighWaterMB < mark || c.LiveMB > c.HighWaterMB + 0.01f || c.Wins.Count != n || c.RenderR < Math.Min(768, c.Find(1).Tier / 2)) bad++;
            mark = c.HighWaterMB;
        }
        Chk(bad == 0, "budget fuzz: tier >= required, secondary <= 2048, high-water never falls, live <= high-water (" + bad + " bad)");
    }
}
