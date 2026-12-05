// Long routes, script half of the LR-5 guard's NPC set (docs/046 §4.9, G-654; native half native/atlas/longroute.cpp).
// Only with [LongRoute] Guard=1 (atlas.asi registers internal-call group 13 then): every instantiated Sim that is not of
// household scope (Rebase.HouseholdScope: household, selected and unknown-scope Sims count as household) goes into the
// set by its ObjectGuid; the guard refuses a plan with only far goals for those followers alone. Pushed on every tick
// whose selected Sim, active household or household size changed, and at least every 500 ms of real time while the sim
// runs; the native half ignores a set older than 2 s (a paused or stopped script half: every follower passes).
// Household rule, exact on EA's evented paths (round 3): Household.HouseholdSimsChanged kSimAdded on the active household,
// kEventSimSelected and kHouseholdSelected each name the joined Sims to the native household delta (HhJoin: they pass for
// 2 s whatever a push says) and push at once, synchronously in EA's call, before EA's code returns to any route plan.
// EA's silent adds into the active household (AddSilent/AddTemporary: GameStates travel fix-up during load, the moving
// dialog) are caught by the per-tick signature (NumMembers) [inferred: neither runs while Sims route].
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.EventSystem;
using Sims3.Gameplay.Interfaces;
using Sims3.SimIFace;

namespace Atlas
{
    public static class LongRouteNative
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int GuardOn();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int NpcSet(ulong[] ids, int n);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int HhJoin(ulong id);
        // MW-10 at the guard: n multi-window slots as x0, z0, x1, z1 (EA metres, half open); n < 2 empties. -> n, -1 refused
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int SlotsSet(float[] r, int n);
        // LR-6a ([LongRoute] Legs=1, docs/046 §4.10), read-only: 1 when on
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LegsOn();
        // the host's corridor: q = start x, z, goal x, z in world metres; hops = the cost, then x, z per hop (1 + 2 * cap
        // floats); mode 0 walk, 1 car. >= 0: found code | hops << 8; -1 arguments, -2 off or no host, -3 the call failed
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Route(int mode, float[] q, float[] hops, int cap);
        // the host's tile store: state | tiles << 8 (state 0 none, 1 loading, 2 ready, 3 bad); -2, -3 as above
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Store();
        // asks the host to read <page root>lr\store\<name>.lrts: 1 asked, 0 no such file, -1 name, -2, -3 as above
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StoreLoad(string name);
        // LR-6b ([LongRoute] Drive=1, needs Legs=1, docs/046 §4.11): 1 when explicit trips may queue EA's go-here per leg
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int DriveOn();
    }

    // LR-6a (docs/046 §4.10): the corridor of a far goal and the leg LongRouteCore picks for the window as it is now.
    // Harness calls only. Read-only: no Sim is read, planned, moved or refused here; the leg driver (LR-6) is not built.
    public static class LongRouteLegs
    {
        public const int kWalk = 0;
        static readonly float[] sQ = new float[4], sOut = new float[1 + 2 * LongRouteCore.kMaxHops];

        // every caller asks Has(kLongRoute) first: a missing internal call is never called (AtlasNative.cs, icall-guard-check)
        static bool On() { return LongRouteNative.LegsOn() == 1; }

        // the offline store of this world set (tools/lr-cut.ts tiles.lrts, copied to <page root>lr\store\<name>.lrts)
        public static int Load(string name)
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute) || !On()) return -2;
            int rc = LongRouteNative.StoreLoad(name ?? "");
            AtlasNative.Say("atlas:longroute legs store load " + (name ?? "") + " rc=" + rc);
            return rc;
        }

        public static int Store()
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute) || !On()) return -2;
            int rc = LongRouteNative.Store();
            AtlasNative.Say("atlas:longroute legs store " + (rc < 0 ? "rc=" + rc : "state=" + (rc & 0xFF) + " tiles=" + (rc >> 8)));
            return rc;
        }

        // the window: its size is the terrain extents, its origin the slide's shift, both read now. window = world + shift
        // (rebase-p3.inl), so the window's (0, 0) is world -shift [inferred: the probe job checks a known spot]
        static void Window(out float ox, out float oz, out float w, out float h)
        {
            ox = 0f; oz = 0f; w = 0f; h = 0f;
            try { Rect e = World.GetTerrainExtents(); w = e.Width; h = e.Height; } catch (Exception) { }
            if (AtlasNative.Has(AtlasNative.kRebase)) { ox = -RebaseNative.Window(4); oz = -RebaseNative.Window(5); }
        }
        // MW-2: the window a place (window metres) stands in: the cells and the frame of its own slot once slots stand
        // apart (Rebase.SlotWindow), else the whole window above
        static void Window(float px, float pz, out float ox, out float oz, out float w, out float h)
        {
            if (!Rebase.SlotWindow(px, pz, out ox, out oz, out w, out h)) Window(out ox, out oz, out w, out h);
        }

        // ---- LR-6b: explicit trips ([LongRoute] Drive=1, docs/046 §4.11) ----
        // A trip is asked for by a harness call (Go); EA's own route requests are not hooked. Each leg is EA's go-here
        // interaction to a corridor point inside the window, queued user-directed like a player's click, so the player
        // can cancel it and EA's route failure shows as EA shows it. The rule is LongRouteDriveCore.Next: no teleport,
        // no retry. Household-scope Sims only (household, selected, unknown scope); an NPC's far trip belongs to the
        // far-Sim hand-off (docs/046 §3.3, LR-7) and is refused here. No Sim is ever selected.
        sealed class Rec { public Sim S; public LongRouteDriveCore.Trip T; public Sims3.Gameplay.Interactions.InteractionInstance Leg; }
        static readonly Dictionary<ulong, Rec> sTrips = new Dictionary<ulong, Rec>();
        static LongRouteDriveTask sTask;
        static bool sQuitHooked;
        static int cTrips, cArrived, cEnded, cPushes;
        public const int kTickMs = 500;   // real ms between two looks at the trips (one corridor call per waiting trip)
        public static int Trips { get { return sTrips.Count; } }

        // start (or replace) the walk of one Sim to a goal in world metres: "started", or why not
        public static string Go(Sim sim, float gx, float gz)
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute) || LongRouteNative.DriveOn() != 1) return "off";
            if (sim == null || sim.HasBeenDestroyed || sim.InteractionQueue == null) return "no-sim";
            if (!Rebase.HouseholdScope(sim)) return "npc";
            ulong id = sim.ObjectId.Value;
            Rec r = new Rec(); r.S = sim; r.T = new LongRouteDriveCore.Trip(); r.T.GoalX = gx; r.T.GoalZ = gz;
            sTrips[id] = r; cTrips++;   // a new order replaces the Sim's trip; a go-here already queued stays EA's and the player's
            AtlasNative.Say("atlas:longroute drive start sim=0x" + id.ToString("X16") + " goal=" + (int)gx + "," + (int)gz);
            if (!sQuitHooked) { sQuitHooked = true; World.OnWorldQuitEventHandler += delegate { DriveQuit(); }; }
            if (sTask == null) { sTask = new LongRouteDriveTask(); Simulator.AddObject(sTask); }
            return "started";
        }

        // the selected Sim as the player left it (read, never set)
        public static string GoSelected(float gx, float gz) { return Go(PlumbBob.SelectedActor, gx, gz); }

        // ---- LR-6 auto-start ([LongRoute] Drive=1, docs/046 §4.12) ----
        // EA's own plan entry: ScriptCore's Route.Plan, PlanFromPoint, Replan and ReplanFromPoint, the four callers of the
        // native planner, call the static delegate Route.AboutToPlanCallback(route, kind, point) first [verified, decompile; EA's bunk bed
        // joins the same delegate]. No method is swapped. A household-scope Sim's request for a point outside the window
        // opens a trip (Go); EA's plan then runs unchanged. An NPC's far request is counted and left to EA (and to the
        // LR-5 guard). The rule is LongRouteAutoCore.Decide. Cars and boats are not Sims: untouched (walk only).
        // shortcut: the request that opened the trip still fails in EA's way and is not resumed at the goal, and a
        // caller that asks again after its trip ended opens a new one; the leg loop inside DoRoute (docs/046 §3.2)
        // replaces this when it is built.
        static bool sAuto;
        static int cAutoFar, cAutoStart, cAutoSame, cAutoNpc, cAutoRefused, cAutoFault;

        internal static void AutoArm()
        {
            if (sAuto || !AtlasNative.Has(AtlasNative.kLongRoute)) return;   // never call a missing internal call
            try { if (LongRouteNative.DriveOn() != 1) return; } catch (Exception) { return; }
            Route.AboutToPlanCallback = (Route.AboutToPlanDelegate)Delegate.Combine(Route.AboutToPlanCallback, new Route.AboutToPlanDelegate(OnAboutToPlan));
            sAuto = true;
            if (!sQuitHooked) { sQuitHooked = true; World.OnWorldQuitEventHandler += delegate { DriveQuit(); }; }
            AtlasNative.Say("atlas:longroute auto on: EA's plan entry (Route.AboutToPlanCallback), household scope only");
        }

        static void OnAboutToPlan(Route r, string kind, Vector3 pt)
        {
            try
            {
                if (r == null) return;
                Rect e = World.GetTerrainExtents();
                if (!LongRouteAutoCore.Far(pt.x, pt.z, e.Width, e.Height)) return;   // every ordinary plan ends here
                cAutoFar++;
                IScriptProxy p = r.Follower;
                Sim s = p == null ? null : p.Target as Sim;
                bool walker = s != null && !s.HasBeenDestroyed;
                float ox, oz, w, h;
                Window(pt.x, pt.z, out ox, out oz, out w, out h);
                float gx = pt.x + ox, gz = pt.z + oz;
                Rec open = null;
                if (walker) sTrips.TryGetValue(s.ObjectId.Value, out open);
                int d = LongRouteAutoCore.Decide(true, walker, walker && Rebase.HouseholdScope(s), open != null, open == null ? 0f : open.T.GoalX, open == null ? 0f : open.T.GoalZ, gx, gz);
                if (d == LongRouteAutoCore.kNpc) cAutoNpc++;
                else if (d == LongRouteAutoCore.kSame) cAutoSame++;
                if (d != LongRouteAutoCore.kStart) return;
                string rc = Go(s, gx, gz);
                if (rc == "started") cAutoStart++;
                else if (cAutoRefused++ >= 8) return;   // the first refusals are logged, the rest counted
                AtlasNative.Say("atlas:longroute auto sim=0x" + s.ObjectId.Value.ToString("X16") + " kind=" + kind + " goal=" + (int)gx + "," + (int)gz + " rc=" + rc);
            }
            catch (Exception) { cAutoFault++; }   // never into EA's plan
        }

        static void DriveQuit()
        {
            if (cAutoFar > 0) AtlasNative.Say("atlas:longroute auto quit: far " + cAutoFar + ", started " + cAutoStart + ", same " + cAutoSame + ", npc " + cAutoNpc + ", refused " + cAutoRefused + ", faults " + cAutoFault);
            if (cTrips > 0) AtlasNative.Say("atlas:longroute drive quit: trips " + cTrips + ", arrived " + cArrived + ", ended " + cEnded + ", pushes " + cPushes + ", open " + sTrips.Count);
            sTrips.Clear();
            if (sTask != null) sTask.Running = false;
            sTask = null;
        }

        internal static void TaskDone(LongRouteDriveTask t) { if (sTask == t) sTask = null; }

        internal static void DriveTick()
        {
            if (sTrips.Count == 0) return;
            if (!AtlasNative.Has(AtlasNative.kLongRoute)) { sTrips.Clear(); return; }  // never call a missing internal call
            float ox, oz, w, h;
            Window(out ox, out oz, out w, out h);
            foreach (ulong id in new List<ulong>(sTrips.Keys))
            {
                Rec r = sTrips[id];
                string end = null;
                try
                {
                    if (r.S == null || r.S.HasBeenDestroyed || r.S.InteractionQueue == null) end = "sim-gone";
                    else if (!Rebase.HouseholdScope(r.S)) end = "scope-changed";
                    else
                    {
                        bool queued = r.Leg != null && r.S.InteractionQueue.HasInteraction(r.Leg);
                        Vector3 p = r.S.Position;
                        Window(p.x, p.z, out ox, out oz, out w, out h);   // MW-2: the Sim's own slot
                        float sx = p.x + ox, sz = p.z + oz;
                        int rc = -9, count = 0;
                        float[] hops = null;
                        if (!(r.T.InFlight && queued))
                        {
                            sQ[0] = sx; sQ[1] = sz; sQ[2] = r.T.GoalX; sQ[3] = r.T.GoalZ;
                            rc = LongRouteNative.Route(kWalk, sQ, sOut, LongRouteCore.kMaxHops);
                            if (rc >= 0) { count = rc >> 8; hops = new float[2 * count]; Array.Copy(sOut, 1, hops, 0, 2 * count); }
                        }
                        LongRouteDriveCore.Step st = LongRouteDriveCore.Next(r.T, queued, sx, sz, rc, hops, count, ox, oz, w, h, (long)(uint)System.Environment.TickCount);
                        if (st.Act == LongRouteDriveCore.kPush) { if (!PushLeg(r, id, st.X, st.Z, st.Final)) end = "push-refused"; }
                        else if (st.Act == LongRouteDriveCore.kEnd) end = st.Why;
                    }
                }
                catch (Exception e) { end = "fault-" + e.GetType().Name; }
                if (end == null) continue;
                sTrips.Remove(id); cEnded++;
                if (end == "arrived") cArrived++;
                AtlasNative.Say("atlas:longroute drive end sim=0x" + id.ToString("X16") + " why=" + end + " legs=" + r.T.Legs);
            }
        }

        // EA's go-here to a point in the window frame, as a player's click (RouteAware.cs uses the same calls)
        static bool PushLeg(Rec r, ulong id, float x, float z, bool final)
        {
            Vector3 to = new Vector3(x, 0f, z);
            to.y = World.GetTerrainHeight(to.x, to.z);
            Sims3.Gameplay.Interactions.InteractionInstance ii = Terrain.GoHere.GetSingleton(r.S, to).CreateInstance(Terrain.Singleton, r.S,
                new Sims3.Gameplay.Interactions.InteractionPriority(Sims3.Gameplay.Interactions.InteractionPriorityLevel.UserDirected), false, true);
            Terrain.GoHere gh = ii as Terrain.GoHere;
            if (gh != null) gh.SetDestination(to, false);
            r.Leg = ii;
            bool ok = r.S.InteractionQueue.Add(ii);
            cPushes++;
            AtlasNative.Say("atlas:longroute drive push sim=0x" + id.ToString("X16") + " n=" + r.T.Legs + " " + (final ? "final" : "leg") + " at=" + (int)x + "," + (int)z + " queued=" + ok);
            return ok;
        }

        // the walk corridor from (sx, sz) to (gx, gz), world metres, and the leg for the window now. Returns the leg kind
        // (LongRouteCore.kKinds) or the refusal.
        public static string Probe(float sx, float sz, float gx, float gz)
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute) || !On()) return "off";
            sQ[0] = sx; sQ[1] = sz; sQ[2] = gx; sQ[3] = gz;
            int rc = LongRouteNative.Route(kWalk, sQ, sOut, LongRouteCore.kMaxHops);
            if (rc < 0) { AtlasNative.Say("atlas:longroute legs probe refused rc=" + rc); return "rc" + rc; }
            int found = rc & 0xFF, count = rc >> 8;
            float ox, oz, w, h;
            Window(out ox, out oz, out w, out h);
            float[] hops = new float[2 * count];
            Array.Copy(sOut, 1, hops, 0, 2 * count);
            LongRouteCore.Leg leg = LongRouteCore.Pick(hops, count, sx, sz, gx, gz, ox, oz, w, h);
            AtlasNative.Say("atlas:longroute legs probe found=" + found + " hops=" + count + " cost=" + (long)sOut[0] + " window=" + (int)ox + "," + (int)oz + " " + (int)w + "x" + (int)h
                + " leg=" + LongRouteCore.kKinds[leg.Kind] + " hop=" + leg.Hop + " at=" + (int)leg.X + "," + (int)leg.Z
                + (count > 0 ? " first=" + (int)hops[0] + "," + (int)hops[1] + " last=" + (int)hops[2 * count - 2] + "," + (int)hops[2 * count - 1] : ""));
            return LongRouteCore.kKinds[leg.Kind];
        }
    }

    // LR-6b: looks at the open trips every LongRouteLegs.kTickMs; lives only while a trip is open
    public class LongRouteDriveTask : Task
    {
        public bool Running = true;

        public override void Simulate()
        {
            int last = System.Environment.TickCount - LongRouteLegs.kTickMs;
            while (Running && LongRouteLegs.Trips > 0)
            {
                int now = System.Environment.TickCount;
                if (now - last >= LongRouteLegs.kTickMs) { last = now; LongRouteLegs.DriveTick(); }
                Simulator.Sleep(1);
            }
            LongRouteLegs.TaskDone(this);
            Simulator.DestroyObject(ObjectId);
        }
    }

    public class LongRouteTask : Task
    {
        const int kPushMs = 500;
        static LongRouteTask sInstance;
        bool mRunning = true;
        public static bool Running { get { return sInstance != null; } }  // the fallback start asks (docs/052 §4.1)
        ulong mSig;
        int mPushedAt, mFaults;
        ulong[] mIds = new ulong[64];

        public static void Start()
        {
            Halt();
            if (!AtlasNative.Decided("longroute", AtlasNative.kLongRoute, Start)) return;  // not known yet (docs/031 §16.2): retried
            if (!AtlasNative.Has(AtlasNative.kLongRoute)) return;  // never call a missing internal call (AtlasNative.cs)
            LongRouteLegs.AutoArm();   // LR-6 auto-start: its own switch (Drive), whatever Guard says
            try { if (LongRouteNative.GuardOn() != 1) return; } catch (Exception) { return; }
            sInstance = new LongRouteTask();
            Simulator.AddObject(sInstance);
            try
            {
                sSel = EventTracker.AddListener(EventTypeId.kEventSimSelected, OnSelected);
                sHhSel = EventTracker.AddListener(EventTypeId.kHouseholdSelected, OnHouseholdSelected);
                Bind(Household.ActiveHousehold);
            }
            catch (Exception) { }  // the per-tick push still runs
        }

        static EventListener sSel, sHhSel;
        static Household sBound;

        static void Bind(Household h)
        {
            if (sBound == h) return;
            if (sBound != null) sBound.HouseholdSimsChanged -= OnMembers;
            sBound = h;
            if (h != null) h.HouseholdSimsChanged += OnMembers;
        }

        static void Join(Sim s)
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute)) return; // never call a missing internal call (icall-guard-check)
            if (s != null) LongRouteNative.HhJoin(s.ObjectId.Value);
        }

        static void JoinAll(Household h)
        {
            if (h == null) return;
            foreach (Sim s in h.AllActors) Join(s);
        }

        // EA's events, in EA's call: name the joined Sims, then push (a push built before ActiveHousehold settles is
        // covered by the delta)
        static void OnMembers(HouseholdEvent ev, IActor member, Household oldHousehold)
        {
            try { if (ev == HouseholdEvent.kSimAdded) Join(member as Sim); PushNow(); } catch (Exception) { }
        }

        static ListenerAction OnSelected(Event e)
        {
            try
            {
                Sim s = e.Actor as Sim;
                Join(s);
                if (s != null) { JoinAll(s.Household); Bind(s.Household); }
                PushNow();
            }
            catch (Exception) { }
            return ListenerAction.Keep;
        }

        static ListenerAction OnHouseholdSelected(Event e)
        {
            try
            {
                HouseholdUpdateEvent hu = e as HouseholdUpdateEvent;
                if (hu != null) { JoinAll(hu.Household); Bind(hu.Household); }
                PushNow();
            }
            catch (Exception) { }
            return ListenerAction.Keep;
        }

        static void PushNow()
        {
            LongRouteTask t = sInstance;
            if (t != null && t.mRunning) { t.Push(); t.mSig = Signature(); t.mPushedAt = System.Environment.TickCount; }
        }

        public static void Halt()
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute)) return; // never call a missing internal call (icall-guard-check)
            if (sInstance == null) return;
            sInstance.mRunning = false;
            sInstance = null;
            try
            {
                if (sSel != null) EventTracker.RemoveListener(sSel);
                if (sHhSel != null) EventTracker.RemoveListener(sHhSel);
                Bind(null);
            }
            catch (Exception) { }
            sSel = sHhSel = null;
            try { LongRouteNative.NpcSet(new ulong[0], 0); } catch (Exception) { }  // world quit clears it natively too
        }

        // selected Sim, active household and its size: any change pushes at once
        static ulong Signature()
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute)) return 0; // never call a missing internal call (icall-guard-check)
            Household h = Household.ActiveHousehold;
            Sim sel = PlumbBob.SelectedActor;
            ulong s = h != null ? h.HouseholdId * 31 + (ulong)h.NumMembers : 1;
            return s * 1000003 + (sel != null ? sel.ObjectId.Value : 7);
        }

        void Push()
        {
            int n = 0;
            foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (Rebase.HouseholdScope(s)) continue;
                if (n == mIds.Length) Array.Resize(ref mIds, n * 2);
                mIds[n++] = s.ObjectId.Value;
            }
            LongRouteNative.NpcSet(mIds, n);
        }

        public override void Simulate()
        {
            while (mRunning)
            {
                try
                {
                    ulong sig = Signature();
                    int now = System.Environment.TickCount;
                    if (sig != mSig || now - mPushedAt >= kPushMs) { Push(); mSig = sig; mPushedAt = now; }
                }
                catch (Exception)
                {
                    if (++mFaults > 10) { mRunning = false; break; }  // the native set goes stale in 2 s: every follower passes
                }
                Simulator.Sleep(1);
            }
            Simulator.DestroyObject(ObjectId);
        }
    }
}
