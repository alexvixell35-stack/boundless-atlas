// MW-4 checks (mods/atlas/src/MwPageCore.cs): the 64 m square grid, the circle counts of docs/049 §4.1, hysteresis,
// load order (near, corridor, rest), drops farthest first, the lot budget, the clip, pockets, world-lot objects (G-569).
using System;
using System.Collections.Generic;
using Atlas;

static partial class MwTest
{
    static MwPageCore.Want Want(int id, float r, params float[] xz)
    {
        MwPageCore.Want w = new MwPageCore.Want { Id = id, R = r };
        for (int i = 0; i + 1 < xz.Length; i += 2) { w.X.Add(xz[i]); w.Z.Add(xz[i + 1]); }
        return w;
    }
    static List<MwPageCore.Want> Wants(params MwPageCore.Want[] w) { return new List<MwPageCore.Want>(w); }
    static void Drain(MwPageCore.Pager p, MwPageCore.SquareMap map) { while (p.Queue.Count + p.DropQueue.Count > 0) p.Step(map, 1000, null, null); }
    static float DiscDist(long key, List<MwPageCore.Want> wants)
    {
        float best = float.MaxValue, sx = MwPageCore.Centre(MwPageCore.KeyX(key)), sz = MwPageCore.Centre(MwPageCore.KeyZ(key));
        foreach (MwPageCore.Want w in wants)
            for (int d = 0; d < w.X.Count; d++) best = Math.Min(best, (float)Math.Sqrt((sx - w.X[d]) * (sx - w.X[d]) + (sz - w.Z[d]) * (sz - w.Z[d])) - w.R);
        return best;   // <= 0: wanted; <= 64: kept
    }
    static int CircleSquares(float r, float cx, float cz)
    {
        MwPageCore.Pager p = new MwPageCore.Pager();
        p.Plan(Wants(Want(1, r, cx, cz)));
        return p.Queue.Count;
    }

    static void PageTests()
    {
        const float cx = 65536f, cz = 131072f;   // far past any EA world: no world-size constant
        Chk(MwPageCore.Index(0) == 0 && MwPageCore.Index(63.9f) == 0 && MwPageCore.Index(64) == 1 && MwPageCore.Index(-0.1f) == -1
            && MwPageCore.KeyX(MwPageCore.Key(-3, 7)) == -3 && MwPageCore.KeyZ(MwPageCore.Key(-3, 7)) == 7 && MwPageCore.KeyX(MwPageCore.Key(5, -2)) == 5 && MwPageCore.KeyZ(MwPageCore.Key(5, -2)) == -2
            && MwPageCore.Centre(1) == 96f, "page: 64 m grid, signed square keys");
        Chk(CircleSquares(256, cx, cz) == 52 && CircleSquares(512, cx, cz) == 208 && CircleSquares(768, cx, cz) == 448 && CircleSquares(1024, cx, cz) == 812 && CircleSquares(2048, cx, cz) == 3228,
            "page: circle of squares 52 / 208 / 448 / 812 / 3228 (docs/049 §4.1): " + CircleSquares(256, cx, cz) + " " + CircleSquares(512, cx, cz) + " " + CircleSquares(768, cx, cz) + " " + CircleSquares(1024, cx, cz) + " " + CircleSquares(2048, cx, cz));
        MwPageCore.Rect lr = MwPageCore.LiveRect(100, 200, 300, 400, 256);
        Chk(lr.X0 == -156 && lr.Z0 == -56 && lr.X1 == 556 && lr.Z1 == 656 && lr.Has(-156, -56) && !lr.Has(556, 0) && !lr.Has(0, 656), "page: live rect = extent + radius, half open");
        Chk(MwPageCore.LotsPerStep(3, 2) == 3 && MwPageCore.LotsPerStep(2, 1) == 1 && MwPageCore.LotsPerStep(0.1f, 1) == 1 && MwPageCore.LotsPerStep(4, 2) == 5, "page: lots per step from the loader A budget, at least 1");

        // ---- first plan: nearest first, class 0 around the Sim ----
        MwPageCore.Pager p = new MwPageCore.Pager();
        List<MwPageCore.Want> w = Wants(Want(1, 256, cx, cz));
        p.Plan(w);
        bool sorted = true; int near = 0;
        for (int i = 0; i < p.Queue.Count; i++)
        {
            if (i > 0 && MwPageCore.Compare(p.Queue[i - 1], p.Queue[i]) > 0) sorted = false;
            if (p.Queue[i].Class == 0) near++;
        }
        Chk(sorted && near == 12 && p.Queue[0].Class == 0 && p.Queue[11].Class == 0 && p.Queue[12].Class == 2 && p.Wanted == 52, "page: queue inward-out, 12 squares within 128 m first");
        Drain(p, null);
        Chk(p.Loaded.Count == 52 && p.Loads == 52 && p.Drops == 0, "page: drained = the wanted circle");

        // ---- hysteresis: a Sim pacing 40 m never drops, and coming back loads nothing ----
        w = Wants(Want(1, 256, cx + 40, cz)); p.Plan(w); Drain(p, null);
        int loads = p.Loads;
        Chk(p.Drops == 0 && loads > 52, "page: +40 m loads the leading arc, drops nothing (one square of hysteresis)");
        for (int i = 0; i < 10; i++) { w = Wants(Want(1, 256, cx + (i % 2) * 40, cz)); p.Plan(w); Drain(p, null); }
        Chk(p.Drops == 0 && p.Loads == loads, "page: pacing 40 m: no load, no drop");

        // ---- a far move: drops farthest first, loads the new circle, nothing wanted is ever dropped ----
        w = Wants(Want(1, 256, cx + 2048, cz));
        p.Plan(w);
        bool far = p.DropQueue.Count == p.Loaded.Count && p.Queue.Count == 52, desc = true;
        for (int i = 1; i < p.DropQueue.Count; i++) if (DiscDist(p.DropQueue[i - 1].Key, w) < DiscDist(p.DropQueue[i].Key, w)) desc = false;
        Chk(far && desc && DiscDist(p.DropQueue[0].Key, w) > DiscDist(p.DropQueue[p.DropQueue.Count - 1].Key, w), "page: far move: every old square dropped, farthest first");
        Drain(p, null);
        Chk(p.Loaded.Count == 52, "page: after the move the loaded set is the new circle");

        // ---- lot budget: squares are whole, the first always goes ----
        MwPageCore.SquareMap one = new MwPageCore.SquareMap();
        for (int iz = -40; iz < 40; iz++) for (int ix = -40; ix < 40; ix++) one.AddLot((ulong)(1000 + iz * 100 + ix), 5000 + ix * 64 + 32, 5000 + iz * 64 + 32);
        p.Clear(); w = Wants(Want(1, 256, 5000 + 64, 5000 + 64)); p.Plan(w);
        long q0 = p.Queue[0].Key, q2 = p.Queue[2].Key, q3 = p.Queue[3].Key;
        List<long> got = new List<long>();
        p.Step(one, 3, got, null);
        Chk(got.Count == 3 && got[0] == q0 && got[2] == q2 && p.Queue[0].Key == q3 && p.LotsLoaded == 3, "page: 3 lots per step = the 3 nearest squares");
        MwPageCore.SquareMap dense = new MwPageCore.SquareMap();
        for (int i = 0; i < 5; i++) dense.AddLot((ulong)i, MwPageCore.Centre(MwPageCore.KeyX(q3)), MwPageCore.Centre(MwPageCore.KeyZ(q3)));
        got.Clear(); p.Step(dense, 2, got, null);
        Chk(got.Count == 1 && got[0] == q3 && p.LotsLoaded == 8, "page: a dense square (5 lots, budget 2) still loads, alone");
        int before = p.Queue.Count;
        p.Step(one, 0, got, null);
        Chk(p.Queue.Count == before, "page: budget 0 starts nothing");
        Drain(p, one);
        w = Wants(Want(1, 256, 5000 + 1500, 5000)); p.Plan(w);
        got.Clear(); List<long> gone = new List<long>();
        p.Step(one, 4, got, gone);
        Chk(got.Count == 4 && gone.Count == 4 && p.LotsDropped == 4, "page: the same budget in and out per step");

        // ---- corridor: near squares, then the route in route order, then the sides ----
        MwPageCore.Want cw = Want(1, 512, cx, cz);
        MwPageCore.Route r = new MwPageCore.Route { X = new float[8], Z = new float[8], N = 8 };
        for (int i = 0; i < 8; i++) { r.X[i] = cx + i * 64; r.Z[i] = cz + 10; }   // 448 m east
        cw.Routes.Add(r);
        p.Clear(); p.Plan(Wants(cw));
        int last0 = -1, first1 = -1, last1 = -1, first2 = -1; bool along = true, sideNearer = false; float prevX = float.MinValue, maxAlong = 0;
        for (int i = 0; i < p.Queue.Count; i++)
        {
            MwPageCore.Pick k = p.Queue[i];
            if (k.Class == 0) last0 = i;
            if (k.Class == 1) { if (first1 < 0) first1 = i; last1 = i; if (k.Order < prevX) along = false; prevX = k.Order; maxAlong = Math.Max(maxAlong, k.Order); }
            if (k.Class == 2 && first2 < 0) first2 = i;
        }
        foreach (MwPageCore.Pick k in p.Queue) if (k.Class == 2 && k.Order < maxAlong) sideNearer = true;
        Chk(last0 == 11 && first1 == 12 && last1 < first2 && along && last1 - first1 + 1 >= 8 && sideNearer, "page: corridor squares after the near ring, in route order, before nearer side squares (" + first1 + ".." + last1 + ", sides from " + first2 + ")");
        p.Clear(); cw.Routes.Clear(); p.Plan(Wants(cw));
        bool none = true; foreach (MwPageCore.Pick k in p.Queue) if (k.Class == 1) none = false;
        Chk(none && p.Queue.Count == 208, "page: no route, no corridor class");

        // ---- MW-11 sim-only reach (§2.5): R = kNearM; the corridor adds its squares, kept while the route lasts ----
        List<MwPageCore.Want> disc = Wants(Want(1, MwPageCore.kNearM, cx, cz));
        MwPageCore.Want so = Want(1, MwPageCore.kNearM, cx, cz); so.SimOnly = true; so.Routes.Add(r);
        p.Clear(); p.Plan(Wants(so));
        int beyond = 0, beyondOther = 0; bool soAlong = true; float soPrev = float.MinValue;
        foreach (MwPageCore.Pick k in p.Queue)
        {
            if (DiscDist(k.Key, disc) <= 0f) continue;
            if (k.Class == 1) { beyond++; if (k.Order < soPrev) soAlong = false; soPrev = k.Order; } else beyondOther++;
        }
        Chk(beyond >= 10 && beyondOther == 0 && soAlong, "page: sim-only: the route corridor adds squares past R, in route order (" + beyond + ", other " + beyondOther + ")");
        Drain(p, null); p.Plan(Wants(so));
        Chk(p.DropQueue.Count == 0 && p.Queue.Count == 0, "page: sim-only: corridor squares stay while the route lasts");
        so.Routes.Clear(); p.Plan(Wants(so)); Drain(p, null);
        bool past = false; foreach (long k in p.Loaded.Keys) if (DiscDist(k, disc) > MwPageCore.kSquareM) past = true;
        Chk(!past && p.Loaded.Count >= CircleSquares(MwPageCore.kNearM, cx, cz), "page: sim-only: the route over, the corridor drops to R + 64 m");
        MwPageCore.Want fullW = Want(1, MwPageCore.kNearM, cx, cz); fullW.Routes.Add(r);
        p.Clear(); p.Plan(Wants(fullW));
        int fullBeyond = 0; foreach (MwPageCore.Pick k in p.Queue) if (DiscDist(k.Key, disc) > 0f) fullBeyond++;
        Chk(fullBeyond == 0, "page: a full tier's corridor only reorders its discs (" + fullBeyond + " past R)");
        MwPageCore.Want soClip = Want(1, MwPageCore.kNearM, cx, cz); soClip.SimOnly = true; soClip.Routes.Add(r);
        soClip.Clip = true; soClip.Rect = new MwPageCore.Rect(cx - 1000, cz - 1000, cx + 256, cz + 1000);
        p.Clear(); p.Plan(Wants(soClip));
        bool outside = false; foreach (MwPageCore.Pick k in p.Queue) if (!soClip.Rect.Has(MwPageCore.Centre(MwPageCore.KeyX(k.Key)), MwPageCore.Centre(MwPageCore.KeyZ(k.Key)))) outside = true;
        Chk(!outside && p.Queue.Count > 0, "page: sim-only: the corridor stays inside the live rectangle");

        // MW-11 (§2.5): full detail where the camera is: the selected Sim's location, or one whose live rectangle holds the target
        MwPageCore.Rect camLr = MwPageCore.LiveRect(900, 700, 1000, 800, 512);
        Chk(MwPageCore.CameraOn(true, camLr, 5000, 5000) && MwPageCore.CameraOn(false, camLr, 950, 750) && MwPageCore.CameraOn(false, camLr, 389, 189)
            && !MwPageCore.CameraOn(false, camLr, 1512.5f, 750) && !MwPageCore.CameraOn(false, camLr, 5000, 5000),
            "page: camera on a location: the selected Sim's, or the target inside its live rectangle (a rabbit-hole pocket holds the Sim)");

        // ---- clip, union, discs around Sims, pockets ----
        MwPageCore.Want half = Want(1, 256, cx, cz); half.Clip = true; half.Rect = new MwPageCore.Rect(cx, cz - 1000, cx + 1000, cz + 1000);
        p.Clear(); p.Plan(Wants(half));
        Chk(p.Queue.Count == 26, "page: clipped to the live rectangle (half the circle): " + p.Queue.Count);
        p.Clear(); p.Plan(Wants(Want(1, 256, cx, cz), Want(2, 256, cx + 5000, cz)));
        int two = p.Queue.Count;
        p.Clear(); p.Plan(Wants(Want(1, 256, cx, cz), Want(2, 256, cx + 128, cz)));
        Chk(two == 104 && p.Queue.Count > 52 && p.Queue.Count < 104, "page: two locations: far apart the sum, overlapping the union");
        p.Clear(); p.Plan(Wants(Want(1, 256, cx, cz, cx + 300, cz + 300)));
        bool corner = false; foreach (MwPageCore.Pick k in p.Queue) if (k.Key == MwPageCore.KeyAt(cx + 300 + 150, cz + 300 + 150)) corner = true;
        Chk(corner && p.Queue.Count > 52, "page: a disc per household Sim (a Sim near the corner keeps its surroundings)");
        p.Clear(); p.Plan(Wants(Want(100, 0, cx + 10, cz + 10)));
        Chk(p.Queue.Count == 1 && p.Queue[0].Key == MwPageCore.KeyAt(cx + 10, cz + 10), "page: a pocket wants the one square of its lot");
        p.Plan(Wants());
        Chk(p.Queue.Count == 0 && p.DropQueue.Count == 0 && p.Wanted == 0, "page: no location, nothing wanted");

        // ---- square map: lots by centre, world-lot objects per square (G-569) ----
        MwPageCore.SquareMap m = new MwPageCore.SquareMap();
        m.AddLot(7, 100, 100); m.AddLot(8, 63.9f, 64); m.AddWorldObj(900, 100, 127); m.AddWorldObj(901, 700, 700); m.AddWorldObj(902, 701, 702);
        Chk(m.Lots == 2 && m.WorldObjs == 3 && m.Squares == 3 && m.At(MwPageCore.Key(1, 1)).Lots.Count == 1 && m.At(MwPageCore.Key(1, 1)).WorldObjs.Count == 1
            && m.At(MwPageCore.Key(0, 1)).Lots[0] == 8 && m.At(MwPageCore.Key(10, 10)).WorldObjs.Count == 2 && m.At(MwPageCore.Key(5, 5)) == null, "page: square map of lots (by centre) and world-lot objects");
        p.Clear(); p.Plan(Wants(Want(100, 0, 700, 700))); p.Step(m, 1, null, null);
        Chk(p.Loads == 1 && p.LotsLoaded == 0 && p.WorldObjsLoaded == 2, "page: a square with only world-lot objects pages with them (G-569)");

        // ---- fuzz: random walks of 1-3 locations ----
        Random rnd = new Random(4096);
        int bad = 0;
        for (int run = 0; run < 60 && bad == 0; run++)
        {
            p.Clear();
            int nl = 1 + rnd.Next(3);
            float[] sx = new float[nl * 2], sz = new float[nl * 2];
            for (int i = 0; i < nl * 2; i++) { sx[i] = 3000 + rnd.Next(4000); sz[i] = 3000 + rnd.Next(4000); }
            for (int step = 0; step < 25 && bad == 0; step++)
            {
                List<MwPageCore.Want> ws = new List<MwPageCore.Want>();
                for (int l = 0; l < nl; l++)
                {
                    for (int s = l * 2; s < l * 2 + 2; s++) { sx[s] += rnd.Next(201) - 100; sz[s] += rnd.Next(201) - 100; }
                    ws.Add(Want(l + 1, l == 0 ? 512 : 256, sx[l * 2], sz[l * 2], sx[l * 2 + 1], sz[l * 2 + 1]));
                }
                p.Plan(ws);
                foreach (MwPageCore.Pick k in p.Queue) if (p.Loaded.ContainsKey(k.Key) || DiscDist(k.Key, ws) > 0.01f) bad++;
                foreach (MwPageCore.Pick k in p.DropQueue) if (!p.Loaded.ContainsKey(k.Key) || DiscDist(k.Key, ws) <= 64f) bad++;
                p.Step(one, 1 + rnd.Next(6), null, null);
                if (step % 5 == 4)
                {
                    Drain(p, one);
                    foreach (long k in p.Loaded.Keys) if (DiscDist(k, ws) > 64.01f) bad++;   // nothing kept past the hysteresis
                    foreach (MwPageCore.Want x in ws)   // no hole: every square within R of a Sim is loaded
                        for (int d = 0; d < x.X.Count; d++)
                            for (float a = -x.R; a <= x.R; a += 64) for (float b = -x.R; b <= x.R; b += 64)
                            {
                                long k = MwPageCore.KeyAt(x.X[d] + a, x.Z[d] + b);
                                if (DiscDist(k, ws) <= -0.01f && !p.Loaded.ContainsKey(k)) bad++;
                            }
                }
            }
        }
        Chk(bad == 0, "page fuzz: queue = wanted and not loaded, drops only past R + 64 m, drained = no hole and nothing past the hysteresis (" + bad + " bad)");
    }
}
