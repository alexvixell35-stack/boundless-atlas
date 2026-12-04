// Offline self-check of mods/atlas/src/TilePageCore.cs (docs/071 layered tile page-out): tile keys at any extent, the
// entering test, the activity rule with the interim "no Sims" rule, the step order out and in, the census and the idle
// timer, plus a model of one whole cycle. run.ts also compiles mutants of the core and requires each to fail here.
using System;
using System.Collections.Generic;
using Atlas;

static class TilePageTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }
    const float T = 512f;
    const int All = TilePageCore.kAllKinds;

    static TilePageCore.Tile Tile(int other, int loaded)
    {
        TilePageCore.Tile t = new TilePageCore.Tile(); t.OtherSims = other; t.LotsLoaded = loaded; return t;
    }

    static int Main()
    {
        // ---- keys: floor division, no world size ----
        Chk(TilePageCore.Key(0f, 0f, T) == 0 && TilePageCore.Key(511.9f, 511.9f, T) == 0, "the first tile holds [0, 512)");
        long k = TilePageCore.Key(512f, 0f, T);
        Chk(TilePageCore.X(k) == 1 && TilePageCore.Z(k) == 0, "512 m is the second tile on x");
        k = TilePageCore.Key(100f, 1024f, T);
        Chk(TilePageCore.X(k) == 0 && TilePageCore.Z(k) == 2, "x and z are not swapped");
        k = TilePageCore.Key(-1f, -513f, T);
        Chk(TilePageCore.X(k) == -1 && TilePageCore.Z(k) == -2, "negative coordinates floor, not truncate");
        k = TilePageCore.Key(1000000f, 2000000f, T);
        Chk(TilePageCore.X(k) == 1953 && TilePageCore.Z(k) == 3906, "a position far past any EA world keys the same way");
        k = TilePageCore.Key(100f, 100f, 64f);
        Chk(TilePageCore.X(k) == 1 && TilePageCore.Z(k) == 1, "the tile size is a parameter");
        Chk(TilePageCore.Key(10f, 600f, T) != TilePageCore.Key(600f, 10f, T), "keys differ across the diagonal");

        // ---- distance to a tile ----
        long t11 = TilePageCore.Key(600f, 600f, T);   // box [512, 1024) on both axes
        Chk(TilePageCore.Dist(600f, 600f, t11, T) == 0f, "inside: 0 m");
        Chk(TilePageCore.Dist(412f, 600f, t11, T) == 100f && TilePageCore.Dist(1124f, 600f, t11, T) == 100f, "100 m off each x side");
        Chk(TilePageCore.Dist(600f, 312f, t11, T) == 200f && TilePageCore.Dist(600f, 1224f, t11, T) == 200f, "200 m off each z side");
        Chk(Math.Abs(TilePageCore.Dist(482f, 472f, t11, T) - 50f) < 0.01f, "corner distance is diagonal (30, 40 -> 50)");

        // ---- entering ----
        Chk(TilePageCore.Entering(600f, 600f, false, 0f, 0f, t11, T, 64f), "a viewer inside enters");
        Chk(TilePageCore.Entering(460f, 600f, false, 0f, 0f, t11, T, 64f), "a viewer within the margin enters");
        Chk(!TilePageCore.Entering(400f, 600f, false, 0f, 0f, t11, T, 64f), "a standing viewer past the margin does not");
        Chk(!TilePageCore.Entering(100f, 100f, false, 700f, 700f, t11, T, 64f), "a goal is ignored when not routing");
        Chk(TilePageCore.Entering(100f, 100f, true, 700f, 700f, t11, T, 64f), "a route goal in the tile enters");
        Chk(TilePageCore.Entering(100f, 700f, true, 1500f, 700f, t11, T, 64f), "a route through the tile enters");
        Chk(TilePageCore.Entering(100f, 700f, true, 450f, 700f, t11, T, 64f), "a route ending inside the margin enters (no sample lands there)");
        Chk(!TilePageCore.Entering(100f, 100f, true, 1500f, 100f, t11, T, 64f), "a route 412 m past the tile does not");
        Chk(TilePageCore.Entering(100f, 440f, true, 1500f, 440f, t11, T, 64f), "a route 72 m along the tile's edge enters (sampling margin)");
        Chk(TilePageCore.Entering(float.NaN, 100f, false, 0f, 0f, t11, T, 64f) && TilePageCore.Entering(100f, 100f, true, float.NaN, 0f, t11, T, 64f)
            && TilePageCore.Entering(100f, 100f, false, 0f, 0f, t11, T, float.NaN), "an unreadable number counts as entering");
        Chk(TilePageCore.Entering(100f, 100f, false, 0f, 0f, t11, 0f, 64f), "no tile size counts as entering");
        Chk(TilePageCore.Entering(-2000000f, 100f, true, 2000000f, 100f, t11, T, 64f), "a line too long to sample counts as entering");

        // ---- activity ----
        TilePageCore.Tile t = Tile(0, 3);
        Chk(TilePageCore.Active(t, false) == TilePageCore.kInactive, "no Sims, cloudable lots: inactive");
        Chk(TilePageCore.Active(null, true) == TilePageCore.kUnknownScope, "no tile: unknown scope");
        t = Tile(0, 0); t.Known = false; Chk(TilePageCore.Active(t, true) == TilePageCore.kUnknownScope, "an unread Sim or lot: unknown scope");
        t = Tile(0, 0); t.HouseholdSims = 1; Chk(TilePageCore.Active(t, true) == TilePageCore.kHouseholdIn, "a household Sim inside keeps the tile");
        t = Tile(0, 0); t.EnteringSims = 1; Chk(TilePageCore.Active(t, true) == TilePageCore.kHouseholdEntering, "a household Sim entering keeps the tile");
        t = Tile(2, 0); Chk(TilePageCore.Active(t, false) == TilePageCore.kSimsNoFarSim, "interim rule: any Sim keeps the tile while far-Sim is missing");
        t = Tile(2, 0); Chk(TilePageCore.Active(t, true) == TilePageCore.kInactive, "with far-Sim other Sims do not keep it");
        t = Tile(0, 2); t.LotsKept = 1; Chk(TilePageCore.Active(t, true) == TilePageCore.kKeptLot, "a lot that never re-clouds keeps the tile");
        for (int f = 0; f < 5; f++)
        {
            t = Tile(0, 0);
            if (f == 0) t.HouseholdSims = -1; else if (f == 1) t.EnteringSims = -1; else if (f == 2) t.OtherSims = -1; else if (f == 3) t.LotsLoaded = -1; else t.LotsKept = -1;
            Chk(TilePageCore.Active(t, true) == TilePageCore.kUnknownScope, "negative count " + f + ": unknown scope");
        }
        Chk(TilePageCore.kActive.Length == TilePageCore.kKeptLot + 1 && TilePageCore.kKindNames.Length == TilePageCore.kKinds, "a name per code");

        // ---- page-out order ----
        t = Tile(2, 3);
        Chk(TilePageCore.NextOut(t, false, All) == TilePageCore.kNone, "an active tile has no step");
        Chk(TilePageCore.NextOut(t, true, All) == TilePageCore.kStepSims, "layer 1 first: Sims to far-Sim");
        t.OtherSims = 0; Chk(TilePageCore.NextOut(t, true, All) == TilePageCore.kStepLots, "layer 2 next: lots to cloud");
        t.LotsLoaded = 0; t.LotsClouded = 3;
        Chk(TilePageCore.NextOut(t, true, 0) == TilePageCore.kBlocked, "layer 3 with no actuator: blocked");
        Chk(TilePageCore.NextOut(t, true, All & ~(1 << TilePageCore.kStreetCloud)) == TilePageCore.kBlocked, "one kind without an actuator blocks the whole layer before fog covers");
        Chk(TilePageCore.Missing(All, All & ~(1 << TilePageCore.kStreetCloud)) == 1 << TilePageCore.kStreetCloud && TilePageCore.Missing(All, All) == 0, "the missing kinds are named");
        Chk(TilePageCore.Missing(All & ~(1 << TilePageCore.kStreetCloud), All & ~(1 << TilePageCore.kStreetCloud)) == 0 && TilePageCore.Missing(All, -1) == 0, "a kind already out needs no actuator");
        int[] outOrder = { TilePageCore.kFog, TilePageCore.kEffects, TilePageCore.kStreetCloud, TilePageCore.kRouteGraph, TilePageCore.kLotShells, TilePageCore.kTerrain };
        bool ok = true;
        foreach (int kind in outOrder) { int s = TilePageCore.NextOut(t, true, All); if (s != TilePageCore.kStepHolder + kind) ok = false; t.Holders &= ~(1 << kind); }
        Chk(ok, "layer 3 order: fog covers, effects, street cloud, route graph, lot shells, terrain last");
        Chk(t.Holders == 0 && TilePageCore.NextOut(t, true, All) == TilePageCore.kNone, "a tile fully out has no step");
        Chk(TilePageCore.StepName(TilePageCore.kStepHolder + TilePageCore.kTerrain) == "holder-terrain" && TilePageCore.StepName(TilePageCore.kStepSims) == "sims-to-far"
            && TilePageCore.StepName(TilePageCore.kStepLots) == "lots-to-cloud" && TilePageCore.StepName(TilePageCore.kBlocked) == "blocked" && TilePageCore.StepName(TilePageCore.kNone) == "none"
            && TilePageCore.StepName(99) == "unknown" && TilePageCore.StepName(TilePageCore.kStepHolder) == "holder-fog", "step names");

        // ---- page-in order: the reverse ----
        Chk(!TilePageCore.LotsMayPageIn(t) && !TilePageCore.SimsMayReturn(t) && !TilePageCore.LotsMayPageIn(null), "no lot and no Sim comes back onto a tile that is out");
        ok = true;
        for (int i = outOrder.Length - 1; i >= 0; i--)
        {
            int s = TilePageCore.NextIn(t);
            if (s != TilePageCore.kStepHolder + outOrder[i]) ok = false;
            if (i > 0 && TilePageCore.LotsMayPageIn(t)) ok = false;
            t.Holders |= 1 << outOrder[i];
        }
        Chk(ok, "page-in: terrain first, fog lifts last, no lot before the last holder");
        Chk(TilePageCore.NextIn(t) == TilePageCore.kNone && TilePageCore.LotsMayPageIn(t), "all holders in: lots may page in");
        Chk(!TilePageCore.SimsMayReturn(t), "Sims wait while a lot is still clouded");
        t.LotsClouded = 0; Chk(TilePageCore.SimsMayReturn(t), "all lots in: Sims may return");
        t = Tile(0, 0); Chk(!TilePageCore.WantIn(t), "an inactive tile stays out");
        t.OtherSims = 1; Chk(!TilePageCore.WantIn(t), "another Sim alone does not bring a tile back");
        t = Tile(0, 0); t.LotsKept = 1; Chk(!TilePageCore.WantIn(t), "a kept lot alone does not bring a tile back");
        t = Tile(0, 0); t.EnteringSims = 1; Chk(TilePageCore.WantIn(t), "a household Sim entering brings it back");
        t = Tile(0, 0); t.HouseholdSims = 1; Chk(TilePageCore.WantIn(t), "a household Sim inside brings it back");
        t = Tile(0, 0); t.Known = false; Chk(TilePageCore.WantIn(t), "unknown scope brings it back");

        // ---- census ----
        TilePageCore.Census c = new TilePageCore.Census(T);
        c.Sim(100f, 100f, true, true);                      // household Sim in (0, 0)
        c.Sim(600f, 100f, true, false); c.Sim(610f, 110f, true, false);   // two others in (1, 0)
        c.Sim(1100f, 1100f, false, false);                  // an unread Sim in (2, 2)
        c.Lot(120f, 120f, TilePageCore.kLotKept);           // household lot in (0, 0)
        c.Lot(700f, 100f, TilePageCore.kLotLoaded); c.Lot(800f, 100f, TilePageCore.kLotClouded);
        c.Lot(2600f, 2600f, TilePageCore.kLotLoaded);       // a far tile (5, 5) with one loaded lot
        c.Lot(3200f, 100f, TilePageCore.kLotUnknown);       // an unread lot in (6, 0)
        c.Sim(float.NaN, 0f, true, true); c.Lot(0f, float.NaN, TilePageCore.kLotLoaded);
        Chk(c.Tiles.Count == 5, "tiles exist where a Sim or a lot is; an unplaced one makes none");
        List<TilePageCore.Viewer> hh = new List<TilePageCore.Viewer>();
        TilePageCore.Viewer v = new TilePageCore.Viewer(); v.X = 100f; v.Z = 100f; hh.Add(v);
        c.Close(hh, 64f, 0);
        TilePageCore.Tile t00 = c.Tiles[TilePageCore.Key(100f, 100f, T)], t10 = c.Tiles[TilePageCore.Key(600f, 100f, T)],
            t22 = c.Tiles[TilePageCore.Key(1100f, 1100f, T)], t55 = c.Tiles[TilePageCore.Key(2600f, 2600f, T)], t60 = c.Tiles[TilePageCore.Key(3200f, 100f, T)];
        Chk(t00.HouseholdSims == 1 && t00.LotsLoaded == 1 && t00.LotsKept == 1 && TilePageCore.Active(t00, true) == TilePageCore.kHouseholdIn, "census: the household tile");
        Chk(t10.OtherSims == 2 && t10.HouseholdSims == 0 && t10.LotsLoaded == 1 && t10.LotsClouded == 1 && t10.LotsKept == 0, "census: Sims and lots land in their tile");
        Chk(TilePageCore.Active(t10, false) == TilePageCore.kSimsNoFarSim && TilePageCore.Active(t10, true) == TilePageCore.kInactive, "census: the interim rule on the NPC tile");
        Chk(!t22.Known && t22.HouseholdSims == 1 && TilePageCore.Active(t22, true) == TilePageCore.kUnknownScope, "census: an unread Sim counts as household and makes its tile unknown");
        Chk(t55.Known && TilePageCore.Active(t55, false) == TilePageCore.kInactive && TilePageCore.NextOut(t55, false, 0) == TilePageCore.kStepLots, "census: the far tile is inactive, next step lots to cloud");
        Chk(!t60.Known && t60.LotsLoaded == 0, "census: an unread lot makes its tile unknown");
        int[] counts = c.Counts(false);
        Chk(counts[TilePageCore.kInactive] == 1 && counts[TilePageCore.kHouseholdIn] == 1 && counts[TilePageCore.kSimsNoFarSim] == 1 && counts[TilePageCore.kUnknownScope] == 2, "census: tiles per activity");
        // a household Sim walking toward (1, 0) keeps it
        c = new TilePageCore.Census(T);
        c.Lot(700f, 100f, TilePageCore.kLotLoaded); c.Lot(2600f, 2600f, TilePageCore.kLotLoaded);
        v = new TilePageCore.Viewer(); v.X = 100f; v.Z = 100f; v.Routing = true; v.DestX = 700f; v.DestZ = 100f; hh.Clear(); hh.Add(v);
        c.Close(hh, 64f, 0);
        Chk(TilePageCore.Active(c.Tiles[TilePageCore.Key(700f, 100f, T)], true) == TilePageCore.kHouseholdEntering && TilePageCore.Active(c.Tiles[TilePageCore.Key(2600f, 2600f, T)], true) == TilePageCore.kInactive,
            "census: a household route into a tile keeps that tile only");
        c = new TilePageCore.Census(T);
        c.Lot(2600f, 2600f, TilePageCore.kLotLoaded);
        c.Close(new List<TilePageCore.Viewer>(), 64f, 1);
        Chk(TilePageCore.Active(c.Tiles[TilePageCore.Key(2600f, 2600f, T)], true) == TilePageCore.kUnknownScope, "census: one unplaced Sim or lot makes every tile unknown scope");

        // ---- street cloud census (docs/071 claim 2): counted per tile, changes no rule ----
        c = new TilePageCore.Census(T);
        c.Lot(700f, 100f, TilePageCore.kLotLoaded);
        long ks = TilePageCore.Key(700f, 100f, T), kf = TilePageCore.Key(5000f, 5000f, T);
        c.Street(ks, 40); c.Street(ks, 2); c.Street(kf, 7); c.Street(TilePageCore.Key(9000f, 9000f, T), 0); c.Street(kf, -3);
        c.Close(new List<TilePageCore.Viewer>(), 64f, 0);
        int[] st = c.StreetCounts();
        Chk(st[0] == 49 && st[1] == 2 && st[2] == 42, "street: 49 objects in 2 tiles, largest 42");
        Chk(c.Tiles.Count == 2 && c.Tiles[kf].StreetObjects == 7, "street: a tile with only off-lot objects exists; an empty or negative count adds none");
        Chk(TilePageCore.Active(c.Tiles[kf], false) == TilePageCore.kInactive && TilePageCore.NextOut(c.Tiles[kf], false, 0) == TilePageCore.kBlocked, "street: such a tile is inactive and waits for layer 3");
        Chk(TilePageCore.NextOut(c.Tiles[ks], false, 0) == TilePageCore.kStepLots, "street: off-lot objects change no step of a tile with lots");

        // ---- idle timer ----
        TilePageCore.Idle idle = new TilePageCore.Idle();
        Chk(idle.Update(5, true, 1000) == 0 && idle.Update(5, true, 4000) == 3000, "idle time counts from the first inactive census");
        Chk(idle.Update(5, false, 5000) == 0 && idle.Count == 0 && idle.Update(5, true, 6000) == 0, "an active census resets it");
        Chk(!TilePageCore.MayStart(29999, 30000) && TilePageCore.MayStart(30000, 30000), "page-out starts after the idle time");
        idle.Update(6, true, 6000);
        Dictionary<long, TilePageCore.Tile> keep = new Dictionary<long, TilePageCore.Tile>(); keep[6] = new TilePageCore.Tile();
        idle.Keep(keep);
        Chk(idle.Count == 1 && idle.Update(6, true, 7000) == 1000, "tiles gone from the census leave the timer, the others keep their time");
        idle.Clear(); Chk(idle.Count == 0, "clear empties the timer");

        // ---- one whole cycle on a model: out by layers, back in reverse, same tile at the end ----
        t = Tile(2, 3);
        int farSims = 0, clouded = 0;
        List<string> steps = new List<string>();
        for (int guard = 0; guard < 32; guard++)
        {
            int s = TilePageCore.NextOut(t, true, All);
            if (s == TilePageCore.kNone) break;
            steps.Add(TilePageCore.StepName(s));
            if (s == TilePageCore.kStepSims) { farSims = t.OtherSims; t.OtherSims = 0; }
            else if (s == TilePageCore.kStepLots) { clouded = t.LotsLoaded; t.LotsClouded += clouded; t.LotsLoaded = 0; }
            else t.Holders &= ~(1 << (s - TilePageCore.kStepHolder));
        }
        Chk(string.Join(",", steps.ToArray()) == "sims-to-far,lots-to-cloud,holder-fog,holder-effects,holder-street-cloud,holder-route-graph,holder-lot-shells,holder-terrain", "cycle out: " + string.Join(",", steps.ToArray()));
        t.EnteringSims = 1;   // a household Sim heads for the tile
        Chk(TilePageCore.WantIn(t) && TilePageCore.NextOut(t, true, All) == TilePageCore.kNone, "cycle: the household approach stops the way out and asks the tile back");
        steps.Clear();
        for (int guard = 0; guard < 32; guard++)
        {
            int s = TilePageCore.NextIn(t);
            if (s == TilePageCore.kNone) break;
            steps.Add(TilePageCore.StepName(s));
            t.Holders |= 1 << (s - TilePageCore.kStepHolder);
        }
        if (TilePageCore.LotsMayPageIn(t)) { t.LotsLoaded = clouded; t.LotsClouded -= clouded; steps.Add("lots"); }
        if (TilePageCore.SimsMayReturn(t)) { t.OtherSims = farSims; steps.Add("sims"); }
        Chk(string.Join(",", steps.ToArray()) == "holder-terrain,holder-lot-shells,holder-route-graph,holder-street-cloud,holder-effects,holder-fog,lots,sims", "cycle in: " + string.Join(",", steps.ToArray()));
        Chk(t.OtherSims == 2 && t.LotsLoaded == 3 && t.LotsClouded == 0 && t.Holders == All, "cycle: the tile is whole again");

        Console.WriteLine("tilepage selftest: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
