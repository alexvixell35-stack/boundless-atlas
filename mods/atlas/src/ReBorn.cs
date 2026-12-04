// Re-born, game half (docs/071 "Re-born"; rules in ReBornCore.cs). Idle unless atlas.asi runs with [PagedLots] Probe=1
// and [Stream] ReBorn=1 or 2 (Native.StreamCfg(17)); off, nothing here runs and nothing is tracked.
//
// Per-lot dirty record, session data only. A lot is dirty once a Sim of household scope (active household, selected
// Sim, or a Sim that cannot be told apart from them) touched it:
// - once a second, every such Sim: the lot it stands on, the lot of its posture container and of every target in
//   its interaction queue [verified API, the same reads as PagedLots.SimRefers];
// - once a second: the active lot, the household's home lot and every lot of its real-estate manager [verified API];
// - LotManager.EnteringBuildBuyMode: the lot buy or build mode opened on (EA sets the active lot to it first)
//   [verified, decompiled LotManager.EnterBuildBuyMode]; once a second also while a build-buy-like state is up;
// - Edit Town: every lot (which lot the player edits there is not read);
// - EventTracker kBoughtObject and kBoughtObjectInEditTownMode: the lot of the bought object [the Edit Town sender is
//   verified (GameObject.SendBoughtEventForEditTownMode); kBoughtObject's sender is inferred];
// - EventTracker kInventoryObjectAdded and kInventoryObjectRemoved with an actor of household scope: the lot of the
//   object now and at the next poll [inferred: the sender was not found in the decompiled code, so the actor and the
//   target are taken as the event gives them; no actor counts as unknown scope].
// An object the household owns or refers to is not tracked here: P1's Refusal walks the household's references at
// page-out and refuses such a lot, so it is never dropped.
// A check that throws makes every lot dirty (unknown counts as household).
// shortcut: Sims are polled once a second, so a household Sim that crosses a lot's corner inside one second is not
// seen; it leaves nothing on the lot. Upgrade to EA's lot-changed callback if a game job shows a missed visit.
using System;
using System.Collections.Generic;
using Sims3.Gameplay;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.EventSystem;
using Sims3.Gameplay.Interactions;
using Sims3.Gameplay.Interfaces;
using Sims3.SimIFace;

namespace Atlas
{
    public static class ReBorn
    {
        const int kMovedMax = 64, kLines = 5;
        static readonly ReBornCore.Session sSession = new ReBornCore.Session();
        static readonly List<IGameObject> sMoved = new List<IGameObject>();   // inventory moves whose lot is asked again at the next poll
        static readonly List<EventListener> sListeners = new List<EventListener>();
        static readonly PredictCore.Limiter sLim = new PredictCore.Limiter();
        static bool sStarted, sHooked, sThrew;
        static ulong sTickUs;

        static void Say(string line) { PagedLots.Say(line); }

        // 0 off, 1 strict, 2 this session's touches only
        internal static int Mode()
        {
            if (!AtlasNative.Has(AtlasNative.kStream) || !AtlasNative.Has(AtlasNative.kP1)) return 0;   // never call a missing internal call (AtlasNative.cs)
            try
            {
                int m = Native.StreamCfg(17);   // an older atlas.asi answers -1
                if (m != 1 && m != 2) return 0;
                if (!sStarted) { sStarted = true; Say("atlas:reborn script on version " + ReBornCore.kVersion + " ReBorn=" + m + " p1=" + Native.Version()); }
                return m;
            }
            catch (Exception) { return 0; }
        }
        public static bool On() { return Mode() != 0; }

        // 0 = clean (ReBornCore touch bits)
        public static int Mask(ulong lot) { return sSession.Mask(lot); }

        static void Touch(Lot lot, int kind) { if (lot != null && !lot.IsWorldLot) sSession.Touch(lot.LotId, kind); }
        static void TouchObject(IGameObject o, int kind) { if (o != null && !o.HasBeenDestroyed) Touch(o.LotCurrent, kind); }

        static void AllDirty(string why, Exception e)
        {
            sSession.Touch(0, ReBornCore.kLotUnknown);
            if (sThrew) return;
            sThrew = true;
            Say("atlas:reborn every-lot-dirty " + why + (e == null ? "" : " threw " + e.GetType().Name) + " (unknown counts as household; no lot re-borns this session)");
        }

        // from the P1 poll task: the hooks once per world, the poll once a second
        public static void Tick()
        {
            if (!AtlasNative.Has(AtlasNative.kStream) || !AtlasNative.Has(AtlasNative.kP1) || !On()) return;   // never call a missing internal call (icall-guard-check)
            if (!sHooked) Hook();
            ulong now = Native.Micros();
            if (sTickUs != 0 && now - sTickUs < 1000000) return;
            sTickUs = now;
            try { Poll(); } catch (Exception e) { AllDirty("the poll", e); }
        }

        static void Poll()
        {
            // shortcut: any time in Edit Town makes every lot dirty for the session, upgrade by reading which lot Edit Town edits
            if (GameStates.IsEditTownState) sSession.Touch(0, ReBornCore.kBuildBuy);
            else if (GameStates.IsBuildBuyLikeState) BuildBuy();
            foreach (IGameObject o in sMoved) TouchObject(o, ReBornCore.kObject);
            sMoved.Clear();
            Household hh = Household.ActiveHousehold;
            Sim selected = Sim.ActiveActor;
            Touch(LotManager.ActiveLot, ReBornCore.kPurchase);
            if (hh != null)
            {
                Touch(hh.LotHome, ReBornCore.kPurchase);
                foreach (Sims3.UI.IPropertyData p in hh.RealEstateManager.AllProperties) if (p != null && p.LotId != 0) sSession.Touch(p.LotId, ReBornCore.kPurchase);
            }
            foreach (Sim sim in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (sim == null || sim.HasBeenDestroyed) continue;
                bool known = sim.SimDescription != null && sim.Household != null;   // with no active household no Sim is in it
                if (!ReBornCore.HouseholdScope(known, known && hh != null && sim.Household == hh, sim == selected)) continue;
                Touch(sim.LotCurrent, ReBornCore.kSimOnLot);
                if (sim.Posture != null) TouchObject(sim.Posture.Container, ReBornCore.kInteraction);
                if (sim.InteractionQueue == null) continue;
                foreach (InteractionInstance i in sim.InteractionQueue.InteractionList) if (i != null) TouchObject(i.Target, ReBornCore.kInteraction);
            }
        }

        static void BuildBuy()
        {
            Lot lot = LotManager.ActiveLot;   // locked to the lot being edited while the mode is up
            if (lot == null || lot.IsWorldLot) sSession.Touch(0, ReBornCore.kBuildBuy); else sSession.Touch(lot.LotId, ReBornCore.kBuildBuy);
        }

        static void Hook()
        {
            sHooked = true;
            try
            {
                LotManager.EnteringBuildBuyMode -= OnBuildBuy;   // a static event: it outlives the world
                LotManager.EnteringBuildBuyMode += OnBuildBuy;
                sListeners.Add(EventTracker.AddListener(EventTypeId.kBoughtObject, OnBought));
                sListeners.Add(EventTracker.AddListener(EventTypeId.kBoughtObjectInEditTownMode, OnBought));
                sListeners.Add(EventTracker.AddListener(EventTypeId.kInventoryObjectAdded, OnInventory));
                sListeners.Add(EventTracker.AddListener(EventTypeId.kInventoryObjectRemoved, OnInventory));
            }
            catch (Exception e) { AllDirty("the event hooks", e); }
        }

        static void OnBuildBuy()
        {
            try { if (On()) BuildBuy(); } catch (Exception e) { AllDirty("the build mode hook", e); }
        }

        static ListenerAction OnBought(Event e)
        {
            try { if (e != null) TouchObject(e.TargetObject, ReBornCore.kPurchase); } catch (Exception x) { AllDirty("the purchase hook", x); }
            return ListenerAction.Keep;
        }

        static ListenerAction OnInventory(Event e)
        {
            try
            {
                if (e == null || e.TargetObject == null) return ListenerAction.Keep;
                Sim sim = e.Actor as Sim;
                Household hh = Household.ActiveHousehold;
                bool known = sim != null && sim.SimDescription != null && sim.Household != null;
                if (!ReBornCore.HouseholdScope(known, known && hh != null && sim.Household == hh, sim != null && sim == Sim.ActiveActor)) return ListenerAction.Keep;
                TouchObject(e.TargetObject, ReBornCore.kObject);
                if (sim != null) Touch(sim.LotCurrent, ReBornCore.kObject);
                if (sMoved.Count < kMovedMax) sMoved.Add(e.TargetObject);   // placed after the event: asked again at the next poll
                else sSession.Touch(0, ReBornCore.kObject);
            }
            catch (Exception x) { AllDirty("the inventory hook", x); }
            return ListenerAction.Keep;
        }

        // BornMark op 5 (P1 version 5): 1 = born takes the lot and this session loaded the world file, 2 = it takes the
        // lot and the session loaded a save, below 0 = why not (born.inl BornAgainWhy). commit false = ask only.
        static int Ask(ulong lot, bool commit)
        {
            if (!AtlasNative.Has(AtlasNative.kBorn) || !AtlasNative.Has(AtlasNative.kP1)) return -1;   // never call a missing internal call (icall-guard-check)
            try { return Native.Version() >= 5 ? Native.BornMark(5, lot, commit ? 1u : 0u, 0, 0) : -1; } catch (Exception) { return -1; }
        }

        // May this lot come back re-born (ReBornCore.kMay = yes)? Also asked before a page-out: the lot may still be full.
        public static int May(ulong lot)
        {
            int mode = Mode();
            int born = mode == 0 ? -1 : Ask(lot, false);
            return ReBornCore.May(mode != 0, born > 0, sSession.Mask(lot), born == 1 || sSession.IsFromWorld(lot), mode == 2);
        }

        // Born.PageIn passed: the lot's objects are the world file's
        internal static void FromWorld(ulong lot) { sSession.FromWorld(lot); }

        // A lot P1 dropped (its current cycle or a parked one) goes back to born: the page and the kept contents are given
        // up, born pages the lot in from the world file on approach and lists it in the save manifest, so a save writes
        // it as world-file state. What NPCs changed on it is lost (accepted, decision of 2026-12-04). False = nothing
        // changed, the lot stays P1's. loaderHasIt: loader A is paging the lot in (the save gate knows); never taken then.
        public static bool Do(ulong lot, string why) { return Do(lot, why, false); }
        internal static bool Do(ulong lot, string why, bool loaderHasIt)
        {
            if (!AtlasNative.Has(AtlasNative.kBorn)) return false;   // never call a missing internal call (icall-guard-check)
            if (!On()) return false;   // off: no line, nothing counted (a caller need not ask On() first)
            int may = May(lot);
            string no = may != ReBornCore.kMay ? ReBornCore.kWhy[may] + (may == ReBornCore.kDirty ? " (" + ReBornCore.Names(sSession.Mask(lot)) + ")" : "")
                : !ReBornCore.Take(may, loaderHasIt) ? "loader A is paging the lot in" : PagedLots.GiveUpRefusal(lot);
            int born = no == null ? Ask(lot, true) : 0;
            if (no == null && born <= 0) no = "born refused the lot (" + born + ")";
            if (no != null)
            {
                sSession.Refused(may);
                if (sLim.Take("refused", kLines)) Say("atlas:reborn refused lot=0x" + lot.ToString("X16") + " for=" + why + ": " + no + " (" + sSession.Counters() + ")");
                return false;
            }
            int objects; uint census;
            int kept = PagedLots.GiveUp(lot, out objects, out census);
            uint wantN = Native.BornExpect(lot, 0), wantC = Native.BornExpect(lot, 1);   // the lot is in born's set now
            bool changed = objects != (int)wantN || census != wantC;
            sSession.Done(changed);
            Say("atlas:reborn done lot=0x" + lot.ToString("X16") + " for=" + why + " objects=" + objects + " vanilla=" + wantN + " kept-destroyed=" + kept
                + " npc-state=" + (changed ? "lost" : "census-equal") + " accepted: the lot is an empty born lot (" + sSession.Counters() + ")");
            return true;
        }

        static string Status() { return sSession.Counters() + " dirty-lots=" + sSession.Lots + " every-lot=" + ReBornCore.Names(sSession.All); }

        // probe commands (PagedLots.Command): "reborn status"; "reborn <lot>" re-borns a dropped lot, or says whether a
        // lot that is not dropped may
        public static string Command(string[] w)
        {
            if (!On()) return "p1: RESULT REFUSED reborn is off ([Stream] ReBorn=1 with [PagedLots] Probe=1 and BornPaged=1)";
            string what = w.Length > 1 ? w[1] : "status";
            if (what == "status") return "p1: RESULT PASS reborn " + Status();
            bool hex = what.StartsWith("0x") || what.StartsWith("0X");
            ulong id;
            if (!ulong.TryParse(hex ? what.Substring(2) : what, hex ? System.Globalization.NumberStyles.HexNumber : System.Globalization.NumberStyles.None, null, out id) || id == 0)
                return "p1: RESULT FAIL reborn: unknown lot '" + what + "'";
            int may = May(id);
            string tail = "reborn lot=0x" + id.ToString("X16") + " may=" + ReBornCore.kWhy[may] + " touched=" + ReBornCore.Names(sSession.Mask(id));
            if (!PagedLots.IsDropped(id)) return "p1: RESULT " + (may == ReBornCore.kMay ? "PASS " : "REFUSED ") + tail + " (not dropped: asked only)";
            return "p1: RESULT " + (Do(id, "command") ? "PASS " : "REFUSED ") + tail;
        }

        // from Born.WorldQuit: the record names the closed world's lots
        public static void WorldQuit()
        {
            foreach (EventListener l in sListeners) try { if (l != null) EventTracker.RemoveListener(l); } catch (Exception) { }
            sListeners.Clear(); sMoved.Clear();
            try { LotManager.EnteringBuildBuyMode -= OnBuildBuy; } catch (Exception) { }
            if (sStarted) Say("atlas:reborn world-quit " + Status());
            sSession.WorldQuit(); sLim.Clear(); sHooked = false; sThrew = false; sTickUs = 0;
        }
    }
}
