// Route-aware paging, script half ([PagedLots] RouteAware=1, default 0; docs/020 §12; pure part RouteAwareCore.cs).
// Replaces P1's "a Sim is routing within FarM m" refusal. Needs the crossing gate's DoRoute hooks ([Rings] CrossGate=1):
// every route a Sim, car, boat or houseboat starts is recorded here (Begin / End around the hook) with its sampled path.
//
// Page-out (PagedLots.Refusal -> Check): each recorded route is classified against the lot (RouteAwareCore.Classify):
//   target  -> defer (PagedLots.Out / Drop wait until the route ends, at most kMaxDeferMs, counted);
//   through -> the lot gets EA's own impassable discourage footprint (Route.AddDiscourageFootprint, bHighImpassable, the
//              mechanism EA's DynamicRegionBase and social groups use; a live one blocks routes [verified s3 docs/200 run 1])
//              owned by a hidden DynamicSlot just outside the lot (EA's route manager refuses a Lot's own id: no footprint
//              component), destroyed on unmark and before every save (nothing in the save). Before Out commits, each through
//              Sim's goal is planned with the mark live; a failed plan = no way around = defer. Marked lots: the Sim's
//              running route is replanned by EA's own mid-route push (RequestMidRoutePush, then DoRoute's r.Replan()).
//              All Sims, household included (Rodney 2026-12-04); household replans are counted apart.
//   routing Sim with no record -> unknown state: defer.
// Marked set = P1's page while written or dropped + born lots still empty (Tick, every ~0.5 s), bounded (kMaxMarks).
// A plan that fails on our mark (blocker is a marked lot) is the lot as destination or the only way: DoRoute's Begin
// first ignores the mark for that route (AddObjectToIgnoreForRoute), else drops the mark for the lot until it pages in;
// the crossing gate then holds the Sim at the edge and Tick pages P1's lot in at once (born lots: Fog.QueueJump).
// Cleanup: marks dropped on page-in (not wanted any more), on world quit, on switch off; never written to the save.
using System;
using System.Collections.Generic;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay;
using Sims3.Gameplay.Core;
using Sims3.SimIFace;

namespace Atlas
{
    public static partial class Native
    {
        // [PagedLots] RouteAware (docs/020 §12): 1 = route-aware page-out (P1's internal call group; absent = 0)
        [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.InternalCall)] public static extern int RouteAware();
    }

    public static class RouteAware
    {
        public const string kBuild = "routeaware-1";   // read back by the queue
        internal const string kDefer = "defer: ";

        sealed class Rec { public Route R; public Sim Sim; public bool Vehicle, Household, Pushed, Checked; public float[] Px, Pz; public int N; }
        static readonly Dictionary<object, Rec> sRoutes = new Dictionary<object, Rec>();   // by routing component; End removes
        static readonly RouteAwareCore.Marks sMarks = new RouteAwareCore.Marks();
        static readonly Dictionary<ulong, bool> sNeeded = new Dictionary<ulong, bool>();   // lots a route needs: left routable
        static readonly List<ulong> sFresh = new List<ulong>();                          // marked since the last Tick: replan through routes
        internal static readonly RouteAwareCore.Deferral sDefer = new RouteAwareCore.Deferral();
        static int sAroundNpc, sAroundHh, sRefused;
        static readonly Dictionary<ulong, GameObject> sOwners = new Dictionary<ulong, GameObject>();   // lot -> the mark's owner slot
        static bool sSaving, sBracket, sBracketOk;
        static int sOn = -1, sMarked, sUnmarked, sPushNpc, sPushHh, sStillThrough, sIgnored, sNoWayNpc, sNoWayHh, sPriorityIn, sFaults, sTicks, sLastIn;
        static string sLastWhy;

        static void Say(string line) { AtlasNative.Say(line); }
        static void Fault(string step, Exception e) { if (++sFaults <= 3) Say("p1 routeaware FAULT step=" + step + " " + e.GetType().Name + ": " + e.Message); }

        // switch read once from atlas.asi; live only with the crossing gate's hooks in (the routes come from them)
        internal static bool On
        {
            get
            {
                if (sOn < 0) { try { sOn = Read() == 1 ? 1 : 0; } catch (Exception) { sOn = 0; } if (sOn == 1) Say("p1 routeaware " + kBuild + " on (needs [Rings] CrossGate=1 for its route records)"); }
                return sOn == 1 && Fog.sGate;
            }
        }
        static int Read() { return AtlasNative.Has(AtlasNative.kP1) ? Native.RouteAware() : 0; }   // own method: an unbound call fails here, inside the try

        // the mark's owner object id (0 = no live mark)
        static ulong OwnerId(ulong lotId) { GameObject g; return sOwners.TryGetValue(lotId, out g) && g != null && !g.HasBeenDestroyed ? g.ObjectId.Value : 0UL; }

        static bool Rect(Lot lot, out float[] xs, out float[] zs)
        {
            xs = zs = null;
            Corners k = lot.Corners;
            if (k == null) return false;
            xs = new float[4]; zs = new float[4];
            for (int i = 0; i < 4; i++) { Vector3 q = k[i]; xs[i] = q.x; zs[i] = q.z; }
            return true;
        }

        // ---- route records (from the DoRoute hooks, on the router's own task) ----
        internal static object Begin(object owner, Sim sim, Route r, bool vehicle)
        {
            if (!On || owner == null || r == null) return null;
            try
            {
                if (!r.PlanResult.Succeeded() && sMarks.Count > 0) PlanFailed(sim, r);
                if (!r.PlanResult.Succeeded()) return null;   // EA's failure path owns it
                Rec c = new Rec(); c.R = r; c.Sim = sim; c.Vehicle = vehicle; c.Household = sim == null || Fog.HouseholdOf(sim);
                Sample(c);
                sRoutes[owner] = c;
                if (c.N > 1 && AroundAtStart(c)) { if (c.Household) sAroundHh++; else sAroundNpc++; Line(c.Household, "p1 routeaware: route of sim 0x" + (sim == null ? 0UL : sim.ObjectId.Value).ToString("X16") + " planned around a marked lot (household=" + (c.Household ? 1 : 0) + ")"); }
                return owner;
            }
            catch (Exception e) { Fault("begin", e); return null; }
        }
        internal static void End(object key) { if (key != null) sRoutes.Remove(key); }

        static void Sample(Rec c)
        {
            float step;
            c.N = c.Sim == null ? 0 : Fog.Samples(c.Sim, c.R, out c.Px, out c.Pz, out step);
        }

        // a plan failed: was it our mark? Then the route ends on the lot or has no other way: ignore the mark for this
        // route, else drop the mark until the lot pages in. Either way the gate then holds the Sim at the edge.
        static void PlanFailed(Sim sim, Route r)
        {
            RoutePlanResult pr = r.PlanResult;
            foreach (object o in LotManager.AllLots)
            {
                Lot lot = o as Lot;
                ulong owner = lot == null ? 0UL : OwnerId(lot.LotId);
                if (owner == 0) continue;
                float[] xs, zs;
                bool ours = pr.mBlockerObjectId == owner || (Rect(lot, out xs, out zs) && LotFootprint.RectDist(xs, zs, pr.mBlockerLocation.x, pr.mBlockerLocation.z) == 0f);
                if (!ours) continue;
                bool hh = sim == null || Fog.HouseholdOf(sim);
                r.AddObjectToIgnoreForRoute(new ObjectGuid(owner));
                r.Replan();
                if (r.PlanResult.Succeeded()) { sIgnored++; Line(hh, "p1 routeaware: plan blocked by the mark of lot 0x" + lot.LotId.ToString("X16") + " (destination); mark ignored for this route, household=" + (hh ? 1 : 0)); return; }
                Unmark(lot.LotId, "a route has no way around it");
                sNeeded[lot.LotId] = true;
                if (hh) sNoWayHh++; else sNoWayNpc++;
                r.Replan();
                Line(hh, "p1 routeaware: lot 0x" + lot.LotId.ToString("X16") + " is the only way for a route (household=" + (hh ? 1 : 0) + "): mark dropped, replan " + (r.PlanResult.Succeeded() ? "ok" : "FAILED"));
                return;
            }
        }

        // the straight line start -> end crosses a marked lot and the planned path does not: EA planned around our mark
        static bool AroundAtStart(Rec c)
        {
            float[] lx = { c.Px[0], c.Px[c.N - 1] }, lz = { c.Pz[0], c.Pz[c.N - 1] };
            float[] sx = new float[64], sz = new float[64];
            for (int i = 0; i < 64; i++) { float t = i / 63f; sx[i] = lx[0] + (lx[1] - lx[0]) * t; sz[i] = lz[0] + (lz[1] - lz[0]) * t; }
            foreach (object o in LotManager.AllLots)
            {
                Lot lot = o as Lot;
                float[] xs, zs;
                if (lot == null || !sMarks.Has(lot.LotId) || !Rect(lot, out xs, out zs)) continue;
                if (RouteAwareCore.Classify(sx, sz, 64, xs, zs, false) == RouteAwareCore.kThrough && RouteAwareCore.Classify(c.Px, c.Pz, c.N, xs, zs, false) == RouteAwareCore.kNone) return true;
            }
            return false;
        }

        // ---- harness (queue atlas-p1-routeaware-1204): Drive(role, kind) ----
        // role "npc" (the nearest Sim outside the active household, not on a vehicle) or "household" (the active Sim);
        // kind "through" (Go Here to the point mirrored across the lot) or "target" (Go Here to the lot's centre), on
        // P1's current lot, else the lot "auto" picks (pinned so "out same" pages it); "cancel" cancels the last driven
        // Sim's queue. Returns what it did. A test entry: it orders Sims like a player's click, nothing else.
        static Sim sDriven;
        const float kNearM = 8f;
        public static Dictionary<string, object> Drive(string role, string kind)
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            if (kind == "cancel") { if (sDriven != null && !sDriven.HasBeenDestroyed) sDriven.InteractionQueue.CancelAllInteractions(); r["cancelled"] = sDriven != null; return r; }
            ulong id = PagedLots.OutLot();
            Lot lot = id != 0 ? PagedLots.Find(id) : PagedLots.AutoLot();
            if (lot == null) throw new InvalidOperationException("routeaware drive: no lot");
            if (id == 0) PagedLots.Pin(lot.LotId);
            Household hh = Household.ActiveHousehold;
            Vector3 c = lot.GetCenterPosition();
            Sim sim = null;
            if (role == "household") sim = Sim.ActiveActor;
            else
            {
                float best = float.MaxValue;
                foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
                {
                    if (s == null || s.HasBeenDestroyed || s.Household == hh || s.LotCurrent == lot || (s.Posture != null && s.Posture.GetType().Name == "SittingInVehicle") || !s.SimDescription.TeenOrAbove) continue;
                    float d = (s.Position - c).LengthSqr();
                    if (d < best) { best = d; sim = s; }
                }
            }
            if (sim == null) throw new InvalidOperationException("routeaware drive: no " + role + " Sim");
            float[] xs, zs; Rect(lot, out xs, out zs);
            float half = 0f;
            for (int i = 0; i < 4; i++) half = Math.Max(half, (float)Math.Sqrt((xs[i] - c.x) * (xs[i] - c.x) + (zs[i] - c.z) * (zs[i] - c.z)));
            Vector3 dir = c - sim.Position; dir.y = 0f;
            float len = (float)Math.Sqrt(dir.x * dir.x + dir.z * dir.z);
            if (len < 1f) dir = Vector3.UnitX; else dir = dir / len;
            // the NPC is placed kNearM outside the lot on its own side first (a far NPC drives, and a car route never
            // crosses the lot): the walk is lot + 2 x kNearM, short of EA's car distance. Household Sims are never moved.
            bool placed = false;
            if (role != "household")
            {
                Vector3 at = c - dir * (half + kNearM);
                at.y = World.GetTerrainHeight(at.x, at.z);
                sim.InteractionQueue.CancelAllInteractions();
                sim.SetPosition(at); sim.SetForward(dir);
                placed = true;
            }
            Vector3 to = c;
            if (kind == "through")
            {
                to = c + dir * (half + kNearM);
                to.y = World.GetTerrainHeight(to.x, to.z);
            }
            Sims3.Gameplay.Interactions.InteractionInstance ii = Terrain.GoHere.GetSingleton(sim, to).CreateInstance(Terrain.Singleton, sim,
                new Sims3.Gameplay.Interactions.InteractionPriority(Sims3.Gameplay.Interactions.InteractionPriorityLevel.UserDirected), false, true);
            Terrain.GoHere gh = ii as Terrain.GoHere;
            if (gh != null) gh.SetDestination(to, false);
            bool queued = sim.InteractionQueue.Add(ii);
            sDriven = sim;
            r["sim"] = sim.FullName; r["household"] = Fog.HouseholdOf(sim); r["lot"] = "0x" + lot.LotId.ToString("X16"); r["queued"] = queued;
            r["x"] = (double)to.x; r["z"] = (double)to.z; r["distM"] = (double)(sim.Position - c).Length(); r["placed"] = placed;
            Say("p1 routeaware drive: " + role + " " + kind + " sim '" + sim.FullName + "' lot 0x" + lot.LotId.ToString("X16") + " queued=" + queued);
            return r;
        }

        static int sNpcLines;
        static void Line(bool household, string s) { if (household || ++sNpcLines <= 100) Say(s); }

        // ---- page-out check (PagedLots.Refusal); commit = Out / Drop: through Sims are planned around the lot ----
        internal static bool sCommit;
        internal static string Check(Lot lot, PagedLots.Scope s)
        {
            if (s.RouteLots.ContainsKey(lot)) return kDefer + "a routing Sim's state names the lot (target)";
            if (!s.RouteComplete && s.Routing.Count > 0) return kDefer + "routing reference walk incomplete (unknown state)";
            float[] xs, zs;
            if (!Rect(lot, out xs, out zs)) return kDefer + "lot corners unknown (unknown state)";
            Dictionary<Sim, bool> recorded = new Dictionary<Sim, bool>();
            List<Rec> recs = new List<Rec>(sRoutes.Values);
            int[] cls = new int[recs.Count + s.Routing.Count];
            bool[] around = new bool[cls.Length];
            int n = 0;
            foreach (Rec c in recs)
            {
                if (c.Sim != null) recorded[c.Sim] = true;
                GameObject dest = c.R.DestObj as GameObject;
                bool destOn = false;
                try { destOn = dest != null && !dest.HasBeenDestroyed && dest.LotCurrent == lot; } catch (Exception) { }
                cls[n] = RouteAwareCore.Classify(c.Px, c.Pz, c.N, xs, zs, destOn);
                around[n] = cls[n] != RouteAwareCore.kThrough || !sCommit || c.Vehicle || Around(c, lot, xs, zs);
                n++;
            }
            foreach (Sim sim in s.Routing) if (!recorded.ContainsKey(sim)) { cls[n] = RouteAwareCore.kUnknown; around[n] = true; n++; }
            bool live = true;
            if (sCommit) for (int i = 0; i < n; i++) if (cls[i] == RouteAwareCore.kThrough) { if (!sMarks.Has(lot.LotId)) Mark(lot); live = sMarks.Has(lot.LotId); break; }
            string why = RouteAwareCore.Decide(cls, around, live);
            if (why != null && sCommit && !Wanted(lot.LotId)) Unmark(lot.LotId, "page-out deferred");
            return why == null ? null : kDefer + why;
        }

        // the goal planned again with the lot marked: a plan that goes around (not through the lot) = a way around exists
        static bool Around(Rec c, Lot lot, float[] xs, float[] zs)
        {
            try
            {
                if (c.Sim == null || c.N == 0) return false;
                if (!sMarks.Has(lot.LotId)) Mark(lot);
                if (!sMarks.Has(lot.LotId)) return false;
                Route p = c.Sim.CreateRoute();
                if (p == null || !p.PlanToPoint(new Vector3(c.Px[c.N - 1], c.Sim.Position.y, c.Pz[c.N - 1])).Succeeded()) return false;
                Rec t = new Rec(); t.Sim = c.Sim; t.R = p; Sample(t);
                return RouteAwareCore.Classify(t.Px, t.Pz, t.N, xs, zs, false) == RouteAwareCore.kNone;
            }
            catch (Exception e) { Fault("around", e); return false; }
        }

        // a deferral: wait (on the probe's task) until `again` gives no deferral; bounded by kMaxDeferMs
        internal delegate string Recheck();
        internal static string Wait(string why, Recheck again)
        {
            while (why != null && why.StartsWith(kDefer))
            {
                int step = sDefer.Step(System.Environment.TickCount, true);
                if (step == RouteAwareCore.kGiveUp) { Say("p1 routeaware: deferral gave up after " + RouteAwareCore.kMaxDeferMs + " ms: " + why); return why.Substring(kDefer.Length) + " (deferred " + RouteAwareCore.kMaxDeferMs + " ms, safety net)"; }
                if (sDefer.Count > 0 && why != sLastWhy) { Say("p1 routeaware: page-out deferred: " + why.Substring(kDefer.Length)); sLastWhy = why; }
                try { Sims3.SimIFace.Simulator.Sleep(100); } catch (Exception) { return why.Substring(kDefer.Length) + " (not in a task: no wait)"; }
                why = again();
            }
            sDefer.Step(System.Environment.TickCount, false);
            sLastWhy = null;
            return why;
        }

        // ---- marks ----
        static void Mark(Lot lot)
        {
            float[] xs, zs, rx, rz;
            if (sSaving || !Rect(lot, out xs, out zs) || !RouteAwareCore.Ring(xs, zs, out rx, out rz) || !sMarks.Add(lot.LotId)) return;
            float y = lot.Corners[0].y;
            Vector3[] ring = new Vector3[4];
            for (int i = 0; i < 4; i++) ring[i] = new Vector3(rx[i], y, rz[i]);
            // the owner: a hidden DynamicSlot on no lot, just outside a corner (EA's DynamicRegionBase pattern; a Lot's id has
            // no footprint component and is refused); bAllowPlacementInWorld: the owner stands in the world, not on a lot
            float[] ox = new float[4], oz = new float[4];
            RouteAwareCore.OwnerCandidates(xs, zs, ox, oz);
            string why = EnsureBracket() ? "no corner of the lot has a point on no lot for the mark's owner" : "no save bracket";
            GameObject slot = null;
            try
            {
                for (int i = 0; i < 4 && slot == null && sBracketOk; i++)
                {
                    Vector3 p = new Vector3(ox[i], World.GetTerrainHeight(ox[i], oz[i]), oz[i]);
                    Lot at = LotManager.GetLotAtPoint(p);
                    if (at != null && !at.IsWorldLot) continue;
                    slot = GlobalFunctions.CreateObjectOutOfWorld("DynamicSlot") as GameObject;
                    if (slot == null) { why = "no DynamicSlot"; break; }
                    slot.SetPosition(p);
                    slot.SetHiddenFlags(HiddenFlags.Model);
                    slot.AddToWorld();
                    if (!Route.AddDiscourageFootprint(slot.ObjectId.Value, ring, true, true)) { slot.Destroy(); slot = null; why = "the route manager refused the footprint"; break; }
                }
            }
            catch (Exception e) { if (slot != null) { try { slot.Destroy(); } catch (Exception) { } slot = null; } why = "threw " + e.GetType().Name; Fault("mark", e); }
            if (slot == null)
            {
                sMarks.Drop(lot.LotId);
                if (++sRefused <= 3) Say("p1 routeaware: mark of lot 0x" + lot.LotId.ToString("X16") + " REFUSED: " + why);
                return;
            }
            sOwners[lot.LotId] = slot;
            sMarked++; sFresh.Add(lot.LotId);
            Say("p1 routeaware: lot 0x" + lot.LotId.ToString("X16") + " marked unroutable (owner 0x" + slot.ObjectId.Value.ToString("X16") + ", marks " + sMarks.Count + ")");
        }
        static void DropOwner(ulong lotId)
        {
            GameObject g;
            if (!sOwners.TryGetValue(lotId, out g)) return;
            sOwners.Remove(lotId);
            if (g == null || g.HasBeenDestroyed) return;
            try { Route.RemoveDiscourageFootprint(g.ObjectId.Value); } catch (Exception e) { Fault("unmark", e); }
            try { g.Destroy(); } catch (Exception e) { Fault("owner destroy", e); }
        }
        static void Unmark(ulong lotId, string why)
        {
            if (!sMarks.Has(lotId)) return;
            sMarks.Drop(lotId);
            DropOwner(lotId);
            sUnmarked++;
            Say("p1 routeaware: lot 0x" + lotId.ToString("X16") + " routable again (" + why + ", marks " + sMarks.Count + ")");
        }

        static void WantSet(Dictionary<ulong, bool> want)
        {
            ulong p = PagedLots.OutLot();
            if (p != 0) want[p] = true;
            if (!AtlasNative.Has(AtlasNative.kBorn)) return; // never call a missing internal call (icall-guard-check)
            int n = Native.BornCount();
            // shortcut: the first kMaxMarks born lots in born's order, not the nearest; upgrade when a world has more pending lots
            for (int i = 0; i < n && want.Count < RouteAwareCore.kMaxMarks; i++) want[Native.BornId(i)] = true;
        }
        static bool Wanted(ulong lotId) { Dictionary<ulong, bool> w = new Dictionary<ulong, bool>(); WantSet(w); return w.ContainsKey(lotId); }

        // ---- every probe-task loop (PollTask), paced to ~0.5 s ----
        internal static void Tick()
        {
            if (++sTicks % 50 != 0) return;
            if (!On) { if (sMarks.Count > 0) ClearAll("switch or gate off"); return; }
            EnsureBracket();
            if (sSaving) return;
            try
            {
                if (!GameStates.IsLiveState || GameStates.IsTravelling) return;
                List<object> gone = new List<object>();   // records of Sims reset or destroyed mid-route (End never ran)
                foreach (KeyValuePair<object, Rec> e in sRoutes) if (e.Value.Sim != null && e.Value.Sim.HasBeenDestroyed) gone.Add(e.Key);
                foreach (object k in gone) sRoutes.Remove(k);
                Dictionary<ulong, bool> want = new Dictionary<ulong, bool>();
                WantSet(want);
                List<ulong> stale = new List<ulong>();
                foreach (ulong l in sNeeded.Keys) if (!want.ContainsKey(l)) stale.Add(l);
                foreach (ulong l in stale) sNeeded.Remove(l);
                // unwanted marks go, wanted ones come (Plan decides, Mark / Unmark tell the route manager)
                List<ulong> add = new List<ulong>(), drop = new List<ulong>();
                sMarks.Plan(want.Keys, sNeeded.Keys, add, drop);
                foreach (ulong l in drop) Unmark(l, want.ContainsKey(l) ? "a route needs it" : "paged in or no longer pending");
                foreach (ulong l in add) { Lot lot = PagedLots.Find(l); if (lot != null) Mark(lot); }
                Replans();
                PriorityIn();
            }
            catch (Exception e) { Fault("tick", e); }
        }

        // running routes through a freshly marked lot: EA's own mid-route push, then DoRoute replans (r.Replan())
        static void Replans()
        {
            foreach (Rec c in sRoutes.Values)
            {
                if (c.Vehicle || c.Sim == null) continue;
                if (c.Pushed && !c.Checked) { c.Checked = true; Sample(c); if (Through(c)) { sStillThrough++; Line(c.Household, "p1 routeaware: sim 0x" + c.Sim.ObjectId.Value.ToString("X16") + " still routes through a marked lot after its replan"); } continue; }
                if (c.Pushed || sFresh.Count == 0 || !Through(c)) continue;
                if (!c.Sim.SimRoutingComponent.RequestMidRoutePush(null, 0f, 0.5f)) continue;   // push immune now: next tick
                c.Pushed = true;
                if (c.Household) sPushHh++; else sPushNpc++;
                Line(c.Household, "p1 routeaware: sim 0x" + c.Sim.ObjectId.Value.ToString("X16") + " replans around a marked lot (household=" + (c.Household ? 1 : 0) + ")");
            }
            sFresh.Clear();
        }
        static bool Through(Rec c)
        {
            foreach (object o in LotManager.AllLots)
            {
                Lot lot = o as Lot;
                float[] xs, zs;
                if (lot != null && sMarks.Has(lot.LotId) && Rect(lot, out xs, out zs) && RouteAwareCore.Classify(c.Px, c.Pz, c.N, xs, zs, false) == RouteAwareCore.kThrough) return true;
            }
            return false;
        }

        // P1's dropped lot that a held Sim waits for, or that a recorded route ends on: page it in now (born lots: Fog.QueueJump)
        static void PriorityIn()
        {
            ulong d = PagedLots.DroppedLot();
            if (d == 0 || unchecked(System.Environment.TickCount - sLastIn) < 2000) return;
            Lot lot = PagedLots.Find(d);
            float[] xs, zs;
            bool want = Fog.Waited(d);
            if (!want && lot != null && Rect(lot, out xs, out zs))
                foreach (Rec c in sRoutes.Values) if (RouteAwareCore.Classify(c.Px, c.Pz, c.N, xs, zs, false) == RouteAwareCore.kTarget) { want = true; break; }
            if (!want) return;
            sLastIn = System.Environment.TickCount;
            string r = PagedLots.PriorityIn();
            if (r != null) { sPriorityIn++; Say("p1 routeaware: priority page-in of lot 0x" + d.ToString("X16") + " (a Sim waits for it): " + r); }
        }

        static void ClearAll(string why)
        {
            List<ulong> all = new List<ulong>();
            sMarks.Clear(all);
            foreach (ulong l in all) { DropOwner(l); sUnmarked++; }
            foreach (ulong l in new List<ulong>(sOwners.Keys)) DropOwner(l);   // none expected: an owner always has a mark
            if (all.Count > 0) Say("p1 routeaware: " + all.Count + " marks dropped (" + why + ")");
        }

        // the owners are world objects: every save drops them first (nothing of ours in the save); Tick marks again after
        static bool EnsureBracket()
        {
            if (sBracket) return sBracketOk;
            sBracket = true;
            string why = SaveBracket.Register("routeaware", 12, delegate(string kind, bool travelling) { sSaving = true; ClearAll("save " + kind); return null; },
                delegate(object token, string kind, uint result) { sSaving = false; });
            sBracketOk = why == null;
            if (why != null) Say("p1 routeaware: save bracket failed: " + why + " (no marks: their owners would reach the save)");
            return sBracketOk;
        }

        internal static void WorldQuit()
        {
            ClearAll("world quit");
            if (sMarked + sDefer.Count + sAroundNpc + sAroundHh > 0)
                Say("p1 routeaware quit: marked " + sMarked + ", unmarked " + sUnmarked + ", replans npc " + sPushNpc + " household " + sPushHh + ", still through " + sStillThrough
                    + ", planned around npc " + sAroundNpc + " household " + sAroundHh + ", ignored for destination " + sIgnored + ", no way around npc " + sNoWayNpc + " household " + sNoWayHh + ", deferrals " + sDefer.Count + " (" + sDefer.TotalMs + " ms, max " + sDefer.MaxMs
                    + " ms, gave up " + sDefer.GiveUps + "), priority page-ins " + sPriorityIn);
            sRoutes.Clear(); sNeeded.Clear(); sFresh.Clear(); sDefer.Reset(); sNpcLines = 0; sDriven = null;
        }

        // harness: counters (queue read-back)
        public static Dictionary<string, object> Status()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["build"] = kBuild; r["on"] = On; r["marks"] = sMarks.Count; r["marked"] = sMarked; r["unmarked"] = sUnmarked; r["routes"] = sRoutes.Count;
            r["replansNpc"] = sPushNpc; r["replansHousehold"] = sPushHh; r["stillThrough"] = sStillThrough; r["ignored"] = sIgnored;
            r["noWayNpc"] = sNoWayNpc; r["noWayHousehold"] = sNoWayHh; r["deferrals"] = sDefer.Count; r["deferMs"] = sDefer.TotalMs; r["deferMaxMs"] = sDefer.MaxMs;
            r["deferGiveUps"] = sDefer.GiveUps; r["priorityIn"] = sPriorityIn; r["aroundNpc"] = sAroundNpc; r["aroundHousehold"] = sAroundHh; r["needed"] = sNeeded.Count; r["faults"] = sFaults; r["refused"] = sRefused; r["owners"] = sOwners.Count;
            return r;
        }
    }
}
