// Re-cloud on demand, game half (docs/071 layer 2; rules in RecloudCore.cs). Idle unless atlas.asi runs with
// [PagedLots] Probe=1 and [Stream] Recloud=1 (Native.StreamCfg(10) is then 1); off, nothing here runs.
//
// Once a second, from the P1 poll task: a trigger (the probe command "recloud <lot|auto>", memory under [Stream]
// TriggerMB with Retain=1, or RecloudFarM) picks one loaded lot the never-list allows and pages it out with P1's own
// "out" and "drop" (no second copy of the page-out: every P1 refusal applies, and P1 is the authority for objects in
// use and open interactions). The pick: P1's own refusal (PagedLots.Refusal, one walk of the household's references
// per scan) is asked for the best kAsk lots (kAskTest for a test), and the first lot it allows goes out; "out" and
// "drop" then ask P1 again. A refused lot waits longer after each refusal (RecloudCore.Session). For every lot that is out, the page-in rule is asked every second: a household, selected
// or unknown-scope Sim or the camera inside FarM, a Sim on the lot, the lot becoming active or a household lot, any
// unread fact, or a refused save brings it back through P1's "loadA" (EA's path "in" when loader A refuses), then
// "verify" compares the census. A failed step or a census difference damages the P1 session (saves are refused by the
// save guard) and turns re-cloud off for the session.
//
// Several lots out ([Stream] RecloudMax, default 1): P1 describes one cycle, so before the next page-out the dropped
// cycle is parked (PagedLots.Park) and resumed for its page-in (PagedLots.Resume). One lot pages in per second, a
// household reason first. A second lot goes out only while no rebase can run.
//
// Household rule: nothing here touches a Sim, its route or its queue. A lot near a household, selected or unknown-scope
// Sim is never paged out and comes back before such a Sim is within FarM. [Experimental] HouseholdToo has no effect.
// Saves: a lot's page is session data, so the gate "p1-dropped" refuses a save while any lot is out and this file pages
// every lot in after the refusal, then holds re-cloud for a minute; nothing goes into the .sims3.
// shortcut: lot size is its object count (no page bytes measured yet) and every lot starts with idle time 0.
//
// Leaks: the last-near map, the out list, the back-off maps and the line limiter (a key per refused lot) are dropped at
// world quit (WorldQuit, from Born.WorldQuit).
using System;
using System.Collections.Generic;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.SimIFace;

namespace Atlas
{
    public static class Recloud
    {
        const int kLines = 5, kScanMs = 5000, kRefusedScanMs = 30000, kSaveHoldMs = 60000;
        const int kAsk = 16, kAskTest = 64, kLinesPerLot = 2;   // lots P1 is asked for in one scan; refused lines per lot and session
        const float kOutFactor = 1.5f;   // page-out distance = FarM x this; page-in distance = FarM (RecloudCore.Hysteresis)
        static readonly RecloudCore.Session sSession = new RecloudCore.Session();
        static readonly PredictCore.Retention sRetain = new PredictCore.Retention();
        static readonly PredictCore.Limiter sLim = new PredictCore.Limiter();
        static readonly Dictionary<ulong, long> sNear = new Dictionary<ulong, long>();
        static readonly List<ulong> sOut = new List<ulong>();   // our lots that are out, oldest first (one current in P1, the rest parked)
        static bool sStarted, sTestIn, sGaveUp;
        static ulong sTestLot;           // a lot a test asked for (ulong.MaxValue = auto)
        static int sTrigger, sSeenRefused, sHeadroom = -1, sInByOther, sScans;
        static ulong sTickUs, sScanUs, sHeadroomUs;

        static void Say(string line) { PagedLots.Say(line); }

        public static bool On()
        {
            if (!AtlasNative.Has(AtlasNative.kStream) || !AtlasNative.Has(AtlasNative.kP1)) return false;   // never call a missing internal call (AtlasNative.cs)
            try
            {
                if (Native.StreamCfg(10) != 1) return false;
                if (!sStarted)
                {
                    sStarted = true;
                    sRetain.TriggerMB = Native.StreamCfg(8); sRetain.ResumeMB = Native.StreamCfg(9);
                    Say("atlas:recloud script on version " + RecloudCore.kVersion + " FarM=" + Native.FarM() + " outM=" + Native.FarM() * kOutFactor + " RecloudFarM=" + Native.StreamCfg(11)
                        + " Retain=" + Native.StreamCfg(7) + " TriggerMB=" + sRetain.TriggerMB + " ResumeMB=" + sRetain.ResumeMB + " RecloudMax=" + Max() + " p1=" + Native.Version());
                }
                return true;
            }
            catch (Exception) { return false; }
        }

        // lots out at once: [Stream] RecloudMax (StreamCfg 15; an older atlas.asi answers -1), one without P1 version 4
        static int Max()
        {
            if (!AtlasNative.Has(AtlasNative.kStream) || !AtlasNative.Has(AtlasNative.kP1)) return 1;   // never call a missing internal call (icall-guard-check)
            return Native.Version() >= 4 ? Math.Max(1, Native.StreamCfg(15)) : 1;
        }

        // probe commands (PagedLots.Command): "recloud <lot|auto>", "recloud in", "recloud status"
        public static string Command(string[] w)
        {
            if (!On()) return "p1: RESULT REFUSED recloud is off ([Stream] Recloud=1 with [PagedLots] Probe=1)";
            string what = w.Length > 1 ? w[1] : "status";
            if (what == "status") return "p1: RESULT PASS recloud " + Status();
            if (what == "in") { sTestIn = true; return "p1: RESULT PASS recloud in queued out=" + sOut.Count; }
            if (sSession.Off) return "p1: RESULT REFUSED recloud is off for the session: " + sSession.OffWhy;
            ulong id = ulong.MaxValue;
            if (what != "auto")
            {
                bool hex = what.StartsWith("0x") || what.StartsWith("0X");
                if (!ulong.TryParse(hex ? what.Substring(2) : what, hex ? System.Globalization.NumberStyles.HexNumber : System.Globalization.NumberStyles.None, null, out id) || id == 0)
                    return "p1: RESULT FAIL recloud: unknown lot '" + what + "'";
            }
            sTestLot = id;
            return "p1: RESULT PASS recloud queued " + (id == ulong.MaxValue ? "auto" : "lot=0x" + id.ToString("X16"));
        }

        static string Status()
        {
            return "out=" + sOut.Count + " parked=" + PagedLots.ParkedCount + " outs=" + sSession.Outs + " ins=" + sSession.Ins + " roundtrips=" + sSession.RoundTrips + " refused=" + sSession.Refused
                + " failed=" + sSession.Failed + " in-retries=" + sSession.InRetries + " in-by-other=" + sInByOther + " scans=" + sScans + " near=" + sNear.Count + " backoff=" + sSession.BackOffCount
                + (sSession.Off ? " off=" + sSession.OffWhy : "");
        }

        // household, selected and unknown-scope Sims' positions; false when the household is unknown or a Sim is unreadable
        static bool Viewers(List<Vector3> into)
        {
            try
            {
                Household hh = Household.ActiveHousehold;
                Sim selected = Sim.ActiveActor;
                if (hh == null || selected == null) return false;
                foreach (Sim sim in Sims3.Gameplay.Queries.GetObjects<Sim>())
                {
                    if (sim == null || sim.HasBeenDestroyed) continue;
                    if (sim != selected && sim.SimDescription != null && sim.Household != null && sim.Household != hh) continue;
                    into.Add(sim.Position);
                    HouseboatGuard.AddShown(sim, into);   // HB-0 (docs/057): a Sim on a houseboat is where its boat is shown
                }
                return into.Count > 0;
            }
            catch (Exception) { return false; }
        }

        static RecloudCore.Lot Facts(Lot lot, List<Vector3> viewers, bool viewersKnown, Dictionary<ulong, bool> born, long nowMs, float outM)
        {
            RecloudCore.Lot f = new RecloudCore.Lot();
            if (!AtlasNative.Has(AtlasNative.kP1)) return f;   // never call a missing internal call (icall-guard-check)
            try
            {
                f.Id = lot.LotId;
                f.Loaded = !born.ContainsKey(f.Id) && PagedLots.OutLot() != f.Id && !PagedLots.IsParked(f.Id) && !lot.IsWorldLot;
                f.ActiveLot = lot == LotManager.ActiveLot || lot == LotManager.ActiveLotPending;
                f.HouseholdLot = !f.ActiveLot && PagedLots.HouseholdRefusal(lot) != null;   // home, property, a household lives here, household unknown
                f.Sims = lot.GetSimsCount();
                float near = float.MaxValue;
                foreach (Vector3 p in viewers) near = Math.Min(near, PagedLots.Dist(p, lot));
                f.NearM = viewersKnown ? near : float.NaN;
                f.CameraM = PagedLots.Dist(CameraController.GetTarget(), lot);
                f.AddrMB = Math.Max(0, Native.LotCount(f.Id));
                long last;
                if (f.NearM < outM || f.CameraM < outM || !sNear.TryGetValue(f.Id, out last)) sNear[f.Id] = last = nowMs;
                f.LastNearMs = last;
                f.Known = viewersKnown;
            }
            catch (Exception) { f.Known = false; }
            return f;
        }

        static Dictionary<ulong, bool> BornPending()
        {
            Dictionary<ulong, bool> born = new Dictionary<ulong, bool>();
            if (!AtlasNative.Has(AtlasNative.kBorn)) return born;
            try { int n = Native.BornCount(); for (int i = 0; i < n; i++) born[Native.BornId(i)] = true; } catch (Exception) { }
            return born;
        }

        // memory tight: the retention watermarks on the largest free block (docs/050 §13), asked every 2 s at most
        static bool MemoryTight(ulong nowUs)
        {
            if (!AtlasNative.Has(AtlasNative.kStream) || Native.StreamCfg(7) != 1) return false;
            if (sHeadroom < 0 || nowUs - sHeadroomUs >= 2000000)
            {
                sHeadroom = Native.StreamHeadroom(); sHeadroomUs = nowUs;
                bool was = sRetain.Demoting;
                sRetain.Demote(new List<PredictCore.Item>(), sHeadroom, (long)(nowUs / 1000));
                if (was != sRetain.Demoting) Say("atlas:recloud memory " + (sRetain.Demoting ? "pressure" : "clear") + " largest-free=" + sHeadroom + " MB trigger=" + sRetain.TriggerMB + " resume=" + sRetain.ResumeMB);
            }
            return sRetain.Demoting;
        }

        // from the P1 poll task, after Born.Tick
        public static void Tick()
        {
            if (!AtlasNative.Has(AtlasNative.kStream) || !AtlasNative.Has(AtlasNative.kP1) || !On()) return;   // never call a missing internal call (icall-guard-check)
            ulong nowUs = Native.Micros();
            if (sTickUs != 0 && nowUs - sTickUs < 1000000) return;
            sTickUs = nowUs;
            long nowMs = (long)(nowUs / 1000);
            float inM = Native.FarM(), outM = inM * kOutFactor;
            if (sOut.Count > 0 && InPass(nowUs, nowMs, inM, outM)) return;   // a page-in ran or is owed: no page-out this tick
            if (sSession.Off || PagedLots.Damaged) return;
            if (!RecloudCore.MayAdd(sOut.Count, Max(), AtlasNative.Has(AtlasNative.kRebase))) return;
            ulong cur = PagedLots.OutLot();
            if (cur != 0 && (PagedLots.DroppedLot() != cur || !sOut.Contains(cur))) return;   // P1's page is the probe's own, or not dropped yet
            if (!RecloudCore.Hysteresis(inM, outM) || !Predict.Allowed()) return;             // live, unpaused, no CAS, no build mode, no rebase
            bool test = sTestLot != 0, memory = !test && MemoryTight(nowUs);
            float farOut = Math.Max(Native.StreamCfg(11), 0);
            if (farOut > 0f && farOut < outM) farOut = outM;
            if (!test && !memory && farOut <= 0f) return;
            if (!test && nowUs < sScanUs) return;
            sScanUs = nowUs + (ulong)kScanMs * 1000; sScans++;
            List<Vector3> viewers = new List<Vector3>();
            bool known = Viewers(viewers);
            Dictionary<ulong, bool> born = BornPending();
            List<RecloudCore.Lot> lots = new List<RecloudCore.Lot>();
            ulong asked = sTestLot;
            sTestLot = 0;
            foreach (Lot lot in LotManager.AllLots)
            {
                if (lot == null || lot.IsWorldLot || (asked != 0 && asked != ulong.MaxValue && lot.LotId != asked)) continue;
                RecloudCore.Lot f = Facts(lot, viewers, known, born, nowMs, outM);
                if (sSession.BackedOff(f.Id, nowMs) && !test) continue;
                if (test || RecloudCore.Trigger(f, false, memory, farOut) != RecloudCore.kNoTrigger) lots.Add(f);
            }
            List<RecloudCore.Lot> order = RecloudCore.Order(lots, outM, nowMs);
            if (order.Count == 0)
            {
                if (test) Say("atlas:recloud test-refused " + (lots.Count == 1 ? "lot=0x" + lots[0].Id.ToString("X16") + " never=" + RecloudCore.kNever[RecloudCore.Never(lots[0], outM)] : "no lot may re-cloud (" + lots.Count + " seen)"));
                return;
            }
            // P1's refusal for the best lots. A walk that throws refuses the scan (unknown scope).
            string trig = RecloudCore.kTriggers[RecloudCore.Trigger(order[0], test, memory, farOut)];   // one trigger per scan
            RecloudCore.Lot pick = null;
            try
            {
                PagedLots.Scope scope = PagedLots.BuildScope();
                pick = RecloudCore.Pick(order, test ? kAskTest : kAsk, delegate(RecloudCore.Lot c)
                {
                    string why = PagedLots.Refusal(PagedLots.FindLot(c.Id), scope);
                    if (why != null && sLim.Take("refused:" + c.Id, kLinesPerLot)) Say("atlas:recloud refused lot=0x" + c.Id.ToString("X16") + " why=" + trig + ": " + why);
                    return why;
                }, sSession, nowMs);
            }
            catch (MissingMethodException) { throw; }
            catch (Exception) { pick = null; }
            if (pick == null)
            {
                sScanUs = nowUs + (ulong)kRefusedScanMs * 1000;   // P1's refusal walks the household's references: not every scan
                if (test) Say("atlas:recloud test-refused P1 refused the best " + Math.Min(order.Count, kAskTest) + " of " + order.Count + " lots that may re-cloud");
                return;
            }
            if (cur != 0 && !PagedLots.Park()) return;   // our dropped cycle makes room for the next page-out
            sTrigger = RecloudCore.Trigger(pick, test, memory, farOut);
            string r = PagedLots.Run(PagedLots.kCmdOut, pick.Id);
            if (sSession.Result(RecloudCore.kStepOut, pick.Id, r, nowMs))
            {
                r = PagedLots.Run(PagedLots.kCmdDrop, 0);
                if (sSession.Result(RecloudCore.kStepDrop, pick.Id, r, nowMs))
                {
                    if (sOut.Count == 0) { sSeenRefused = PagedLots.sDropRefused; sTestIn = false; sGaveUp = false; }
                    sOut.Add(pick.Id);
                    if (sLim.Take("out", kLines)) Say("atlas:recloud out lot=0x" + pick.Id.ToString("X16") + " why=" + RecloudCore.kTriggers[sTrigger] + " objects=" + (int)pick.AddrMB + " near=" + pick.NearM.ToString("F0") + " camera=" + pick.CameraM.ToString("F0") + " candidates=" + order.Count + " out=" + sOut.Count);
                    return;
                }
                PagedLots.AbandonWritten();   // the drop was refused: the lot is untouched, the written page is not needed
            }
            sScanUs = nowUs + (ulong)kRefusedScanMs * 1000;
            if (sSession.Off) Say("atlas:recloud off for the session: " + sSession.OffWhy + " (" + r + ")");
            else if (sLim.Take("refused", kLines)) Say("atlas:recloud refused lot=0x" + pick.Id.ToString("X16") + " why=" + RecloudCore.kTriggers[sTrigger] + ": " + r);
        }

        // Our lots that are out: ask the page-in rule for each, page one in. True = nothing else this tick.
        static bool InPass(ulong nowUs, long nowMs, float inM, float outM)
        {
            for (int i = sOut.Count - 1; i >= 0; i--)
            {
                if (PagedLots.DroppedLot() == sOut[i] || PagedLots.IsParked(sOut[i])) continue;
                // paged in by someone else (route-aware priority page-in, a harness command) or the world closed
                sInByOther++;
                Say("atlas:recloud in-by-other lot=0x" + sOut[i].ToString("X16") + " (P1 stage changed outside re-cloud; no verify here)");
                sOut.RemoveAt(i);
            }
            if (sOut.Count == 0) return false;
            if (PagedLots.Damaged)
            {
                if (!sGaveUp) { sGaveUp = true; Say("atlas:recloud gave-up out=" + sOut.Count + " the P1 session is damaged: the lots stay out, saves are refused, restart the game"); }
                return true;
            }
            List<Vector3> viewers = new List<Vector3>();
            bool known = Viewers(viewers), saveWanted = PagedLots.sDropRefused != sSeenRefused;
            Dictionary<ulong, bool> none = new Dictionary<ulong, bool>();
            int[] whys = new int[sOut.Count];
            for (int i = 0; i < sOut.Count; i++)
            {
                Lot lot = PagedLots.FindLot(sOut[i]);
                whys[i] = RecloudCore.PageIn(lot == null ? null : Facts(lot, viewers, known, none, nowMs, outM), inM, saveWanted, sTestIn);
            }
            int at = RecloudCore.First(whys);
            if (at < 0) return false;
            ulong id = sOut[at]; int why = whys[at];
            // a save is starting: no page-in under it (EA would write objects before their init); the gate refuses it
            bool saving;
            try { saving = Sims3.Gameplay.UI.Responder.Instance.OptionsModel.SaveGameInProgress; } catch (Exception) { saving = true; }
            if (saving) return true;
            string r;
            if (PagedLots.DroppedLot() != id)
            {
                // the lot is parked: P1's current cycle makes room, then this one comes back as the current cycle
                ulong cur = PagedLots.DroppedLot();
                if (cur != 0 && (!sOut.Contains(cur) || !PagedLots.Park())) return true;   // the probe's own lot is never parked from here: wait for it
                r = PagedLots.Resume(id);
                if (RecloudCore.Classify(r) != RecloudCore.kPass)
                {
                    sSession.InRetries++;
                    if (sLim.Take("in-retry", kLines)) Say("atlas:recloud in-retry lot=0x" + id.ToString("X16") + " why=" + RecloudCore.kIns[why] + ": " + r);
                    return true;
                }
            }
            r = PagedLots.Run(PagedLots.kCmdLoadA, 0);   // loader A or EA's path, sliced
            if (RecloudCore.Classify(r) == RecloudCore.kRefused && PagedLots.DroppedLot() == id) r = PagedLots.Run(PagedLots.kCmdIn, 0);   // loader A's household rule: EA's path at once
            if (!sSession.Result(RecloudCore.kStepIn, id, r, nowMs))
            {
                if (sSession.Off) Say("atlas:recloud off for the session: " + sSession.OffWhy + " lot=0x" + id.ToString("X16") + " (" + r + ")");
                else if (sLim.Take("in-retry", kLines)) Say("atlas:recloud in-retry lot=0x" + id.ToString("X16") + " why=" + RecloudCore.kIns[why] + ": " + r);
                if (PagedLots.DroppedLot() != id) sOut.Remove(id);   // a failed page-in moved the stage: P1's damage flag owns the session now
                return true;
            }
            sOut.Remove(id);
            if (sOut.Count == 0) { sTestIn = false; sSeenRefused = PagedLots.sDropRefused; }
            if (why == RecloudCore.kInSave) sScanUs = nowUs + (ulong)kSaveHoldMs * 1000;   // the player saves again: no new page-out under that save
            r = PagedLots.Run(PagedLots.kCmdVerify, 0);
            if (sSession.Result(RecloudCore.kStepVerify, id, r, nowMs))
            {
                if (sLim.Take("roundtrip", kLines)) Say("atlas:recloud roundtrip lot=0x" + id.ToString("X16") + " PASS why=" + RecloudCore.kIns[why] + " (" + sSession.RoundTrips + " this session, " + sOut.Count + " still out)");
                return true;
            }
            Say("atlas:recloud roundtrip lot=0x" + id.ToString("X16") + " FAIL why=" + RecloudCore.kIns[why] + ": " + r + "; re-cloud is off for the session");
            PagedLots.Damage("re-cloud round trip: the lot's census differs after page-in");
            return true;
        }

        // from Born.WorldQuit: P1 abandons every page that is out (PagedLots.WorldQuit), the maps hold the closed world's lot ids
        public static void WorldQuit()
        {
            if (sStarted) Say("atlas:recloud world-quit " + Status());
            sOut.Clear(); sTestLot = 0; sTestIn = false; sGaveUp = false; sScanUs = 0; sTickUs = 0; sHeadroom = -1;
            sNear.Clear(); sSession.WorldQuit(); sLim.Clear();
        }
    }
}
