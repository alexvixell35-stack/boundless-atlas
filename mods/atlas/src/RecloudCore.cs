using System;
using System.Collections.Generic;

namespace Atlas
{
    // Re-cloud on demand, pure part (docs/071 layer 2; game half Recloud.cs). A loaded lot is paged back out under fog
    // through P1's page-out and pages in again on approach. This file holds the rules only: which lot is never
    // re-clouded, what triggers a re-cloud, the order, when a clouded lot comes back, and the session latch.
    // Offline-tested with mutation runs (tools/selftest/recloud).
    //
    // Household rule: a household lot, the active lot, a lot with a Sim on it, a lot near a household, selected or
    // unknown-scope Sim, and a lot with any unread fact are never re-clouded; a clouded lot comes back as soon as one
    // of these would hold. Unknown counts as household. No world size is used: distances only.
    public static class RecloudCore
    {
        public const int kVersion = 2;   // 2: P1 is asked for several lots per scan, a refused lot waits longer each time

        // why a lot is never re-clouded; kMay = it may
        public const int kMay = 0, kUnknown = 1, kNotLoaded = 2, kHouseholdLot = 3, kActiveLot = 4, kHasSims = 5, kNearHousehold = 6,
                         kInUse = 7, kOpenInteraction = 8, kInView = 9;
        public static readonly string[] kNever = { "may", "unknown-scope", "not-loaded", "household-lot", "active-lot", "has-sims", "near-household",
                                                   "in-use", "open-interaction", "in-view" };

        public sealed class Lot
        {
            public ulong Id;
            public bool Known;                 // every fact below was read; false = unknown scope
            public bool Loaded;                // contents resident (not born-pending, not paged)
            public bool HouseholdLot;          // a household lives here, or home or property of the active household
            public bool ActiveLot;             // active or pending active lot
            public int Sims;                   // Sims on the lot, any scope; negative = unreadable
            public float NearM = float.NaN;    // metres to the nearest household, selected or unknown-scope Sim; NaN = unreadable
            public float CameraM = float.NaN;  // metres to the camera target; NaN = unreadable
            public int InUse, OpenInteractions; // objects in use, interactions on the lot's objects; negative = unreadable
            public float AddrMB, RestoreS;     // address space a page-out returns; loader seconds to page in again
            public long LastNearMs;            // a household Sim or the camera was last inside outM
        }

        // docs/071 "Never re-cloud". outM: no household Sim and no camera nearer than this.
        public static int Never(Lot l, float outM)
        {
            if (l == null || !l.Known) return kUnknown;
            if (!l.Loaded) return kNotLoaded;
            if (l.HouseholdLot) return kHouseholdLot;
            if (l.ActiveLot) return kActiveLot;
            if (l.Sims != 0) return kHasSims;
            if (float.IsNaN(l.NearM) || float.IsNaN(l.CameraM) || float.IsNaN(outM)) return kUnknown;
            if (l.NearM < outM) return kNearHousehold;
            if (l.InUse != 0) return kInUse;
            if (l.OpenInteractions != 0) return kOpenInteraction;
            if (l.CameraM < outM) return kInView;
            return kMay;
        }

        // what asks for a re-cloud (docs/071: a test asks, memory tight, household far away)
        public const int kNoTrigger = 0, kTest = 1, kMemory = 2, kFar = 3;
        public static readonly string[] kTriggers = { "none", "test", "memory", "far" };

        // farOutM: 0 = the "household far away" trigger is off
        public static int Trigger(Lot l, bool test, bool memoryTight, float farOutM)
        {
            if (test) return kTest;
            if (memoryTight) return kMemory;
            if (farOutM > 0f && l != null && l.NearM >= farOutM && l.CameraM >= farOutM) return kFar;   // NaN fails both
            return kNoTrigger;
        }

        // address space per loader second to restore, times the minutes since anyone was near (+1): larger goes first
        public static double Score(Lot l, long nowMs)
        {
            double age = Math.Max(0, nowMs - l.LastNearMs) / 60000.0;
            return Math.Max(0f, l.AddrMB) / (1.0 + Math.Max(0f, l.RestoreS)) * (1.0 + age);
        }

        // P1's own check for one lot: null = it may page out, else the reason it is refused
        public delegate string Why(Lot l);

        // The lot to page out: P1 is asked for the lots of the order, best first, at most `ask` of them in one scan, and
        // the first it allows is the pick. A refused lot is counted and backed off like a refused page-out. null = P1
        // refused every lot asked. (One lot per scan let the best two lots take every scan in turn: Session.)
        public static Lot Pick(IList<Lot> order, int ask, Why why, Session s, long nowMs)
        {
            for (int i = 0; i < order.Count && i < ask; i++)
            {
                string r = why(order[i]);
                if (r == null) return order[i];
                s.Result(kStepOut, order[i].Id, "REFUSED " + r, nowMs);
            }
            return null;
        }

        // the lots that may re-cloud now, best first (ties by lot id, so the order is stable)
        public static List<Lot> Order(List<Lot> lots, float outM, long nowMs)
        {
            List<Lot> r = lots.FindAll(delegate(Lot l) { return Never(l, outM) == kMay; });
            r.Sort(delegate(Lot a, Lot b)
            {
                double sa = Score(a, nowMs), sb = Score(b, nowMs);
                return sa != sb ? sb.CompareTo(sa) : a.Id.CompareTo(b.Id);
            });
            return r;
        }

        // when a clouded lot pages in again; kStay = it stays clouded
        public const int kStay = 0, kInUnknown = 1, kInHouseholdLot = 2, kInActiveLot = 3, kInSims = 4, kInApproach = 5, kInCamera = 6,
                         kInSave = 7, kInTest = 8;
        public static readonly string[] kIns = { "stay", "unknown-scope", "household-lot", "active-lot", "sims-on-lot", "household-approach",
                                                 "camera-approach", "save-wanted", "test" };

        // inM: a household Sim or the camera nearer than this brings the lot back. inM <= outM (Hysteresis) keeps a lot
        // from cycling at the border.
        public static int PageIn(Lot l, float inM, bool saveWanted, bool test)
        {
            if (l == null || !l.Known) return kInUnknown;
            if (l.HouseholdLot) return kInHouseholdLot;
            if (l.ActiveLot) return kInActiveLot;
            if (l.Sims != 0) return kInSims;
            if (float.IsNaN(l.NearM) || float.IsNaN(l.CameraM) || float.IsNaN(inM)) return kInUnknown;
            if (l.NearM < inM) return kInApproach;
            if (l.CameraM < inM) return kInCamera;
            if (saveWanted) return kInSave;
            if (test) return kInTest;
            return kStay;
        }

        public static bool Hysteresis(float inM, float outM) { return inM > 0f && outM >= inM; }

        // Several lots out (PagedLots.Park / Resume). One pages in per tick: a household reason first, then the
        // camera, then a save or a test; among equals the one out longest (the earlier index).
        public static int InRank(int why) { return why == kStay ? int.MaxValue : why <= kInApproach ? 0 : why == kInCamera ? 1 : 2; }

        // index of the lot to page in now, -1 = all stay
        public static int First(IList<int> whys)
        {
            int best = -1;
            for (int i = 0; i < whys.Count; i++)
                if (whys[i] != kStay && (best < 0 || InRank(whys[i]) < InRank(whys[best]))) best = i;
            return best;
        }

        // may one more lot go out: the first always, a further one only under the cap and while no rebase can run (a
        // slide reads one dropped lot)
        public static bool MayAdd(int outNow, int max, bool rebaseOn) { return outNow <= 0 || (outNow < max && !rebaseOn); }

        // a P1 result line ("p1: RESULT PASS ...", "REFUSED ...", with or without the prefix): anything else is a fail
        public const int kPass = 0, kRefused = 1, kFail = 2;
        public static int Classify(string result)
        {
            if (result == null) return kFail;
            if (result.StartsWith("p1: RESULT ")) result = result.Substring(11);
            return result.StartsWith("PASS") ? kPass : result.StartsWith("REFUSED") ? kRefused : kFail;
        }

        // Session latch (docs/071: off until the round trip passes; a fault turns the feature off for the session).
        // A refused page-out or drop leaves the lot untouched and only backs that lot off. A failed step, or a round
        // trip whose census differs, stops every later re-cloud; a clouded lot still pages in.
        // The back-off doubles with each refusal of the same lot in a row (BackOffMs, at most << kBackOffMaxShift) and
        // starts again once the lot went out. With a flat back-off of two scan periods the two best lots were asked in
        // turn for a whole session and no other lot was ever asked (Sunset Valley, 2026-12-05: 17 scans, 5 lots).
        public const int kStepOut = 0, kStepDrop = 1, kStepIn = 2, kStepVerify = 3;
        public sealed class Session
        {
            public bool Off; public string OffWhy;
            public int Outs, Ins, RoundTrips, Refused, Failed, InRetries;
            readonly Dictionary<ulong, long> mBackOff = new Dictionary<ulong, long>();
            readonly Dictionary<ulong, int> mRefusals = new Dictionary<ulong, int>();   // refusals in a row, per lot
            public int BackOffMs = 60000;
            public const int kBackOffMaxShift = 5;   // 60 s, 2, 4, 8, 16, then 32 min

            // true = go on to the next step
            public bool Result(int step, ulong lot, string result, long nowMs)
            {
                int c = Classify(result);
                if (c == kPass)
                {
                    if (step == kStepDrop) { Outs++; mRefusals.Remove(lot); } else if (step == kStepIn) Ins++; else if (step == kStepVerify) RoundTrips++;
                    return true;
                }
                if (c == kRefused && step != kStepVerify)
                {
                    if (step == kStepIn) InRetries++;                       // the lot stays dropped: tried again next tick
                    else                                                    // lot untouched
                    {
                        int k; mRefusals.TryGetValue(lot, out k); mRefusals[lot] = k + 1;
                        Refused++; mBackOff[lot] = nowMs + ((long)BackOffMs << Math.Min(k, kBackOffMaxShift));
                    }
                    return false;
                }
                Failed++;
                if (!Off) { Off = true; OffWhy = (step == kStepOut ? "out" : step == kStepDrop ? "drop" : step == kStepIn ? "in" : "verify") + " failed"; }
                return false;
            }

            public bool BackedOff(ulong lot, long nowMs)
            {
                long until;
                if (!mBackOff.TryGetValue(lot, out until)) return false;
                if (nowMs < until) return true;
                mBackOff.Remove(lot);
                return false;
            }

            public int BackOffCount { get { return mBackOff.Count; } }
            public void WorldQuit() { mBackOff.Clear(); mRefusals.Clear(); }   // lot ids of the world that closed; the latch stays for the process
        }
    }
}
