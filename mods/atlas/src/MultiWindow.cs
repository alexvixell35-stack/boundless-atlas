// Multi-window tracker log, script half (docs/049 MW-1 + MW-3, docs/069; native half native/atlas/multiwindow.cpp,
// pure parts MwTrackCore.cs and MwSlotsCore.cs). Only with [MultiWindow] Track=1 (default 0). Every 2 s of real time in
// live, unpaused play (not CAS, build or a running slide) it reads the positions of household-scope Sims
// (Scope.HouseholdExempt: the active household with pets, babies and toddlers, the selected Sim and every Sim of unknown
// scope), groups them into locations and pockets, picks tiers (free memory, or [MultiWindow] TestTier on an Atlas
// generated test world), plans the slots, and logs a line when the result changes.
// Household rule: logging only. Nothing here moves, changes or waits for a Sim, a lot or a route; the single-window
// behaviour is unchanged. [Experimental] HouseholdToo has no effect.
// Leaks: the tracker and the slot map are dropped at world quit (Halt), with the counters in the quit line.
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;

namespace Atlas
{
    // internal calls of native/atlas/multiwindow.cpp (group 15); never called before AtlasNative.Has(kMultiWindow)
    public static class MultiWindowNative
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Switch(string name);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string line);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FreeMB();
    }

    public class MultiWindowTask : Task
    {
        const int kEveryMs = 2000, kMinGapMs = 10000, kMaxLines = 300;
        static MultiWindowTask sInstance;
        public static bool Running { get { return sInstance != null; } }
        bool mRunning = true;
        int mForced, mLast, mLastLine = -kMinGapMs, mLines, mFaults, mUpdates, mChanges, mSwitchPlans, mMergePlans, mUnplaced;
        string mKey = "";
        readonly MwTrackCore.Tracker mTrack = new MwTrackCore.Tracker();
        Dictionary<int, MwSlotsCore.Slot> mSlots = new Dictionary<int, MwSlotsCore.Slot>();
        MwTrackCore.SimPos[] mBuf = new MwTrackCore.SimPos[16];

        static void Say(string line)
        {
            if (!AtlasNative.Has(AtlasNative.kMultiWindow)) return; // never call a missing internal call (icall-guard-check)
            try { MultiWindowNative.Log(line); } catch (Exception) { }
        }

        public static void Start()
        {
            Halt();
            if (!AtlasNative.Decided("multiwindow", AtlasNative.kMultiWindow, Start)) return;  // not known yet: retried
            if (!AtlasNative.Has(AtlasNative.kMultiWindow)) return;  // never call a missing internal call (AtlasNative.cs)
            int asked;
            bool release;
            try { if (MultiWindowNative.Switch("Track") != 1) return; asked = MultiWindowNative.Switch("TestTier"); release = MultiWindowNative.Switch("Release") == 1; }
            catch (Exception) { return; }
            string world = "", why;
            try { world = World.GetWorldFileName() ?? ""; } catch (Exception) { }
            MultiWindowTask t = new MultiWindowTask();
            t.mForced = MwTrackCore.TestTier(asked, world, release, out why);
            sInstance = t;
            Simulator.AddObject(t);
            Say("atlas:mw on track " + MwTrackCore.kVersion + " slots " + MwSlotsCore.kVersion + " world '" + world + "' TestTier=" + asked
                + (why != null ? " REFUSED (" + why + ")" : t.mForced > 0 ? " (honoured: every location " + t.mForced + " m)" : "") + "; logging only");
        }

        public static void Halt()
        {
            MultiWindowTask t = sInstance;
            if (t == null) return;
            sInstance = null;
            t.mRunning = false;
            Say("atlas:mw quit updates=" + t.mUpdates + " changes=" + t.mChanges + " splits=" + t.mTrack.Splits + " merges=" + t.mTrack.Merges + " tierSteps=" + t.mTrack.TierSteps
                + " mergePlans=" + t.mMergePlans + " worldSwitchPlans=" + t.mSwitchPlans + " unplaced=" + t.mUnplaced + " faults=" + t.mFaults + " slots=" + t.mSlots.Count);
            t.mTrack.Clear();
            t.mSlots.Clear();
        }

        static bool Allowed()
        {
            try
            {
                return GameStates.IsLiveState && !GameStates.IsCasState && !GameStates.IsBuildBuyLikeState && !Rebase.Busy
                    && Sims3.Gameplay.Gameflow.CurrentGameSpeed != Sims3.SimIFace.Gameflow.GameSpeed.Pause;
            }
            catch (Exception) { return false; }
        }

        void Sample()
        {
            if (!AtlasNative.Has(AtlasNative.kMultiWindow)) return; // never call a missing internal call (icall-guard-check)
            int n = 0;
            Sim sel = PlumbBob.SelectedActor;
            foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (!Scope.HouseholdExempt(s)) continue;   // household scope only; unknown scope counts as household
                if (s == null || s.HasBeenDestroyed || !s.InWorld) { mUnplaced++; continue; }   // no position to read
                Vector3 p = s.Position;
                bool hole = s.SimInRabbitHolePosture;
                Lot lot = hole ? s.LotCurrent : null;
                if (n == mBuf.Length) Array.Resize(ref mBuf, n * 2);
                mBuf[n++] = new MwTrackCore.SimPos { Id = s.ObjectId.Value, X = p.x, Z = p.z, Selected = s == sel, InHole = hole, HoleLot = lot != null ? lot.LotId : 0 };
            }
            Household h = Household.ActiveHousehold;
            Lot home = h != null ? h.LotHome : null;
            Vector3 hp = home != null ? home.GetCenterPosition() : Vector3.Zero;
            double now = SimClock.CurrentTicks / (double)SimClock.ConvertToTicks(1f, TimeUnit.Minutes);
            int free = MultiWindowNative.FreeMB();
            mTrack.Update(mBuf, n, now, free, mForced, home != null ? home.LotId : 0, hp.x, hp.z);
            Rect e = World.GetTerrainExtents();   // read at use (EA worlds start at 0): no world-size constant
            MwSlotsCore.Plan plan = MwSlotsCore.Place(e.Width, e.Height, mTrack.ToSlots(mSlots));
            mUpdates++;
            Dictionary<int, MwSlotsCore.Slot> slots = new Dictionary<int, MwSlotsCore.Slot>();
            foreach (MwSlotsCore.Slot sl in plan.Slots) slots[sl.Id] = sl;
            mSlots = slots;
            // positions move every sample; the key leaves them out so walking alone logs nothing
            System.Text.StringBuilder k = new System.Text.StringBuilder();
            foreach (MwTrackCore.Location l in mTrack.Locations) k.Append("L" + l.Id + (l.Camera ? "*" : "") + ":" + l.Tier + ":" + l.Sims.Count + ",");
            foreach (MwTrackCore.Pocket pk in mTrack.Pockets) k.Append("P" + pk.Lot + ":" + pk.Sims + ",");
            k.Append(plan.Ok ? "ok" : plan.WorldSwitch ? "switch" : "none").Append(plan.Merges.Count);
            foreach (MwSlotsCore.Slot sl in plan.Slots) k.Append("|" + sl.Id + "@" + sl.X + "," + sl.Z + "x" + sl.Side);
            string key = k.ToString();
            if (key == mKey) return;
            int tick = System.Environment.TickCount;
            if (mLines < kMaxLines && tick - mLastLine < kMinGapMs) return;   // rate limit: the change is logged at a later sample
            mKey = key;
            mChanges++;
            if (plan.WorldSwitch) mSwitchPlans++;
            if (plan.Merges.Count > 0) mMergePlans++;
            if (mLines >= kMaxLines) return;
            mLines++; mLastLine = tick;
            Say("atlas:mw " + mTrack.Describe() + " | free " + free + " MB | plan " + MwSlotsCore.Describe(plan) + " | splits " + mTrack.Splits + " merges " + mTrack.Merges);
        }

        public override void Simulate()
        {
            while (mRunning)
            {
                int now = System.Environment.TickCount;
                if (now - mLast >= kEveryMs && Allowed())
                {
                    mLast = now;
                    try { Sample(); }
                    catch (Exception x)
                    {
                        mFaults++;
                        if (mFaults <= 3) Say("atlas:mw fault " + x.GetType().Name + ": " + x.Message);
                        if (mFaults > 10) { Say("atlas:mw stopped after 10 faults"); mRunning = false; break; }
                    }
                }
                Simulator.Sleep(1);
            }
            Simulator.DestroyObject(ObjectId);
        }
    }
}
