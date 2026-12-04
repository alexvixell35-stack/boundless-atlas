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
        // LR-6a ([LongRoute] Legs=1, docs/046 §4.10), read-only: 1 when on
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LegsOn();
        // the host's corridor: q = start x, z, goal x, z in world metres; hops = the cost, then x, z per hop (1 + 2 * cap
        // floats); mode 0 walk, 1 car. >= 0: found code | hops << 8; -1 arguments, -2 off or no host, -3 the call failed
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Route(int mode, float[] q, float[] hops, int cap);
        // the host's tile store: state | tiles << 8 (state 0 none, 1 loading, 2 ready, 3 bad); -2, -3 as above
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Store();
        // asks the host to read <page root>lr\store\<name>.lrts: 1 asked, 0 no such file, -1 name, -2, -3 as above
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int StoreLoad(string name);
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

        // the walk corridor from (sx, sz) to (gx, gz), world metres, and the leg for the window now. Returns the leg kind
        // (LongRouteCore.kKinds) or the refusal.
        public static string Probe(float sx, float sz, float gx, float gz)
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute) || !On()) return "off";
            sQ[0] = sx; sQ[1] = sz; sQ[2] = gx; sQ[3] = gz;
            int rc = LongRouteNative.Route(kWalk, sQ, sOut, LongRouteCore.kMaxHops);
            if (rc < 0) { AtlasNative.Say("atlas:longroute legs probe refused rc=" + rc); return "rc" + rc; }
            int found = rc & 0xFF, count = rc >> 8;
            // the window: its size is the terrain extents, its origin the slide's shift, both read now. window = world +
            // shift (rebase-p3.inl), so the window's (0, 0) is world -shift [inferred: the probe job checks a known spot]
            float ox = 0f, oz = 0f, w = 0f, h = 0f;
            try { Rect e = World.GetTerrainExtents(); w = e.Width; h = e.Height; } catch (Exception) { }
            if (AtlasNative.Has(AtlasNative.kRebase)) { ox = -RebaseNative.Window(4); oz = -RebaseNative.Window(5); }
            float[] hops = new float[2 * count];
            Array.Copy(sOut, 1, hops, 0, 2 * count);
            LongRouteCore.Leg leg = LongRouteCore.Pick(hops, count, sx, sz, gx, gz, ox, oz, w, h);
            AtlasNative.Say("atlas:longroute legs probe found=" + found + " hops=" + count + " cost=" + (long)sOut[0] + " window=" + (int)ox + "," + (int)oz + " " + (int)w + "x" + (int)h
                + " leg=" + LongRouteCore.kKinds[leg.Kind] + " hop=" + leg.Hop + " at=" + (int)leg.X + "," + (int)leg.Z
                + (count > 0 ? " first=" + (int)hops[0] + "," + (int)hops[1] + " last=" + (int)hops[2 * count - 2] + "," + (int)hops[2 * count - 1] : ""));
            return LongRouteCore.kKinds[leg.Kind];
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
