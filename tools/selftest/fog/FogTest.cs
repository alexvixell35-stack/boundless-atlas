// Offline self-check of mods/atlas/src/FogCore.cs (docs/022 §8.8.29 item 5): stage per tile and per lot, the crossing
// gate (route target, autonomy target and travel all reach it as a route into a lot; household, selected and unknown
// scope never given up, never moved), prefetch order (terrain first, then nearest lots) and hits, the cost line.
using System;
using System.Collections.Generic;
using Atlas;

static class FogTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }
    static bool Has(List<string> lines, string part) { foreach (string l in lines) if (l.Contains(part)) return true; return false; }
    static int Count(List<string> lines, string part) { int n = 0; foreach (string l in lines) if (l.Contains(part)) n++; return n; }

    static FogCore.Want W(bool terrain, ulong lot, int tx, int tz, float d, bool tilePending)
    {
        FogCore.Want w = new FogCore.Want(); w.Terrain = terrain; w.Lot = lot; w.Tx = tx; w.Tz = tz; w.Dist = d; w.TilePending = tilePending; return w;
    }

    static FogCore.Area Rect(ulong id, float x0, float z0, float x1, float z1)
    {
        FogCore.Area a = new FogCore.Area(); a.Lot = id; a.Xs = new float[] { x0, x1, x1, x0 }; a.Zs = new float[] { z0, z0, z1, z1 }; return a;
    }
    static int Line(float x0, float z0, float x1, float z1, float step, out float[] px, out float[] pz)
    {
        float len = (float)Math.Sqrt((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
        int n = (int)Math.Ceiling(len / step) + 1;
        px = new float[n]; pz = new float[n];
        for (int i = 0; i < n; i++) { float t = Math.Min(1f, i * step / len); px[i] = x0 + (x1 - x0) * t; pz[i] = z0 + (z1 - z0) * t; }
        return n;
    }

    // ---- swap chain model (docs/022 §8.8.29 V-022-157) ----
    static readonly long kEa = FogCore.MethodId(0x1000, 0x06000010), kOurH = FogCore.MethodId(0x2000, 0x06000020), kOurS = FogCore.MethodId(0x2000, 0x06000021),
        kBuH = FogCore.MethodId(0x3000, 0x06000030), kBuS = FogCore.MethodId(0x3000, 0x06000031), kOther = FogCore.MethodId(0x4000, 0x06000040);
    static void Swap(Dictionary<string, long> m, string target, string hook, string stub, bool mutate)
    {
        if (!mutate) m[stub] = m[target];
        m[target] = m[hook];
    }
    static int sEa, sOurs, sBu, sDepth;
    static void Call(Dictionary<string, long> m, long id)
    {
        if (++sDepth > 8) return;   // a stub that runs its own hook would loop
        if (id == kEa) sEa++;
        else if (id == kOurH) { sOurs++; Call(m, m["ourS"]); }
        else if (id == kBuH) { sBu++; Call(m, m["buS"]); }
    }
    // Install in the given order, run one call, check each body ran once; null when the call does not run each once.
    static string SimChain(bool atlasFirst, bool ts3fixes, bool mutate)
    {
        Dictionary<string, long> m = new Dictionary<string, long>();
        m["t"] = kEa; m["ourH"] = kOurH; m["ourS"] = kOurS; m["buH"] = kBuH; m["buS"] = kBuS;
        if (atlasFirst || !ts3fixes) Swap(m, "t", "ourH", "ourS", mutate);
        if (ts3fixes) Swap(m, "t", "buH", "buS", mutate);
        if (!atlasFirst && ts3fixes) Swap(m, "t", "ourH", "ourS", mutate);
        sEa = sOurs = sBu = sDepth = 0;
        Call(m, m["t"]);
        if (sEa != 1 || sOurs != 1 || sBu != (ts3fixes ? 1 : 0)) return null;
        long buH = ts3fixes ? m["buH"] : 0;
        List<long> walk = FogCore.ChainWalk(m["t"], m["ourH"], m["ourS"], buH, ts3fixes ? m["buS"] : 0);
        return FogCore.ChainState(walk, m["ourH"], buH, FogCore.IdClass(walk[walk.Count - 1]) == FogCore.IdClass(kEa));
    }

    static int Main()
    {
        // ---- tiles ----
        Check(FogCore.Tile(0f) == 0 && FogCore.Tile(2047.9f) == 0 && FogCore.Tile(2048f) == 1 && FogCore.Tile(-0.1f) == -1, "tile of a coordinate: 2048 m, floor");
        Check(FogCore.Tile(FogCore.Follow(1900f, 0f, 256f)) == 1 && FogCore.Tile(FogCore.Follow(100f, 256f, 0f)) == -1
            && FogCore.Follow(500f, -512f, -512f) == 500f, "a held point follows the land through a slide (tile 0 -> 1, 0 -> -1, no slide)");
        long k = FogCore.Key(-3, 7);
        Check(FogCore.KeyX(k) == -3 && FogCore.KeyZ(k) == 7, "tile key round trip (negative x)");
        Check(FogCore.Stage(true, 0) == FogCore.kGeneral && FogCore.Stage(true, 5) == FogCore.kGeneral, "terrain pending: general fog, lots or not");
        Check(FogCore.Stage(false, 2) == FogCore.kTerrain && FogCore.Stage(false, 0) == FogCore.kReady, "ground ready: terrain stage while a lot is pending, else lot-ready");
        Check(FogCore.TileDist(0, 0, 100, 100) == 0f && FogCore.TileDist(1, 0, 2000, 0) == 48f, "distance to a tile: 0 inside, to the nearest edge outside");

        // ---- stage transitions, one tile through all three stages ----
        FogCore.Tracker t = new FogCore.Tracker();
        List<string> lines = new List<string>();
        t.Begin(); t.Tile(1, 0, true, -1, -1); t.Lot(0xA, 1, 0, true); t.Lot(0xB, 1, 0, true); t.Lot(0xC, 0, 0, false); t.Commit(1000, lines);
        Check(Has(lines, "Fog tile 1,0: stage general (lots pending 2/2)"), "first sight: general stage line");
        Check(!Has(lines, "Fog tile 0,0"), "a tile with nothing pending is not logged");
        Check(t.StageOf(1, 0) == FogCore.kGeneral && t.TerrainPending(1, 0) && t.StageOf(0, 0) == FogCore.kReady, "stage per tile read back");
        Check(!Has(lines, "Fog lot"), "no per-lot line at first sight (the tile line counts them)");
        int rev = t.Rev;
        lines.Clear(); t.Begin(); t.Tile(1, 0, false, 700, 120); t.Lot(0xA, 1, 0, true); t.Lot(0xB, 1, 0, true); t.Lot(0xC, 0, 0, false); t.Commit(1800, lines);
        Check(Has(lines, "Fog tile 1,0: stage terrain after 800 ms (lots pending 2/2)"), "terrain ready: ground clears, lots keep their clouds");
        Check(t.Rev != rev && !t.TerrainPending(1, 0) && t.LotPending(0xA), "terrain stage: ground walkable, lot still pending");
        lines.Clear(); t.Begin(); t.Lot(0xA, 1, 0, false); t.Lot(0xB, 1, 0, true); t.Lot(0xC, 0, 0, false); t.Commit(2500, lines);
        Check(Has(lines, "Fog lot 0x000000000000000A: clear after 1500 ms (tile 1,0)"), "a lot clears on its own with its time");
        Check(!Has(lines, "Fog tile 1,0: stage"), "one lot of two clear: the tile stays at terrain");
        t.Hold(1, 0, 4000, true); t.Hold(1, 0, 9000, false);
        t.Prefetched(0xB);
        Check(!t.Need(0xB, 1, 0, true, false), "a prefetched lot needed while still pending: no hit");
        t.Prefetched(0xB);
        lines.Clear(); t.Begin(); t.Lot(0xA, 1, 0, false); t.Lot(0xB, 1, 0, false); t.Lot(0xC, 0, 0, false); t.Commit(3000, lines);
        Check(t.Need(0xB, 1, 0, false, false), "a prefetched lot first needed when ready: hit");
        Check(Has(lines, "Fog tile 1,0: stage lot-ready after 1200 ms (lots pending 0/2)"), "all lots in: lot-ready");
        Check(Has(lines, "Fog lot 0x000000000000000B: clear after 2000 ms"), "second lot clear line");
        Check(Count(lines, "Fog cost: tile 1,0 terrain 700 ms, routing 120 ms, lots 2/2, prefetch hits 0, edge holds 2 (13000 ms, household max 4000 ms)") == 1,
            "cost line at lot-ready: the producer's terrain and routing ms, lots, holds, household max");
        lines.Clear(); t.Begin(); t.Lot(0xA, 1, 0, false); t.Lot(0xB, 1, 0, false); t.Lot(0xC, 0, 0, false); t.Commit(3500, lines);
        Check(lines.Count == 0, "nothing changed: no line");

        // measured terrain ms when the producer gives none; a lot paged out again clouds with a line
        FogCore.Tracker m = new FogCore.Tracker();
        lines.Clear(); m.Begin(); m.Tile(2, 2, true, -1, -1); m.Commit(0, lines);
        lines.Clear(); m.Begin(); m.Tile(2, 2, false, -1, -1); m.Commit(2500, lines);
        Check(Has(lines, "Fog cost: tile 2,2 terrain 2500 ms, routing - ms, lots 0/0"), "terrain ms measured general -> ready, routing unknown");
        lines.Clear(); m.Begin(); m.Lot(0x10, 0, 0, false); m.Commit(3000, lines);
        lines.Clear(); m.Begin(); m.Lot(0x10, 0, 0, true); m.Commit(3100, lines);
        Check(Has(lines, "Fog lot 0x0000000000000010: clouded (tile 0,0)") && Has(lines, "Fog tile 0,0: stage terrain (lots pending 1/1)"), "a ready lot paged out again: clouded line, tile back at terrain");
        List<ulong> ids = new List<ulong>(); List<long> tiles = new List<long>(); m.Clouded(ids, tiles);
        Check(ids.Count == 1 && ids[0] == 0x10 && tiles[0] == FogCore.Key(0, 0), "clouded set for the native query (lanes D / E)");
        lines.Clear(); m.Begin(); m.Commit(3200, lines);
        Check(!m.LotPending(0x10) && Has(lines, "Fog tile 0,0: stage lot-ready"), "a lot that left the world is forgotten");

        // ---- crossing gate ----
        // route target / autonomy target / travel into a clouded lot: all arrive as a route whose end lies on the lot
        Check(FogCore.Gate(false, false, true, false, false, 0) == FogCore.kHold, "NPC route into a clouded lot: held");
        Check(FogCore.Gate(false, false, true, false, true, 0) == FogCore.kHold, "household route (autonomy target) into a clouded lot: held");
        Check(FogCore.Gate(false, false, false, false, true, 0) == FogCore.kGo && FogCore.Gate(false, false, false, false, false, 0) == FogCore.kGo, "cleared lot and terrain: go");
        Check(FogCore.Gate(false, false, true, true, false, 0) == FogCore.kGo, "a Sim already on the clouded lot is not held (it moves within it)");
        Check(FogCore.Gate(true, false, false, false, false, 0) == FogCore.kHold, "route (travel) into a terrain-pending tile: held");
        Check(FogCore.Gate(true, true, false, false, false, 0) == FogCore.kGo, "inside the pending tile already: go");
        Check(FogCore.Gate(false, true, false, false, true, 0) == FogCore.kGo, "walking on cleared terrain while a lot elsewhere is clouded: go");
        Check(FogCore.Gate(false, false, true, false, true, 9999) == FogCore.kHold && FogCore.Gate(false, false, true, false, true, 10000) == FogCore.kTop,
            "household held > 10 s: the lot becomes top priority");
        Check(FogCore.Gate(false, false, true, false, true, 29999) == FogCore.kTop && FogCore.Gate(false, false, true, false, true, 30000) == FogCore.kCeiling,
            "household ceiling: the route goes (never given up, never moved)");
        bool neverGiveUp = true;
        for (double ms = 0; ms < 200000; ms += 500) { int g = FogCore.Gate(true, false, true, false, true, ms); if (g == FogCore.kGiveUp) neverGiveUp = false; }
        Check(neverGiveUp, "a household Sim's route is never failed by the gate");
        Check(FogCore.Gate(false, false, true, false, false, 59999) == FogCore.kHold && FogCore.Gate(false, false, true, false, false, 60000) == FogCore.kGiveUp,
            "NPC waits longer, then its route fails (replan)");
        Check(FogCore.Gate(false, false, true, false, false, 20000) == FogCore.kHold, "an NPC never gets top priority from the gate");
        Check(FogCore.HouseholdScope(false, false, false, true) && FogCore.HouseholdScope(false, false, true, false), "unknown scope (no description / no household) counts as household");
        Check(FogCore.HouseholdScope(true, false, true, true) && FogCore.HouseholdScope(false, true, true, true) && !FogCore.HouseholdScope(false, false, true, true), "selected and active household count; a plain NPC does not");

        // ---- prefetch order ----
        List<FogCore.Want> wants = new List<FogCore.Want>();
        wants.Add(W(false, 0x1, 0, 0, 50, false));
        wants.Add(W(true, 0, 1, 0, 300, false));
        wants.Add(W(false, 0x2, 0, 0, 20, false));
        wants.Add(W(false, 0x3, 1, 0, 10, true));
        wants.Add(W(true, 0, 0, 1, 100, false));
        wants.Add(W(false, 0x4, 0, 0, 900, false));
        List<FogCore.Want> o = FogCore.PrefetchOrder(wants, 500);
        Check(o.Count == 5, "beyond the horizon: left out");
        Check(o[0].Terrain && o[0].Tz == 1 && o[1].Terrain && o[1].Tx == 1, "terrain first, nearest tile first");
        Check(o[2].Lot == 0x2 && o[3].Lot == 0x1, "then lots on ready ground, nearest first");
        Check(o[4].Lot == 0x3, "a lot on pending ground comes after (it cannot clear before its ground)");
        FogCore.Tracker p = new FogCore.Tracker();
        p.PrefetchedTile(3, 3);
        Check(p.Need(0, 3, 3, false, false) && !p.Need(0, 3, 3, false, false), "a prefetched tile ready when first crossed: one hit, counted once");
        p.PrefetchedTile(4, 4);
        Check(!p.Need(0, 4, 4, false, true) && p.Hits == 1, "a prefetched tile still pending when crossed: no hit");

        // ---- the route's path: hold at the first pending content on the way, not only at the end ----
        List<FogCore.Area> areas = new List<FogCore.Area>();
        areas.Add(Rect(0x50, 100, 0, 140, 40));     // a pending lot across the path
        areas.Add(Rect(0x60, -20, -20, 20, 20));    // a pending lot the Sim stands on
        Dictionary<long, bool> pendTiles = new Dictionary<long, bool>();
        FogCore.TilePending tp = delegate(int x, int z) { return pendTiles.ContainsKey(FogCore.Key(x, z)); };
        float[] px, pz; int n = Line(0, 10, 300, 10, 4f, out px, out pz);
        ulong blot; bool bterr;
        int at = FogCore.FirstBlocked(px, pz, n, tp, areas, out blot, out bterr);
        Check(at > 0 && blot == 0x50 && !bterr && px[at] >= 100f && px[at - 1] < 100f, "a route through a pending lot to a ready end: held at that lot's edge");
        List<FogCore.Area> none = new List<FogCore.Area>();
        Check(FogCore.FirstBlocked(px, pz, n, tp, none, out blot, out bterr) == -1, "nothing pending on the way: go");
        Check(FogCore.FirstBlocked(px, pz, n, tp, new List<FogCore.Area>(new FogCore.Area[] { areas[1] }), out blot, out bterr) == -1, "the pending lot the Sim stands on does not hold it (it walks off)");
        n = Line(1000, 10, 3000, 10, 4f, out px, out pz);
        pendTiles[FogCore.Key(1, 0)] = true;
        at = FogCore.FirstBlocked(px, pz, n, tp, none, out blot, out bterr);
        Check(at > 0 && bterr && FogCore.Tile(px[at]) == 1 && FogCore.Tile(px[at - 1]) == 0, "a route through a terrain-pending tile to a ready tile beyond: held at the tile edge");
        n = Line(2100, 10, 2500, 10, 4f, out px, out pz);
        Check(FogCore.FirstBlocked(px, pz, n, tp, none, out blot, out bterr) == -1, "inside the pending tile already: moving within it goes");
        n = Line(2100, 10, 4500, 10, 4f, out px, out pz);
        pendTiles[FogCore.Key(2, 0)] = true;
        at = FogCore.FirstBlocked(px, pz, n, tp, none, out blot, out bterr);
        Check(at > 0 && bterr && FogCore.Tile(px[at]) == 2, "leaving a pending tile into another pending tile: held");
        Check(FogCore.kEdgeBackM < FogCore.kApproachMinM && FogCore.kPathStepM <= FogCore.kEdgeBackM + 1f, "the edge stop lies before the first pending sample");

        // ---- DoRoute swap chain read-back (ts3fixes BlockedUse) ----
        // A model of the MonoMethod identities (class word, token) and of the header swap both mods use: the stub gets the
        // target's identity, then the target gets the hook's. Calls dispatch by identity, as the interpreter compiles them.
        foreach (bool atlasFirst in new bool[] { true, false })
        {
            string want = atlasFirst ? "chained: BlockedUse -> ours -> EA" : "chained: ours -> BlockedUse -> EA";
            string got = SimChain(atlasFirst, true, false);
            Check(got == want, "order " + (atlasFirst ? "Atlas first" : "ts3fixes first") + ": " + got);
        }
        Check(SimChain(true, false, false) == "alone: ours -> EA (ts3fixes not loaded)", "ts3fixes absent: alone");
        Check(FogCore.ChainState(FogCore.ChainWalk(kOurH, kOurH, kEa, kBuH, kEa), kOurH, kBuH, true) == "alone: ours -> EA (ts3fixes BlockedUse not on DoRoute)", "BlockedUse loaded, its swap not in: alone");
        Check(SimChain(true, true, true) == null && SimChain(false, true, true) == null, "mutation (swap leaves the stub as it was): the model catches the broken chain");
        Check(FogCore.ChainState(FogCore.ChainWalk(kBuH, kOurH, kEa, kBuH, kEa), kOurH, kBuH, true) == "NOT CHAINED: BlockedUse -> EA", "ours bypassed: NOT CHAINED, named");
        Check(FogCore.ChainState(FogCore.ChainWalk(kOurH, kOurH, kOther, kBuH, kEa), kOurH, kBuH, false) == "NOT CHAINED: ours -> other", "a third mod under ours: named, not claimed as EA");
        Check(FogCore.ChainState(FogCore.ChainWalk(kBuH, kOurH, kOther, kBuH, kOurH), kOurH, kBuH, false) == "NOT CHAINED: BlockedUse -> ours -> other", "both hooks but a foreign bottom: not claimed as chained to EA");
        Check(FogCore.IdClass(FogCore.MethodId(unchecked((int)0x8ABC0010), 0x06001234)) == unchecked((int)0x8ABC0010), "identity keeps the class word (high bit set)");

        Console.WriteLine((sFails == 0 ? "PASS" : "FAIL") + " fog self-check: " + sChecks + " checks, " + sFails + " failed");
        return sFails == 0 ? 0 : 1;
    }
}
