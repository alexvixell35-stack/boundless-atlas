// Layered tile page-out, game half (docs/071; rules in TilePageCore.cs). Census only in this build: idle unless
// atlas.asi runs with [PagedLots] Probe=1 and [Stream] TilePageOut=1 (Native.StreamCfg(12) is then 1), and with it on
// nothing is paged, moved or changed: it counts and logs.
//
// Every 5 s in live play, from the P1 poll task: every Sim and every lot goes into its tile ([Stream] TileM), household,
// selected and unknown-scope Sims also as viewers with their route goal, and the core says which tiles are inactive, how
// long, and what their next page-out step would be. Layer 1 (far-Sim) is not wired, so the interim rule holds: a tile
// with any Sim is active. Layer 3 has no actuator yet, so a tile whose lots are all clouded reports "blocked" with the
// missing holder kinds named once. Layer 2's actuator is Recloud.cs.
//
// Household rule: read-only. Leaks: the idle timer keeps only tiles of the last census and is dropped at world quit.
using System;
using System.Collections.Generic;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Routing;
using Sims3.SimIFace;

namespace Atlas
{
    public static class TilePage
    {
        const int kLines = 5, kCensusMs = 5000, kSummaryMs = 60000, kIdleNeedMs = 30000;
        const int kActuators = 0;        // holder kinds layer 3 can handle in this build: none
        const bool kFarSim = false;      // layer 1 (Sims to far-Sim state) is not wired: docs/071 interim rule
        static readonly TilePageCore.Idle sIdle = new TilePageCore.Idle();
        static readonly PredictCore.Limiter sLim = new PredictCore.Limiter();
        static bool sStarted;
        static ulong sCensusUs, sSummaryUs;
        static int sCensuses, sFaults;
        const int kStreetMs = 300000;
        static readonly Dictionary<long, int> sStreet = new Dictionary<long, int>();   // tile key -> off-lot objects, last scan
        static ulong sStreetUs;
        static string sStreetNote = "";

        static void Say(string line) { PagedLots.Say(line); }

        public static bool On()
        {
            if (!AtlasNative.Has(AtlasNative.kStream) || !AtlasNative.Has(AtlasNative.kP1)) return false;   // never call a missing internal call (AtlasNative.cs)
            try
            {
                if (Native.StreamCfg(12) != 1) return false;
                if (!sStarted)
                {
                    sStarted = true;
                    string missing = "";
                    for (int k = 0; k < TilePageCore.kKinds; k++) if ((TilePageCore.Missing(TilePageCore.kAllKinds, kActuators) & (1 << k)) != 0) missing += (missing.Length == 0 ? "" : ",") + TilePageCore.kKindNames[k];
                    Say("atlas:tile script on version " + TilePageCore.kVersion + " TileM=" + Native.StreamCfg(13) + " marginM=" + Native.FarM() + " far-sim=" + (kFarSim ? 1 : 0)
                        + " census only; layer 3 holders without an actuator: " + (missing.Length == 0 ? "none" : missing));
                }
                return true;
            }
            catch (Exception) { return false; }
        }

        static void AddSim(Sim sim, bool household, TilePageCore.Census c, List<TilePageCore.Viewer> viewers, ref int unplaced)
        {
            Vector3 p;
            try { p = sim.Position; } catch (Exception) { unplaced++; return; }
            if (float.IsNaN(p.x) || float.IsNaN(p.z)) { unplaced++; return; }
            c.Sim(p.x, p.z, true, household);
            if (!household) return;
            TilePageCore.Viewer v = new TilePageCore.Viewer();
            v.X = p.x; v.Z = p.z;
            try
            {
                FollowRouteAction f = sim.RoutingComponent != null ? sim.RoutingComponent.GetCurrentRouteAction() as FollowRouteAction : null;
                Route r = f != null ? f.RouteToBeFollowed : null;
                Vector3 dest;
                if (r != null && r.GetDestPoint(out dest)) { v.Routing = true; v.DestX = dest.x; v.DestZ = dest.z; }
            }
            catch (Exception) { v.Routing = true; v.DestX = v.DestZ = float.NaN; }   // unreadable route: counts as entering every tile
            viewers.Add(v);
            List<Vector3> shown = new List<Vector3>();   // HB-0 (docs/057): a Sim on a houseboat is also where its boat is shown
            HouseboatGuard.AddShown(sim, shown);
            foreach (Vector3 s in shown) { TilePageCore.Viewer b = new TilePageCore.Viewer(); b.X = s.x; b.Z = s.z; viewers.Add(b); }
        }

        // from the P1 poll task, after Recloud.Tick
        public static void Tick()
        {
            if (!AtlasNative.Has(AtlasNative.kStream) || !AtlasNative.Has(AtlasNative.kP1) || !On()) return;   // never call a missing internal call (icall-guard-check)
            ulong nowUs = Native.Micros();
            if (nowUs < sCensusUs || !Predict.Allowed()) return;   // live, unpaused, no CAS, no build mode, no rebase
            sCensusUs = nowUs + (ulong)kCensusMs * 1000;
            try { Census(nowUs); }
            catch (Exception e)
            {
                sFaults++;
                if (sLim.Take("fault", kLines)) Say("atlas:tile fault census " + e.GetType().Name + ": " + e.Message);
            }
        }

        static void Census(ulong nowUs)
        {
            float tileM = Native.StreamCfg(13), marginM = Native.FarM();
            TilePageCore.Census c = new TilePageCore.Census(tileM);
            List<TilePageCore.Viewer> viewers = new List<TilePageCore.Viewer>();
            int unplaced = 0;
            Household hh = Household.ActiveHousehold;
            Sim selected = Sim.ActiveActor;
            if (hh == null || selected == null) unplaced++;   // household unknown: every tile is unknown scope
            foreach (Sim sim in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (sim == null || sim.HasBeenDestroyed) continue;
                bool household;
                try { household = sim == selected || sim.SimDescription == null || sim.Household == null || sim.Household == hh; } catch (Exception) { household = true; }
                AddSim(sim, household, c, viewers, ref unplaced);
            }
            Dictionary<ulong, bool> born = new Dictionary<ulong, bool>();
            if (AtlasNative.Has(AtlasNative.kBorn)) { int n = Native.BornCount(); for (int i = 0; i < n; i++) born[Native.BornId(i)] = true; }
            ulong outLot = PagedLots.OutLot();
            foreach (Lot lot in LotManager.AllLots)
            {
                if (lot == null || lot.IsWorldLot) continue;
                int state; Vector3 p;
                try
                {
                    p = lot.Position;
                    state = born.ContainsKey(lot.LotId) || lot.LotId == outLot ? TilePageCore.kLotClouded
                          : PagedLots.HouseholdRefusal(lot) != null ? TilePageCore.kLotKept : TilePageCore.kLotLoaded;
                }
                catch (Exception) { unplaced++; continue; }
                c.Lot(p.x, p.z, state);
            }
            bool scanned = nowUs >= sStreetUs;
            if (scanned) { sStreetUs = nowUs + (ulong)kStreetMs * 1000; StreetScan(tileM); }
            foreach (KeyValuePair<long, int> kv in sStreet) c.Street(kv.Key, kv.Value);
            c.Close(viewers, marginM, unplaced);
            if (scanned)
            {
                int[] sc = c.StreetCounts();
                Say("atlas:tile street objects=" + sc[0] + " tiles=" + sc[1] + " largest-tile=" + sc[2] + " scan-ms=" + ((Native.Micros() - nowUs) / 1000.0).ToString("F1") + " " + sStreetNote);
            }
            sCensuses++;
            long nowMs = (long)(nowUs / 1000);
            int ready = 0, toCloud = 0, blocked = 0, lotsReady = 0;
            foreach (TilePageCore.Tile t in c.Tiles.Values)
            {
                long idleMs = sIdle.Update(t.Key, TilePageCore.Active(t, kFarSim) == TilePageCore.kInactive, nowMs);
                int step = TilePageCore.NextOut(t, kFarSim, kActuators);
                if (step == TilePageCore.kNone || !TilePageCore.MayStart(idleMs, kIdleNeedMs)) continue;
                ready++;
                if (step == TilePageCore.kStepLots) { toCloud++; lotsReady += t.LotsLoaded; } else if (step == TilePageCore.kBlocked) blocked++;
                if (sLim.Take("plan", kLines)) Say("atlas:tile plan tile=(" + TilePageCore.X(t.Key) + "," + TilePageCore.Z(t.Key) + ") next=" + TilePageCore.StepName(step) + " lots=" + t.LotsLoaded + " clouded=" + t.LotsClouded + " idle=" + (idleMs / 1000) + " s (census only: nothing paged)");
            }
            sIdle.Keep(c.Tiles);
            int[] n2 = c.Counts(kFarSim);
            string line = "tiles=" + c.Tiles.Count + " inactive=" + n2[TilePageCore.kInactive] + " household-in=" + n2[TilePageCore.kHouseholdIn] + " household-entering=" + n2[TilePageCore.kHouseholdEntering]
                + " sims-no-far-sim=" + n2[TilePageCore.kSimsNoFarSim] + " kept-lot=" + n2[TilePageCore.kKeptLot] + " unknown-scope=" + n2[TilePageCore.kUnknownScope]
                + " idle-ready=" + ready + " next-lots-to-cloud=" + toCloud + " (" + lotsReady + " lots) blocked=" + blocked;
            if (nowUs < sSummaryUs) return;   // the first census, then once a minute
            sSummaryUs = nowUs + (ulong)kSummaryMs * 1000;
            Say("atlas:tile census " + line + " viewers=" + viewers.Count + " unplaced=" + unplaced + " TileM=" + tileM + " censuses=" + sCensuses + " faults=" + sFaults);
        }

        // Street cloud census (docs/071 claim 2: "not yet counted"): every object on the world lot that is not a Sim, per
        // tile, with the five most common classes. Read-only. Every 5 min: the world lot holds thousands of objects.
        static void StreetScan(float tileM)
        {
            sStreet.Clear();
            Dictionary<string, int> classes = new Dictionary<string, int>();
            int unread = 0;
            Lot world = LotManager.GetWorldLot();
            if (world == null) { sStreetNote = "no world lot"; return; }
            // the lot's own GetObjects, which the world lot overrides: Queries.GetObjects<T>(lot) asks by lot id and answers
            // nothing for the world lot (game run 2026-12-04: objects=0 in Sunset Valley on every scan)
            GameObject[] list = world.GetObjects<GameObject>();
            if (list.Length == 0)
            {
                // self-check: an empty list against a second source, every object by the lot it names
                int named = 0;
                foreach (GameObject o in Sims3.Gameplay.Queries.GetObjects<GameObject>())
                    try { if (o != null && !(o is Sim) && o.LotCurrent == world) named++; } catch (Exception) { }
                if (named > 0) Say("atlas:tile street self-check FAIL: the world lot lists 0 objects, " + named + " objects name it as their lot");
            }
            foreach (GameObject o in list)
            {
                if (o == null || o is Sim) continue;
                try
                {
                    Vector3 p = o.Position;
                    if (float.IsNaN(p.x) || float.IsNaN(p.z)) { unread++; continue; }
                    long k = TilePageCore.Key(p.x, p.z, tileM);
                    int n; sStreet.TryGetValue(k, out n); sStreet[k] = n + 1;
                    string cls = o.GetType().Name;
                    classes.TryGetValue(cls, out n); classes[cls] = n + 1;
                }
                catch (Exception) { unread++; }
            }
            List<KeyValuePair<string, int>> top = new List<KeyValuePair<string, int>>(classes);
            top.Sort(delegate(KeyValuePair<string, int> a, KeyValuePair<string, int> b) { return a.Value != b.Value ? b.Value.CompareTo(a.Value) : string.CompareOrdinal(a.Key, b.Key); });
            sStreetNote = "classes=" + classes.Count + " unread=" + unread + " top=";
            for (int i = 0; i < top.Count && i < 5; i++) sStreetNote += (i == 0 ? "" : ",") + top[i].Key + ":" + top[i].Value;
        }

        // from Born.WorldQuit
        public static void WorldQuit()
        {
            if (sStarted) Say("atlas:tile world-quit censuses=" + sCensuses + " faults=" + sFaults + " idle-tiles=" + sIdle.Count + " street-tiles=" + sStreet.Count);
            sStreet.Clear(); sStreetUs = 0; sStreetNote = "";
            sIdle.Clear(); sLim.Clear(); sCensusUs = sSummaryUs = 0; sCensuses = 0;
        }
    }
}
