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
// MW-8 ([MultiWindow] Sidecar=1, default 0): the `slots` sidecar (MwSidecarCore). After every save that EA reports as
// good, one line per save goes to <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<key>.slots.jsonl (key
// ParkCore.PlaceKey, never in the .sims3): each location's and pocket's rectangle, offset (0: nothing is moved before
// MW-2) and household-scope Sims. At load the line is read with the save's clock and checked at the first sample: ok,
// missing (EA-coordinate clusters, as without it) or DAMAGED; logged only, no save is refused by it yet.
// MW-6 ([MultiWindow] Isolate=1, default 0): render isolation. The native half installs five hooks (multiwindow.cpp); this
// half gives them the camera location's live rectangle at every sample and turns the rectangle off without a camera
// location, in CAS, outside live play and at world quit. Render and on-screen answers only: no Sim, lot or route is
// changed; a household Sim outside the camera rectangle is off screen, which is a vanilla state.
// MW-10, first piece ([MultiWindow] SameSlot=1, default 0): the slot table (the live rectangles of every location and
// pocket, a snapshot per sample) and MultiWindowSlots.InSameSlot, the one predicate the leakage hooks of docs/049 §3.5
// will ask. H1's first two picks use its rules (MwLotPicks.cs: LotManager nearest and farthest lot); with the switch off,
// or fewer than two slots, it answers true. With [LongRoute]
// Guard=1 the same table goes to the native route guard (SlotsToGuard): an NPC's plan whose every goal lies in another
// slot than its start gets EA's own no-path result, once a masked slide has moved content into slots.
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
        // MW-8 slots sidecar of key (ParkCore.PlaceKey): length read into the native buffer, -1 no file, -2 refused; one byte of it;
        // written through a temp file and a rename, 0 ok
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int SlotsLen(string key);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int SlotsChar(int index);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int SlotsWrite(string key, string text);
        // MW-6: the camera slot's live rectangle for the hooks (on = 0: off); 1 when the hooks are installed. IsoCount: what
        // site 0..4 (quadtree cull, linear cull, camera visibility, on-screen call, fog marker) skipped; 5 -> installed;
        // 6 -> lots the lot scoring site sent far (G-570); 11 -> sound events dropped outside the camera slot (G-564)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Isolate(float x0, float z0, float x1, float z1, int on);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int IsoCount(int site);
        // MW-2 (native 7+): the slide's mask. slot > 0 arms it for cells [i0, i1) x [j0, j1): 1 armed, -90 Mask=0, -91 slot id,
        // -92 no terrain grid, -93 rectangle outside the grid, -94 over two slots, -95 part of the grid (table passes not
        // masked yet). 0 disarms. -1: the one slot the slides are limited to (0: the whole window). -2: the armed slot id.
        // -3: 1 once a masked slide has moved a slot alone (the per-cell table of site H exists)
        // native 8+: -4 / -5 the extra shift in metres on x / z of cells [i0, i1) x [j0, j1), or with i1 <= i0 of the armed slot
        // (MwArmCore.kNoExtra: not one slot's cells). -6 TEST ONLY ([MultiWindow] MaskProbe=1): EA's node maker and release once
        // on the live planner, no tree written: 1 pass, 0 fail, < 0 not run (-90 the switch is off)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Mask(int slot, int i0, int j0, int i1, int j1);
    }

    // MW-10: the predicate of the leakage hooks. Any thread: the table is an immutable snapshot; the tallies are plain adds
    // (EA's mscorlib has no Interlocked), so they are counts, not exact, once a worker thread asks.
    public static class MultiWindowSlots
    {
        internal static volatile MwSameSlotCore.Table sTable;   // null: SameSlot=0, no world, or the tracker is not running
        internal static int sAsked, sNo;

        // may a decision made at a see a candidate at b? true whenever the table gives no reason to separate them
        public static bool InSameSlot(Vector3 a, Vector3 b)
        {
            MwSameSlotCore.Table t = sTable;
            if (t == null) return true;
            sAsked++;
            bool same = MwSameSlotCore.InSameSlot(t, a.x, a.z, b.x, b.z);
            if (!same) sNo++;
            return same;
        }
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
        bool mSimOnly;        // MW-11 first piece ([MultiWindow] SimOnly=1, needs Pager=1): non-camera locations plan the sim-only reach (§2.5)
        int mSimOnlyPlans;    // location plans made with it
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
        // MW-8
        const float kPocketHalfM = 96f;   // a 64 m lot at any rotation spans at most 90.5 m on an axis
        static bool sBracket;
        static string sSaveId;            // the save-as name of the save in progress (the gate's LoadSaveFileInfo.ID)
        bool mSidecar, mLoadPending;
        ulong[] mDesc = new ulong[16];    // the SimDescription id of each mBuf row
        int mLastN, mScWritten;
        string mLoadKey = "", mLoadLine, mLoadState = "off";
        long mLoadTicks;
        // MW-6
        bool mIsolate, mIsoApplied, mClamp;   // mClamp: the camera clamp (G-571) is installed
        int mCuts;
        string mIsoKey = "";
        int mIsoSets, mIsoLines;
        // MW-10
        bool mSameSlot;
        int mTableN = -1;
        MwSameSlotCore.Entry[] mEntries = new MwSameSlotCore.Entry[16];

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
            bool pager = false, budget = false, sidecar = false, simOnly = false;
            try { pager = MultiWindowNative.Switch("Pager") == 1; budget = MultiWindowNative.Switch("Budget") == 1; sidecar = MultiWindowNative.Switch("Sidecar") == 1; } catch (Exception) { }
            try { simOnly = pager && MultiWindowNative.Switch("SimOnly") == 1; } catch (Exception) { }   // a native without the name answers -1: off
            string world = "", why;
            try { world = World.GetWorldFileName() ?? ""; } catch (Exception) { }
            MultiWindowTask t = new MultiWindowTask();
            t.mForced = MwTrackCore.TestTier(asked, world, release, out why);
            t.mPager = pager; t.mSimOnly = simOnly; t.mBudgetOn = budget; t.mBudgetTick = System.Environment.TickCount;
            t.mSidecar = sidecar;
            try
            {
                if (MultiWindowNative.Switch("Isolate") == 1)
                {
                    t.mIsolate = MultiWindowNative.IsoCount(5) == 1;
                    if (!t.mIsolate) Say("atlas:mw isolate off: the hooks are not installed (the native half's 'atlas:mw isolate' line says why)");
                    t.mClamp = t.mIsolate && MultiWindowNative.IsoCount(10) == 1;   // [MultiWindow] CameraClamp=1; the native line says why not
                }
            }
            catch (Exception) { }
            try { t.mSameSlot = MultiWindowNative.Switch("SameSlot") == 1; } catch (Exception) { }
            MultiWindowSlots.sAsked = MultiWindowSlots.sNo = 0;
            sInstance = t;
            if (sidecar)
            {
                try { t.SidecarLoad(); } catch (Exception x) { t.mLoadState = "fault"; Say("atlas:mw sidecar load fault " + x.GetType().Name); }
                if (!sBracket)
                {
                    sBracket = true;
                    // the gate only notes the save-as name; it never refuses
                    string g = SaveBracket.RegisterGate("multiwindow", 32, delegate (string kind, LoadSaveFileInfo info, bool travelling) { sSaveId = info != null ? info.ID : null; return 0; });
                    string h = SaveBracket.Register("multiwindow", 32, null, SavePost);
                    if (g != null || h != null) Say("atlas:mw sidecar save hook refused (" + (g ?? h) + "): no slots line will be written");
                }
            }
            Simulator.AddObject(t);
            Say("atlas:mw on track " + MwTrackCore.kVersion + " slots " + MwSlotsCore.kVersion + " world '" + world + "' TestTier=" + asked
                + (why != null ? " REFUSED (" + why + ")" : t.mForced > 0 ? " (honoured: every location " + t.mForced + " m)" : "") + "; logging only"
                + (t.mIsolate ? " except render isolation (Isolate=1)" : ""));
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
                    + " worldObjs=" + t.mPage.WorldObjsLoaded + " loaded=" + t.mPage.Loaded.Count + " queue=" + t.mPage.Queue.Count
                    + (t.mSimOnly ? " simOnlyPlans=" + t.mSimOnlyPlans : ""));
            MultiWindowSlots.sTable = null;
            sIsoTestHalf = 0f;   // TEST ONLY shrink (IsoProbe) ends with the world
            sProbeTX = sProbeTZ = float.NaN;
            string rays = "";   // MW-10 native ray clip ([MultiWindow] RayClip=1): rays ended at their slot's edge
            try
            {
                if (AtlasNative.Has(AtlasNative.kMultiWindow))   // never call a missing internal call (icall-guard-check)
                    rays = MultiWindowNative.IsoCount(8) == 1 ? " rayClips=" + MultiWindowNative.IsoCount(7) : " rayClip=off";
            }
            catch (Exception) { }
            if (t.mSameSlot) Say("atlas:mw sameslot quit asked=" + MultiWindowSlots.sAsked + " no=" + MultiWindowSlots.sNo + " slots=" + t.mTableN
                + " lotPicks=" + MwLotPicks.sPicks + " lotPicksNone=" + MwLotPicks.sNone + rays + " (picks hooks " + MwLotPicks.sState + ")");
            if (t.mIsolate)
            {
                t.IsolateOff("world quit");
                try
                {
                    if (AtlasNative.Has(AtlasNative.kMultiWindow))   // never call a missing internal call (icall-guard-check)
                        Say("atlas:mw isolate quit sets=" + t.mIsoSets + " skipped quadtree=" + MultiWindowNative.IsoCount(0) + " linear=" + MultiWindowNative.IsoCount(1)
                            + " cameraVisible=" + MultiWindowNative.IsoCount(2) + " onScreen=" + MultiWindowNative.IsoCount(3) + " fogMarkers=" + MultiWindowNative.IsoCount(4) + " lotsFar=" + MultiWindowNative.IsoCount(6)
                            + " soundsDropped=" + MultiWindowNative.IsoCount(11) + (t.mClamp ? " cameraCuts=" + t.mCuts : " cameraClamp=off"));
                }
                catch (Exception) { }
            }
            if (t.mSidecar) Say("atlas:mw sidecar quit written=" + t.mScWritten + " load=" + t.mLoadState);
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
                // MW-2: a slide limited to one slot stops that slot only (Budget: Inputs.BusySlot); any other command stops the sample
                return GameStates.IsLiveState && !GameStates.IsCasState && !GameStates.IsBuildBuyLikeState && (!Rebase.Busy || Rebase.SlideSlot > 0)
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
                if (n == mBuf.Length) { Array.Resize(ref mBuf, n * 2); Array.Resize(ref mSims, n * 2); Array.Resize(ref mDesc, n * 2); }
                mDesc[n] = s.SimDescription != null ? s.SimDescription.SimDescriptionId : 0;
                if (mPager && lot != null) mHoleLot[lot.LotId] = lot.GetCenterPosition();
                mSims[n] = s;
                mBuf[n++] = new MwTrackCore.SimPos { Id = s.ObjectId.Value, X = p.x, Z = p.z, Selected = s == sel, InHole = hole, HoleLot = lot != null ? lot.LotId : 0 };
            }
            Household h = Household.ActiveHousehold;
            Lot home = h != null ? h.LotHome : null;
            Vector3 hp = home != null ? home.GetCenterPosition() : Vector3.Zero;
            double now = SimClock.CurrentTicks / (double)SimClock.ConvertToTicks(1f, TimeUnit.Minutes);
            int free = MultiWindowNative.FreeMB();
            Vector3 camT = CameraController.GetTarget();
            mTrack.Update(mBuf, n, now, free, mForced, home != null ? home.LotId : 0, hp.x, hp.z, camT.x, camT.z);
            Rect e = World.GetTerrainExtents();   // read at use (EA worlds start at 0): no world-size constant
            MwSlotsCore.Plan plan = MwSlotsCore.Place(e.Width, e.Height, mTrack.ToSlots(mSlots));
            mUpdates++;
            Dictionary<int, MwSlotsCore.Slot> slots = new Dictionary<int, MwSlotsCore.Slot>();
            foreach (MwSlotsCore.Slot sl in plan.Slots) slots[sl.Id] = sl;
            mSlots = slots;
            mLastN = n;
            if (mIsolate) IsolateSet();
            if (mSameSlot) Table();
            if (mLoadPending) { mLoadPending = false; SidecarRebuild(n, e.Width, e.Height); }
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
            Vector3 cam = CameraController.GetTarget();
            foreach (MwTrackCore.Location l in mTrack.Locations)
            {
                float r = l.Tier / 2f;
                MwPageCore.Rect live = MwPageCore.LiveRect(l.MinX, l.MinZ, l.MaxX, l.MaxZ, r);
                bool camOn = MwPageCore.CameraOn(l.Camera, live, cam.x, cam.z);
                // MW-11: a location the camera is not on wants only the sim-only reach; its rectangle stays the tier's
                // shortcut: no upgrade to the full tier before the camera arrives (the controller's queue, docs/050), the
                // location takes the full tier on the first plan after the camera target or the selected Sim is in it.
                bool so = mSimOnly && !camOn;
                if (so) mSimOnlyPlans++;
                MwPageCore.Want w = new MwPageCore.Want { Id = l.Id, R = so ? Math.Min(r, MwPageCore.kNearM) : r, SimOnly = so, Clip = true, Rect = live };
                foreach (ulong id in l.Sims)
                    for (int i = 0; i < n; i++)
                        if (mBuf[i].Id == id) { w.X.Add(mBuf[i].X); w.Z.Add(mBuf[i].Z); AddRoute(w, mSims[i]); break; }
                if (camOn) { w.X.Add(cam.x); w.Z.Add(cam.z); }   // clipped to the location's rectangle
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

        // MW-10: the live rectangles of every location and pocket as one snapshot for InSameSlot
        void Table()
        {
            int k = 0, need = mTrack.Locations.Count + mTrack.Pockets.Count;
            if (need > mEntries.Length) mEntries = new MwSameSlotCore.Entry[need * 2];
            foreach (MwTrackCore.Location l in mTrack.Locations)
            {
                MwPageCore.Rect r = MwPageCore.LiveRect(l.MinX, l.MinZ, l.MaxX, l.MaxZ, l.Tier / 2f);
                mEntries[k++] = new MwSameSlotCore.Entry { Id = l.Id, X0 = r.X0, Z0 = r.Z0, X1 = r.X1, Z1 = r.Z1 };
            }
            int pid = 100;
            foreach (MwTrackCore.Pocket p in mTrack.Pockets)
                mEntries[k++] = new MwSameSlotCore.Entry { Id = pid++, X0 = p.X - kPocketHalfM, Z0 = p.Z - kPocketHalfM, X1 = p.X + kPocketHalfM, Z1 = p.Z + kPocketHalfM };
            // MW-2: the predicate separates only once a masked slide has moved content (the slide's per-cell table exists)
            bool moved = AtlasNative.Has(AtlasNative.kMultiWindow) && MultiWindowNative.Switch("Version") >= 7 && MultiWindowNative.Mask(-3, 0, 0, 0, 0) == 1;
            MultiWindowSlots.sTable = new MwSameSlotCore.Table(mEntries, k, moved);
            SlotsToGuard(moved ? k : 0);
            if (k == mTableN) return;
            mTableN = k;
            Say("atlas:mw sameslot table " + k + " slots" + (k < 2 ? " (fewer than two: InSameSlot answers true)" : "") + "; asked " + MultiWindowSlots.sAsked + ", no " + MultiWindowSlots.sNo + "; no hook asks yet");
        }

        // MW-10 at the long-route guard ([LongRoute] Guard=1, longroute.cpp AtlasLrSlotsSet): the same rectangles every
        // sample, none while no masked slide has moved content or with fewer than two slots (the guard keeps every goal).
        // The guard drops a table older than 6 s, so a paused or stopped sample leaves EA's plans unchanged.
        float[] mGuardRects = new float[64];
        int mGuardSent = -2;
        void SlotsToGuard(int k)
        {
            if (!AtlasNative.Has(AtlasNative.kLongRoute) || LongRouteNative.GuardOn() != 1) return;  // never call a missing internal call
            if (k < 2) k = 0;
            if (mGuardRects.Length < 4 * k) mGuardRects = new float[8 * k];
            for (int i = 0; i < k; i++)
            {
                mGuardRects[4 * i] = mEntries[i].X0; mGuardRects[4 * i + 1] = mEntries[i].Z0;
                mGuardRects[4 * i + 2] = mEntries[i].X1; mGuardRects[4 * i + 3] = mEntries[i].Z1;
            }
            int r = LongRouteNative.SlotsSet(mGuardRects, k);
            if (r == mGuardSent || mLines >= kMaxLines) return;
            mGuardSent = r; mLines++;
            Say("atlas:mw sameslot guard table " + r + " slots" + (r < 0 ? " (refused: the guard keeps every goal)" : r == 0 ? " (none: the guard keeps every goal)" : ""));
        }

        // MW-6: the camera location's live rectangle to the hooks; off when no location holds the selected Sim
        void IsolateSet()
        {
            if (!AtlasNative.Has(AtlasNative.kMultiWindow)) return; // never call a missing internal call (icall-guard-check)
            // the selected Sim as of now, not as of the last sample: the player may pick another Sim while the game is paused
            Sim sel = PlumbBob.SelectedActor;
            ulong id = sel != null ? sel.ObjectId.Value : 0;
            MwTrackCore.Location cam = null;
            foreach (MwTrackCore.Location l in mTrack.Locations) if (id != 0 && l.Sims.Contains(id)) cam = l;
            if (cam == null) { IsolateOff("no camera location (the selected Sim is in no location)"); return; }
            MwPageCore.Rect r = TestShrink(MwPageCore.LiveRect(cam.MinX, cam.MinZ, cam.MaxX, cam.MaxZ, cam.Tier / 2f), sel);
            if (mClamp) CameraCut(sel, r);
            MultiWindowNative.Isolate(r.X0, r.Z0, r.X1, r.Z1, 1);
            mIsoApplied = true; mIsoSets++;
            string key = cam.Id + ":" + cam.Tier;
            if (key == mIsoKey || mIsoLines >= kMaxLines) return;
            mIsoKey = key; mIsoLines++;
            Say("atlas:mw isolate on L" + cam.Id + " tier " + cam.Tier + " rect (" + r.X0.ToString("F0") + ", " + r.Z0.ToString("F0") + ")-(" + r.X1.ToString("F0") + ", " + r.Z1.ToString("F0")
                + ") skipped quadtree=" + MultiWindowNative.IsoCount(0) + " linear=" + MultiWindowNative.IsoCount(1) + " cameraVisible=" + MultiWindowNative.IsoCount(2)
                + " onScreen=" + MultiWindowNative.IsoCount(3) + " fogMarkers=" + MultiWindowNative.IsoCount(4) + " lotsFar=" + MultiWindowNative.IsoCount(6) + " soundsDropped=" + MultiWindowNative.IsoCount(11) + (mClamp ? " cameraCuts=" + mCuts : " cameraClamp=off"));
        }

        // G-571, docs/049 §6.6: the camera looks outside the new camera rectangle (the player selected a Sim in another
        // location): cut to the Sim with EA's setter, the view offset kept, instead of letting the clamp drop the target on
        // the rectangle's nearest edge. A target already inside is left to the clamp.
        void CameraCut(Sim sel, MwPageCore.Rect r)
        {
            Vector3 t = CameraController.GetTarget();
            if (t.x >= r.X0 && t.x <= r.X1 && t.z >= r.Z0 && t.z <= r.Z1) return;
            Vector3 s = sel.RabbitHoleCurrent != null ? sel.RabbitHoleCurrent.Position : sel.Position;
            if (s == Vector3.Invalid || s == Vector3.Zero) return;
            Vector3 p = CameraController.GetPosition();
            CameraController.SetPositionAndTarget(s + (p - t), s);
            mCuts++;
        }

        // TEST ONLY (harness reflect_call, Atlas.MultiWindowTask.IsoProbe): "state" = switches, the last rectangle and the
        // tallies; "camera out" = the camera moved (target and eye together, EA's setter) 300 m past one edge of the
        // rectangle, inside the world; "camera check" = where the target is now; "shrink:<m>" = TEST ONLY, the camera rectangle
        // bounded round the selected Sim (TestShrink). Changes the camera and that bound only; nothing else.
        static float sProbeX0, sProbeZ0, sProbeX1, sProbeZ1, sProbeTX = float.NaN, sProbeTZ = float.NaN;
        // TEST ONLY (IsoProbe "shrink:<m>"): the camera rectangle bounded to a square of half-side m round the selected Sim, so the
        // camera probes have room on a world no larger than the tier (Sunset Valley at tier 2048: "no room"). 0 = off; world quit clears it.
        static float sIsoTestHalf;
        static MwPageCore.Rect TestShrink(MwPageCore.Rect r, Sim sel)
        {
            if (sIsoTestHalf <= 0f || sel == null) return r;
            Vector3 p = sel.RabbitHoleCurrent != null ? sel.RabbitHoleCurrent.Position : sel.Position;
            if (p == Vector3.Invalid || p == Vector3.Zero) return r;
            return new MwPageCore.Rect(Math.Max(r.X0, p.x - sIsoTestHalf), Math.Max(r.Z0, p.z - sIsoTestHalf), Math.Min(r.X1, p.x + sIsoTestHalf), Math.Min(r.Z1, p.z + sIsoTestHalf));
        }
        public static Dictionary<string, object> IsoProbe(string step)
        {
            Dictionary<string, object> d = new Dictionary<string, object>();
            MultiWindowTask t = sInstance;
            d["running"] = t != null;
            if (t == null || !AtlasNative.Has(AtlasNative.kMultiWindow)) return d;   // never call a missing internal call
            d["isolate"] = t.mIsolate; d["clamp"] = t.mClamp; d["applied"] = t.mIsoApplied; d["sets"] = t.mIsoSets; d["cuts"] = t.mCuts;
            for (int k = 0; k <= 11; k++) d["n" + k] = MultiWindowNative.IsoCount(k);
            if (step != null && step.StartsWith("shrink:"))
            {
                float m;
                if (!float.TryParse(step.Substring(7), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out m)
                    || (m != 0f && (m < 64f || m > 4096f))) { d["why"] = "shrink wants 0 (off) or 64 to 4096 m"; return d; }
                sIsoTestHalf = m; d["shrink"] = m;
                Say("atlas:mw isoprobe shrink: the camera rectangle is bounded to " + m.ToString("F0") + " m round the selected Sim (TEST ONLY; 0 = off, cleared at world quit)");
                return d;
            }
            MwTrackCore.Location cam = null;
            Sim sel = PlumbBob.SelectedActor;
            foreach (MwTrackCore.Location l in t.mTrack.Locations) if (sel != null && l.Sims.Contains(sel.ObjectId.Value)) cam = l;
            if (cam == null) { d["why"] = "no camera location"; return d; }
            MwPageCore.Rect r = TestShrink(MwPageCore.LiveRect(cam.MinX, cam.MinZ, cam.MaxX, cam.MaxZ, cam.Tier / 2f), sel);
            d["x0"] = r.X0; d["z0"] = r.Z0; d["x1"] = r.X1; d["z1"] = r.Z1;
            Vector3 tg = CameraController.GetTarget();
            d["tx"] = tg.x; d["tz"] = tg.z;
            d["inside"] = tg.x >= r.X0 && tg.x <= r.X1 && tg.z >= r.Z0 && tg.z <= r.Z1;
            if (step == "camera out")
            {
                Rect e = World.GetTerrainExtents();
                const float kOut = 300f;
                float nx = tg.x, nz = tg.z;
                if (r.X1 + kOut < e.Width) nx = r.X1 + kOut;
                else if (r.X0 - kOut > 0f) nx = r.X0 - kOut;
                else if (r.Z1 + kOut < e.Height) nz = r.Z1 + kOut;
                else if (r.Z0 - kOut > 0f) nz = r.Z0 - kOut;
                else { d["why"] = "no room: the rectangle covers the world"; return d; }
                sProbeX0 = r.X0; sProbeZ0 = r.Z0; sProbeX1 = r.X1; sProbeZ1 = r.Z1; sProbeTX = tg.x; sProbeTZ = tg.z;
                // a followed or tethered camera snaps back to its anchor: free it first, as the agent's camera_line does
                ulong follow = CameraController.GetObjectFollowId();
                CameraController.DisableObjectFollow(); CameraController.Untether();
                Vector3 nt = new Vector3(nx, tg.y, nz);
                CameraController.SetPositionAndTarget(CameraController.GetPosition() + (nt - tg), nt);
                Vector3 now = CameraController.GetTarget();
                d["setX"] = nx; d["setZ"] = nz;
                Say("atlas:mw isoprobe camera out: target (" + tg.x.ToString("F0") + ", " + tg.z.ToString("F0") + ") set to (" + nx.ToString("F0") + ", " + nz.ToString("F0")
                    + ") outside rect (" + r.X0.ToString("F0") + ", " + r.Z0.ToString("F0") + ")-(" + r.X1.ToString("F0") + ", " + r.Z1.ToString("F0") + "); follow 0x"
                    + follow.ToString("X") + " (freed, tether off), target after the set (" + now.x.ToString("F0") + ", " + now.z.ToString("F0") + ")");
            }
            else if (step == "camera check")
            {
                bool inProbe = tg.x >= sProbeX0 && tg.x <= sProbeX1 && tg.z >= sProbeZ0 && tg.z <= sProbeZ1;
                // without a move the check proves nothing: the target may simply never have left (1205s)
                bool moved = !float.IsNaN(sProbeTX) && Math.Abs(tg.x - sProbeTX) + Math.Abs(tg.z - sProbeTZ) > 1f;
                d["insideProbeRect"] = inProbe; d["moved"] = moved;
                Say("atlas:mw isoprobe camera check: target (" + tg.x.ToString("F0") + ", " + tg.z.ToString("F0") + ") " + (inProbe ? "inside" : "OUTSIDE")
                    + " the rect of the camera-out step, cuts " + t.mCuts + ", clamp " + (t.mClamp ? "on" : "off") + ", moved " + moved);
            }
            return d;
        }

        void IsolateOff(string why)
        {
            if (!mIsoApplied) return;
            if (!AtlasNative.Has(AtlasNative.kMultiWindow)) return; // never call a missing internal call (icall-guard-check)
            mIsoApplied = false; mIsoKey = "";
            try { MultiWindowNative.Isolate(0f, 0f, 0f, 0f, 0); } catch (Exception) { }
            if (mIsoLines < kMaxLines) { mIsoLines++; Say("atlas:mw isolate off: " + why); }
        }

        // the rectangle only holds in live play outside CAS: the CAS room and the menus are not in the camera slot
        static bool IsolateState()
        {
            try { return GameStates.IsLiveState && !GameStates.IsCasState; } catch (Exception) { return false; }
        }

        static string LoadedSaveId()
        {
            try { using (LoadSaveFileInfo info = LoadSaveManager.GetCurrentSaveGameInfo()) return info != null ? info.ID ?? "" : ""; } catch (Exception) { return ""; }
        }

        // MW-8, at the load step: the line of the loaded save and the clock it must name (ParkCore's stale rule)
        void SidecarLoad()
        {
            if (!AtlasNative.Has(AtlasNative.kMultiWindow)) return; // never call a missing internal call (icall-guard-check)
            mLoadKey = ParkCore.PlaceKey(LoadSaveManager.GetCurrentGameGuid(), LoadedSaveId());
            mLoadTicks = SimClock.CurrentTicks;
            mLoadLine = null;
            int n = MultiWindowNative.SlotsLen(mLoadKey);
            if (n < -1) { mLoadState = "refused"; Say("atlas:mw sidecar load key=" + mLoadKey + " status=refused"); return; }
            if (n > 0)
            {
                System.Text.StringBuilder b = new System.Text.StringBuilder(n);
                for (int i = 0; i < n; i++) b.Append((char)MultiWindowNative.SlotsChar(i));
                mLoadLine = b.ToString();
            }
            mLoadPending = true;
        }

        // MW-8, at the first sample after the load: the docs/049 §7 rule on the household-scope Sims' loaded positions
        void SidecarRebuild(int n, float worldX, float worldZ)
        {
            MwSidecarCore.SimAt[] at = new MwSidecarCore.SimAt[n];
            int k = 0;
            for (int i = 0; i < n; i++) if (mDesc[i] != 0) at[k++] = new MwSidecarCore.SimAt { Id = mDesc[i], X = mBuf[i].X, Z = mBuf[i].Z, Placed = true };
            // MW-2: slot offsets stand on the R-1 window of this save (asked only by a line that moved slots: none today)
            bool r1 = AtlasNative.Has(AtlasNative.kRebase) && RebaseNative.Window(31) != 0f && RebaseNative.Damaged() == 0;
            MwSidecarCore.Rebuilt r = MwSidecarCore.Rebuild(mLoadLine, mLoadKey, mLoadTicks, at, k, worldX, worldZ, r1);
            mLoadState = r.State == MwSidecarCore.kOk ? "ok" : r.State == MwSidecarCore.kDamaged ? "damaged" : "missing";
            Say("atlas:mw sidecar load key=" + mLoadKey + " status=" + (r.State == MwSidecarCore.kOk ? "ok" : r.State == MwSidecarCore.kDamaged ? "DAMAGED (" + r.Why + ")" : "missing (" + r.Why + "), mwSidecarMissing=1: locations from EA coordinates")
                + " slots=" + (r.File != null ? r.File.Slots.Count : 0) + " listed=" + r.Listed + " joined=" + r.Joined + " strays=" + r.Strays + " gone=" + r.Gone + " sims=" + k + "; logged only");
        }

        // MW-8, after EA's save (SaveBracket Post): the slots of the last sample, only after a good save
        static void SavePost(object token, string kind, uint result)
        {
            MultiWindowTask t = sInstance;
            if (t == null || !t.mSidecar) return;
            if (!AtlasNative.Has(AtlasNative.kMultiWindow)) return; // never call a missing internal call (icall-guard-check)
            if (result != 0) { Say("atlas:mw sidecar write skipped " + kind + ": save result " + result); return; }
            string key = ParkCore.PlaceKey(LoadSaveManager.GetCurrentGameGuid(), sSaveId ?? LoadedSaveId());
            // MW-2: moved once a masked slide has moved a slot alone (the slide's per-cell table exists); until then the line of before
            bool moved = MultiWindowNative.Switch("Version") >= 8 && MultiWindowNative.Mask(-3, 0, 0, 0, 0) == 1;
            MwSidecarCore.File f = new MwSidecarCore.File { Key = key, Ticks = SimClock.CurrentTicks, Moved = moved };
            int sims = 0;
            foreach (MwTrackCore.Location l in t.mTrack.Locations)
            {
                MwPageCore.Rect q = MwPageCore.LiveRect(l.MinX, l.MinZ, l.MaxX, l.MaxZ, l.Tier / 2f);
                MwSidecarCore.Slot s = new MwSidecarCore.Slot { Id = l.Id, Tier = l.Tier, Camera = l.Camera, X0 = q.X0, Z0 = q.Z0, X1 = q.X1, Z1 = q.Z1 };
                foreach (ulong id in l.Sims)
                    for (int i = 0; i < t.mLastN; i++)
                        if (t.mBuf[i].Id == id) { if (t.mDesc[i] != 0) { s.Sims.Add(t.mDesc[i]); sims++; } break; }
                if (moved) SlotPlace(s);
                f.Slots.Add(s);
            }
            int pid = 100;
            foreach (MwTrackCore.Pocket p in t.mTrack.Pockets)
            {
                MwSidecarCore.Slot s = new MwSidecarCore.Slot { Id = pid++, Pocket = true, X0 = p.X - kPocketHalfM, Z0 = p.Z - kPocketHalfM, X1 = p.X + kPocketHalfM, Z1 = p.Z + kPocketHalfM };
                if (!p.Home)
                    for (int i = 0; i < t.mLastN; i++)
                        if (t.mBuf[i].InHole && t.mBuf[i].HoleLot == p.Lot && t.mDesc[i] != 0) { s.Sims.Add(t.mDesc[i]); sims++; }
                if (moved) SlotPlace(s);
                f.Slots.Add(s);
            }
            string line = MwSidecarCore.Line(f);
            int rc = line == null ? -1 : MultiWindowNative.SlotsWrite(key, line);
            if (rc == 0) t.mScWritten++;
            Say("atlas:mw sidecar write " + kind + " key=" + key + " slots=" + f.Slots.Count + " sims=" + sims + " ticks=" + f.Ticks + " rc=" + rc);
        }

        // MW-2: a slot that stands in cells of its own (Rebase.ArmSlot) is written as those cells, with its extra shift as the
        // offset. A location with no cells of its own keeps its live rectangle and offset 0: the load rule then calls a
        // moved line missing (off the cell grid), which is what it is until MW-7's cut gives every location its cells.
        static void SlotPlace(MwSidecarCore.Slot s)
        {
            MwArmCore.Cells c;
            if (!AtlasNative.Has(AtlasNative.kMultiWindow) || !Rebase.SlotCells(s.Id, out c)) return;   // never call a missing internal call (icall-guard-check)
            MwArmCore.Place(s, c, MultiWindowNative.Mask(-4, c.I0, c.J0, c.I1, c.J1), MultiWindowNative.Mask(-5, c.I0, c.J0, c.I1, c.J1));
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
            MwBudgetCore.Inputs inp = new MwBudgetCore.Inputs { FreeBlockMB = free, GrowthMB = commit >= 0 && mCommit0 >= 0 ? Math.Max(0, commit - mCommit0) : -1, QueueLots = queue, NowMs = mBudgetNow,
                BusySlot = Rebase.BusySlot };   // MW-2: also while that slot's entered strip is still being built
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
                if (mIsoApplied && !IsolateState()) IsolateOff("not live play (CAS, menu or load)");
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
                else if (mIsolate && now - mLast >= kEveryMs && IsolateState())
                {
                    // paused or in build mode: no sample, but the rectangle still follows the selected Sim
                    mLast = now;
                    try { IsolateSet(); } catch (Exception) { IsolateOff("fault"); }
                }
                Simulator.Sleep(1);
            }
            IsolateOff("the tracker stopped");   // never leave a rectangle behind
            Simulator.DestroyObject(ObjectId);
        }
    }
}
