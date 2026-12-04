// Multi-window tracker log, script half (docs/049 MW-1 + MW-3, docs/069; native half native/atlas/multiwindow.cpp,
// pure parts MwTrackCore.cs and MwSlotsCore.cs). Only with [MultiWindow] Track=1 (default 0). Every 2 s of real time in
// live, unpaused play (not CAS, build or a running slide) it reads the positions of household-scope Sims
// (Scope.HouseholdExempt: the active household with pets, babies and toddlers, the selected Sim and every Sim of unknown
// scope), groups them into locations and pockets, picks tiers (free memory, or [MultiWindow] TestTier on an Atlas
// generated test world), plans the slots, and logs a line when the result changes.
// Household rule: logging only. Nothing here moves, changes or waits for a Sim, a lot or a route; the single-window
// behaviour is unchanged. [Experimental] HouseholdToo has no effect.
// Leaks: the tracker and the slot map are dropped at world quit (Halt), with the counters in the quit line.
// MW-4 ([MultiWindow] Pager=1, default 0; docs/handoff/mw-next-1204.md): the content pager per 64 m square, logging only.
// One scan at start builds the square map (lots by centre, world-lot objects, G-569); every sample plans the wanted
// squares of each location and pocket (MwPageCore) and steps the pager's own book at the loader A budget. No lot or
// object is paged by it.
// MW-5 ([MultiWindow] Budget=1, default 0): the budget controller (MwBudgetCore: B from the largest free block and the
// commit growth since the first sample, the high-water model of G-572, sizing order and rate limits), logging only: the
// tiers it would pick are logged as "atlas:mw budget" lines; the tracker's tiers stay as they are.
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Sims3.Gameplay;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.ActorSystems;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Routing;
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
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int CommitMB();   // private commit of the process, -1 unknown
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
        Sim[] mSims = new Sim[16];   // the Sim of each mBuf row (routes, MW-4)
        // MW-4
        const float kSimBudgetMs = 3f;   // docs/050 §1.4: sim ms per tick (loader A BudgetMs)
        bool mPager;
        MwPageCore.SquareMap mMap;
        readonly MwPageCore.Pager mPage = new MwPageCore.Pager();
        readonly Dictionary<ulong, Vector3> mHoleLot = new Dictionary<ulong, Vector3>();
        string mPageKey = "";
        int mPageLast = -kMinGapMs, mPageLines;
        // MW-5
        bool mBudgetOn;
        readonly MwBudgetCore.Controller mBudget = new MwBudgetCore.Controller();
        string mBudgetKey = "";
        int mCommit0 = -1, mBudgetTick, mBudgetLast = -kMinGapMs, mBudgetLines;
        long mBudgetNow;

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
            bool pager = false, budget = false;
            try { pager = MultiWindowNative.Switch("Pager") == 1; budget = MultiWindowNative.Switch("Budget") == 1; } catch (Exception) { }
            string world = "", why;
            try { world = World.GetWorldFileName() ?? ""; } catch (Exception) { }
            MultiWindowTask t = new MultiWindowTask();
            t.mForced = MwTrackCore.TestTier(asked, world, release, out why);
            t.mPager = pager; t.mBudgetOn = budget; t.mBudgetTick = System.Environment.TickCount;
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
            if (t.mPager)
                Say("atlas:mw pager quit loads=" + t.mPage.Loads + " drops=" + t.mPage.Drops + " lots=" + t.mPage.LotsLoaded + " lotsDropped=" + t.mPage.LotsDropped
                    + " worldObjs=" + t.mPage.WorldObjsLoaded + " loaded=" + t.mPage.Loaded.Count + " queue=" + t.mPage.Queue.Count);
            if (t.mBudgetOn)
                Say("atlas:mw budget quit grows=" + t.mBudget.Grows + " shrinks=" + t.mBudget.Shrinks + " limited=" + t.mBudget.Limited + " chargedMB=" + t.mBudget.ChargedMB.ToString("F0")
                    + " highWaterMB=" + t.mBudget.HighWaterMB.ToString("F0") + " liveMB=" + t.mBudget.LiveMB.ToString("F0"));
            t.mTrack.Clear();
            t.mSlots.Clear();
            t.mPage.Clear(); t.mMap = null; t.mHoleLot.Clear();
            t.mBudget.Clear();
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
                if (n == mBuf.Length) { Array.Resize(ref mBuf, n * 2); Array.Resize(ref mSims, n * 2); }
                if (mPager && lot != null) mHoleLot[lot.LotId] = lot.GetCenterPosition();
                mSims[n] = s;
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
            if (mPager) Page(n);
            if (mBudgetOn) Budget(free, MultiWindowNative.CommitMB(), plan, e.Width, e.Height);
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

        // MW-4: the wanted squares of every location and pocket; the pager's own book stepped at the loader A budget
        void Page(int n)
        {
            if (mMap == null) BuildMap();
            List<MwPageCore.Want> wants = new List<MwPageCore.Want>();
            foreach (MwTrackCore.Location l in mTrack.Locations)
            {
                float r = l.Tier / 2f;
                MwPageCore.Want w = new MwPageCore.Want { Id = l.Id, R = r, Clip = true, Rect = MwPageCore.LiveRect(l.MinX, l.MinZ, l.MaxX, l.MaxZ, r) };
                foreach (ulong id in l.Sims)
                    for (int i = 0; i < n; i++)
                        if (mBuf[i].Id == id) { w.X.Add(mBuf[i].X); w.Z.Add(mBuf[i].Z); AddRoute(w, mSims[i]); break; }
                if (l.Camera) { Vector3 c = CameraController.GetTarget(); w.X.Add(c.x); w.Z.Add(c.z); }   // clipped to the location's rectangle
                wants.Add(w);
            }
            foreach (MwTrackCore.Pocket pk in mTrack.Pockets)
            {
                Vector3 c;
                MwPageCore.Want w = new MwPageCore.Want { Id = 100, R = 0f };
                if (!pk.Home && mHoleLot.TryGetValue(pk.Lot, out c)) { w.X.Add(c.x); w.Z.Add(c.z); }   // a lot belongs to the square of its centre
                else { w.X.Add(pk.X); w.Z.Add(pk.Z); }
                wants.Add(w);
            }
            mHoleLot.Clear();
            mPage.Plan(wants);
            int l0 = mPage.Loads, d0 = mPage.Drops;
            mPage.Step(mMap, MwPageCore.LotsPerStep(kSimBudgetMs, kEveryMs / 1000f), null, null);
            string key = mPage.Wanted + ":" + mPage.Loaded.Count + ":" + mPage.Queue.Count + ":" + mPage.DropQueue.Count;
            int tick = System.Environment.TickCount;
            if (key == mPageKey || mPageLines >= kMaxLines || tick - mPageLast < kMinGapMs) return;
            mPageKey = key; mPageLines++; mPageLast = tick;
            Say("atlas:mw pager wanted " + mPage.Wanted + " squares, loaded " + mPage.Loaded.Count + ", queue " + mPage.Queue.Count + ", drop queue " + mPage.DropQueue.Count
                + " | step +" + (mPage.Loads - l0) + " -" + (mPage.Drops - d0) + " | lots in " + mPage.LotsLoaded + " out " + mPage.LotsDropped + ", world-lot objects " + mPage.WorldObjsLoaded);
        }

        // MW-5: what the budget controller would pick. Logged, not applied: the tracker's tiers and the plan stay.
        void Budget(int free, int commit, MwSlotsCore.Plan plan, float worldX, float worldZ)
        {
            int tick = System.Environment.TickCount;
            mBudgetNow += (uint)(tick - mBudgetTick); mBudgetTick = tick;   // a clock that survives the tick counter's wrap
            if (mCommit0 < 0) mCommit0 = commit;   // the first sample after the load is "at load"
            int queue = 0;
            if (mPager && mMap != null)
                foreach (MwPageCore.Pick p in mPage.Queue) { MwPageCore.Square s = mMap.At(p.Key); if (s != null) queue += s.Lots.Count; }
            MwBudgetCore.Inputs inp = new MwBudgetCore.Inputs { FreeBlockMB = free, GrowthMB = commit >= 0 && mCommit0 >= 0 ? Math.Max(0, commit - mCommit0) : -1, QueueLots = queue, NowMs = mBudgetNow };
            int q = Math.Max(512, Math.Min(plan.QX, plan.QZ) * (int)MwSlotsCore.kCellM);   // the whole Q
            List<MwBudgetCore.Loc> locs = new List<MwBudgetCore.Loc>();
            foreach (MwTrackCore.Location l in mTrack.Locations)
            {
                int req = mForced > 0 ? mForced : MwSlotsCore.TierFor(Math.Max(l.MaxX - l.MinX, l.MaxZ - l.MinZ));
                locs.Add(new MwBudgetCore.Loc { Id = l.Id, Camera = l.Camera, Required = req,
                    Normal = mForced > 0 ? mForced : Math.Min(l.Camera ? MwBudgetCore.kCameraTier : MwBudgetCore.kSecondaryTier, q) });
            }
            MwBudgetCore.Fits fits = delegate (Dictionary<int, int> tiers)
            {
                List<MwSlotsCore.Loc> ls = mTrack.ToSlots(null);
                foreach (MwSlotsCore.Loc l in ls)
                {
                    int t;
                    if (l.Pocket || !tiers.TryGetValue(l.Id, out t)) continue;
                    if (mForced > 0 && t != mForced) return false;   // TestTier: every location exactly that tier
                    l.Tier = t;
                }
                MwSlotsCore.Plan p = MwSlotsCore.Place(worldX, worldZ, ls);
                return p.Ok && p.Merges.Count == 0;
            };
            mBudget.Update(inp, locs, mTrack.Pockets.Count, q, fits);
            System.Text.StringBuilder k = new System.Text.StringBuilder();
            foreach (MwBudgetCore.Win w in mBudget.Wins) k.Append(w.Id + ":" + w.Tier + ",");
            k.Append(mBudget.Pressure ? "P" : "-").Append(mBudget.RenderR).Append(mBudget.Known ? "k" : "u");
            string key = k.ToString();
            if (key == mBudgetKey || mBudgetLines >= kMaxLines || tick - mBudgetLast < kMinGapMs) return;
            mBudgetKey = key; mBudgetLines++; mBudgetLast = tick;
            Say("atlas:mw budget " + mBudget.Describe() + " | free " + free + " MB growth " + inp.GrowthMB + " MB queue " + queue + " lots; logged, not applied");
        }

        // shortcut: one scan at start; objects made or moved on the world lot later are not tracked. Upgrade with the street
        // cloud (docs/071), which must own this list.
        void BuildMap()
        {
            int t0 = System.Environment.TickCount;
            MwPageCore.SquareMap m = new MwPageCore.SquareMap();
            foreach (Lot lot in LotManager.AllLots)
            {
                if (lot == null || lot.IsWorldLot) continue;
                Vector3 c = lot.GetCenterPosition();
                m.AddLot(lot.LotId, c.x, c.z);
            }
            Lot world = LotManager.GetWorldLot();
            if (world != null)
                foreach (GameObject g in world.GetObjects<GameObject>())
                {
                    if (g == null || g.HasBeenDestroyed || !g.InWorld || g is Sim) continue;   // Sims are the tracker's
                    Vector3 p = g.Position;
                    m.AddWorldObj(g.ObjectId.Value, p.x, p.z);
                }
            mMap = m;
            Say("atlas:mw pager on core " + MwPageCore.kVersion + ": map of " + m.Lots + " lots and " + m.WorldObjs + " world-lot objects in " + m.Squares + " squares of "
                + MwPageCore.kSquareM + " m (" + (System.Environment.TickCount - t0) + " ms); logging only");
        }

        // the part of the Sim's current route still ahead, sampled every square, as the corridor of its location
        static void AddRoute(MwPageCore.Want w, Sim sim)
        {
            try
            {
                FollowRouteAction f = sim.RoutingComponent != null ? sim.RoutingComponent.GetCurrentRouteAction() as FollowRouteAction : null;
                Route r = f != null ? f.RouteToBeFollowed : null;
                if (r == null) return;
                float len = r.GetRouteLength(), from = Math.Max(0f, len - r.GetDistanceRemaining());
                int k = Math.Min(64, (int)Math.Ceiling((len - from) / MwPageCore.kSquareM) + 1);
                if (k < 2) return;
                MwPageCore.Route o = new MwPageCore.Route { X = new float[k + 1], Z = new float[k + 1] };
                Vector3 at = sim.Position, tan = Vector3.UnitX, dest;
                int node = 0;
                o.X[0] = at.x; o.Z[0] = at.z;
                for (int i = 1; i < k; i++) { Vector3 p = r.GetPointAtDistanceOnPathway(from + (len - from) * i / (k - 1), ref tan, ref node); o.X[i] = p.x; o.Z[i] = p.z; }
                o.N = k;
                if (r.GetDestPoint(out dest)) { o.X[k] = dest.x; o.Z[k] = dest.z; o.N = k + 1; }
                w.Routes.Add(o);
            }
            catch (Exception) { }   // no route read: the Sim's disc still covers it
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
