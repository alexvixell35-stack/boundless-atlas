// Offline self-check of mods/atlas/src/RecloudCore.cs (docs/071 layer 2, re-cloud on demand): the never-list, triggers,
// order, the page-in rule with its hysteresis, P1 result classes and the session latch. run.ts also compiles mutants of
// the core and requires each to fail here. The round trip on a real lot is a game job (docs/handoff/stream-next-1204.md).
using System;
using System.Collections.Generic;
using Atlas;

static class RecloudTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    // a far, empty, loaded community lot: the one shape that may re-cloud
    static RecloudCore.Lot Far(ulong id)
    {
        RecloudCore.Lot l = new RecloudCore.Lot();
        l.Id = id; l.Known = true; l.Loaded = true; l.NearM = 900f; l.CameraM = 900f; l.AddrMB = 4f; l.RestoreS = 1f;
        return l;
    }

    static int Main()
    {
        const float outM = 375f, inM = 250f;
        RecloudCore.Lot l = Far(1);
        Chk(RecloudCore.Never(l, outM) == RecloudCore.kMay, "a far, empty, loaded lot may re-cloud");
        Chk(RecloudCore.Never(null, outM) == RecloudCore.kUnknown, "no lot: unknown");
        l = Far(1); l.Known = false; Chk(RecloudCore.Never(l, outM) == RecloudCore.kUnknown, "unread facts: unknown scope, never");
        l = Far(1); l.Loaded = false; Chk(RecloudCore.Never(l, outM) == RecloudCore.kNotLoaded, "a lot that is not loaded");
        l = Far(1); l.HouseholdLot = true; Chk(RecloudCore.Never(l, outM) == RecloudCore.kHouseholdLot, "household lot never");
        l = Far(1); l.ActiveLot = true; Chk(RecloudCore.Never(l, outM) == RecloudCore.kActiveLot, "active lot never");
        l = Far(1); l.Sims = 1; Chk(RecloudCore.Never(l, outM) == RecloudCore.kHasSims, "a lot with a Sim never");
        l = Far(1); l.Sims = -1; Chk(RecloudCore.Never(l, outM) == RecloudCore.kHasSims, "unreadable Sim count counts as a Sim");
        l = Far(1); l.NearM = 374f; Chk(RecloudCore.Never(l, outM) == RecloudCore.kNearHousehold, "near a household Sim never");
        l = Far(1); l.NearM = 375f; Chk(RecloudCore.Never(l, outM) == RecloudCore.kMay, "exactly outM away may");
        l = Far(1); l.NearM = float.NaN; Chk(RecloudCore.Never(l, outM) == RecloudCore.kUnknown, "unreadable household distance: unknown");
        l = Far(1); l.CameraM = float.NaN; Chk(RecloudCore.Never(l, outM) == RecloudCore.kUnknown, "unreadable camera distance: unknown");
        Chk(RecloudCore.Never(Far(1), float.NaN) == RecloudCore.kUnknown, "unreadable outM: unknown");
        l = Far(1); l.InUse = 1; Chk(RecloudCore.Never(l, outM) == RecloudCore.kInUse, "object in use never");
        l = Far(1); l.InUse = -1; Chk(RecloudCore.Never(l, outM) == RecloudCore.kInUse, "unreadable in-use count never");
        l = Far(1); l.OpenInteractions = 1; Chk(RecloudCore.Never(l, outM) == RecloudCore.kOpenInteraction, "open interaction never");
        l = Far(1); l.CameraM = 100f; Chk(RecloudCore.Never(l, outM) == RecloudCore.kInView, "lot under the camera never");
        Chk(RecloudCore.kNever.Length == RecloudCore.kInView + 1 && RecloudCore.kIns.Length == RecloudCore.kInTest + 1 && RecloudCore.kTriggers.Length == RecloudCore.kFar + 1, "a name per code");

        // triggers
        l = Far(1);
        Chk(RecloudCore.Trigger(l, false, false, 0f) == RecloudCore.kNoTrigger, "no trigger: nothing re-clouds");
        Chk(RecloudCore.Trigger(l, true, true, 500f) == RecloudCore.kTest, "a test asks first");
        Chk(RecloudCore.Trigger(l, false, true, 0f) == RecloudCore.kMemory, "memory tight");
        Chk(RecloudCore.Trigger(l, false, false, 800f) == RecloudCore.kFar, "household far away");
        Chk(RecloudCore.Trigger(l, false, false, 1000f) == RecloudCore.kNoTrigger, "not far enough");
        l.CameraM = 500f; Chk(RecloudCore.Trigger(l, false, false, 800f) == RecloudCore.kNoTrigger, "camera inside the far distance");
        l = Far(1); l.NearM = float.NaN; Chk(RecloudCore.Trigger(l, false, false, 800f) == RecloudCore.kNoTrigger, "unreadable distance is never far");
        Chk(RecloudCore.Trigger(null, false, false, 800f) == RecloudCore.kNoTrigger, "no lot, no far trigger");

        // order: the never-list filters, the score sorts, ties by id
        List<RecloudCore.Lot> lots = new List<RecloudCore.Lot>();
        RecloudCore.Lot a = Far(10), b = Far(11), c = Far(12), d = Far(13), e = Far(14);
        b.AddrMB = 8f;                       // twice the address space
        c.LastNearMs = -600000;              // nobody near for 10 minutes longer
        d.Sims = 1;                          // never
        e.RestoreS = 9f;                     // slow to restore
        lots.Add(e); lots.Add(d); lots.Add(c); lots.Add(b); lots.Add(a);
        List<RecloudCore.Lot> o = RecloudCore.Order(lots, outM, 0);
        Chk(o.Count == 4 && !o.Contains(d), "order holds only lots that may re-cloud");
        Chk(o[0] == c && o[1] == b && o[2] == a && o[3] == e, "order: longest unvisited, then most address space, slow restore last");
        RecloudCore.Lot a2 = Far(9);
        lots.Add(a2);
        o = RecloudCore.Order(lots, outM, 0);
        Chk(o[2] == a2 && o[3] == a, "equal scores: lower lot id first");
        Chk(RecloudCore.Score(a, 60000) == 2.0 * RecloudCore.Score(a, 0), "score doubles after the first idle minute");
        a.AddrMB = -1f; Chk(RecloudCore.Score(a, 0) == 0.0, "negative size scores 0");
        Chk(RecloudCore.Score(e, 0) == RecloudCore.Score(Far(1), 0) / 5.0, "a lot five times slower to restore scores a fifth");

        // page-in
        l = Far(1);
        Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kStay, "far clouded lot stays");
        Chk(RecloudCore.PageIn(null, inM, false, false) == RecloudCore.kInUnknown, "no facts: page in");
        l = Far(1); l.Known = false; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kInUnknown, "unknown scope: page in");
        l = Far(1); l.HouseholdLot = true; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kInHouseholdLot, "bought by the household: page in");
        l = Far(1); l.ActiveLot = true; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kInActiveLot, "became the active lot: page in");
        l = Far(1); l.Sims = 1; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kInSims, "a Sim walked on: page in");
        l = Far(1); l.NearM = 249f; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kInApproach, "household Sim approaches: page in");
        l = Far(1); l.NearM = 250f; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kStay, "exactly inM away stays");
        l = Far(1); l.NearM = float.NaN; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kInUnknown, "unreadable distance: page in");
        l = Far(1); l.CameraM = float.NaN; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kInUnknown, "unreadable camera: page in");
        l = Far(1); l.CameraM = 100f; Chk(RecloudCore.PageIn(l, inM, false, false) == RecloudCore.kInCamera, "camera approaches: page in");
        Chk(RecloudCore.PageIn(Far(1), inM, true, false) == RecloudCore.kInSave, "a save is wanted: page in");
        Chk(RecloudCore.PageIn(Far(1), inM, false, true) == RecloudCore.kInTest, "a test asks: page in");
        Chk(RecloudCore.Hysteresis(inM, outM) && RecloudCore.Hysteresis(250f, 250f) && !RecloudCore.Hysteresis(outM, inM) && !RecloudCore.Hysteresis(0f, outM), "hysteresis: out distance at or above the in distance");
        // no lot both may re-cloud and must page in at the same distance
        bool cycle = false;
        for (float m = 0f; m < 1000f; m += 12.5f) { l = Far(1); l.NearM = m; l.CameraM = 900f; if (RecloudCore.Never(l, outM) == RecloudCore.kMay && RecloudCore.PageIn(l, inM, false, false) != RecloudCore.kStay) cycle = true; }
        for (float m = 0f; m < 1000f; m += 12.5f) { l = Far(1); l.CameraM = m; if (RecloudCore.Never(l, outM) == RecloudCore.kMay && RecloudCore.PageIn(l, inM, false, false) != RecloudCore.kStay) cycle = true; }
        Chk(!cycle, "no distance at which a lot re-clouds and pages in at once");

        // P1 result classes
        Chk(RecloudCore.Classify("p1: RESULT PASS out lot 0x1 objects 3") == RecloudCore.kPass && RecloudCore.Classify("PASS loadA path A") == RecloudCore.kPass, "PASS with and without the prefix");
        Chk(RecloudCore.Classify("p1: RESULT REFUSED lot 0x1: a Sim is on the lot") == RecloudCore.kRefused && RecloudCore.Classify("REFUSED loadA -7") == RecloudCore.kRefused, "REFUSED");
        Chk(RecloudCore.Classify("p1: RESULT FAIL drop left 2 objects") == RecloudCore.kFail && RecloudCore.Classify(null) == RecloudCore.kFail && RecloudCore.Classify("") == RecloudCore.kFail && RecloudCore.Classify("p1: RESULT ") == RecloudCore.kFail, "anything else is a fail");

        // several lots out: which pages in first, and whether one more may go out
        Chk(RecloudCore.First(new int[] { RecloudCore.kStay, RecloudCore.kStay }) == -1 && RecloudCore.First(new int[0]) == -1, "all stay: nothing pages in");
        Chk(RecloudCore.First(new int[] { RecloudCore.kStay, RecloudCore.kInSave, RecloudCore.kInCamera, RecloudCore.kInApproach }) == 3, "a household approach pages in before the camera and a save");
        Chk(RecloudCore.First(new int[] { RecloudCore.kInTest, RecloudCore.kInCamera, RecloudCore.kStay }) == 1, "the camera before a test");
        Chk(RecloudCore.First(new int[] { RecloudCore.kInSave, RecloudCore.kInSave, RecloudCore.kInTest }) == 0, "equal rank: the lot out longest first");
        Chk(RecloudCore.First(new int[] { RecloudCore.kInCamera, RecloudCore.kInSims, RecloudCore.kInUnknown }) == 1, "a Sim on the lot and unknown scope rank as household, the earlier one first");
        for (int w = RecloudCore.kInUnknown; w <= RecloudCore.kInApproach; w++) Chk(RecloudCore.InRank(w) == 0, "household-side reason " + RecloudCore.kIns[w] + " has the first rank");
        Chk(RecloudCore.InRank(RecloudCore.kInCamera) == 1 && RecloudCore.InRank(RecloudCore.kInSave) == 2 && RecloudCore.InRank(RecloudCore.kInTest) == 2 && RecloudCore.InRank(RecloudCore.kStay) > 2, "camera, then save and test; stay never");
        Chk(RecloudCore.MayAdd(0, 1, false) && RecloudCore.MayAdd(0, 1, true) && RecloudCore.MayAdd(0, 0, true), "the first lot may always go out");
        Chk(!RecloudCore.MayAdd(1, 1, false) && RecloudCore.MayAdd(1, 2, false) && RecloudCore.MayAdd(3, 4, false) && !RecloudCore.MayAdd(4, 4, false), "a further lot only under the cap");
        Chk(!RecloudCore.MayAdd(1, 4, true), "no second lot while a rebase can run");

        // session latch
        RecloudCore.Session s = new RecloudCore.Session();
        Chk(s.Result(RecloudCore.kStepOut, 1, "p1: RESULT PASS out", 0) && s.Outs == 0, "out pass: go on, not yet counted");
        Chk(s.Result(RecloudCore.kStepDrop, 1, "p1: RESULT PASS drop 3", 0) && s.Outs == 1, "drop pass: one lot out");
        Chk(!s.Result(RecloudCore.kStepIn, 1, "REFUSED loadA -7 (nothing loaded)", 1000) && s.InRetries == 1 && !s.Off && !s.BackedOff(1, 1000), "refused page-in: retried, no latch, no back-off");
        Chk(s.Result(RecloudCore.kStepIn, 1, "PASS loadA path A", 2000) && s.Ins == 1, "page-in pass");
        Chk(s.Result(RecloudCore.kStepVerify, 1, "p1: RESULT PASS verify", 2000) && s.RoundTrips == 1 && !s.Off, "verify pass: one round trip");
        Chk(!s.Result(RecloudCore.kStepOut, 2, "p1: RESULT REFUSED lot 0x2: a Sim is on the lot", 5000) && s.Refused == 1 && !s.Off, "refused out: no latch");
        Chk(s.BackedOff(2, 5000) && s.BackedOff(2, 64999) && !s.BackedOff(2, 65000) && s.BackOffCount == 0, "refused lot backs off for BackOffMs, then the entry is dropped");
        Chk(!s.BackedOff(3, 5000), "another lot is not backed off");
        Chk(!s.Result(RecloudCore.kStepDrop, 4, "p1: RESULT REFUSED lot changed since page-out (lot untouched)", 0) && s.Refused == 2 && s.BackedOff(4, 1) && !s.Off, "refused drop: lot untouched, back-off, no latch");
        s.WorldQuit(); Chk(s.BackOffCount == 0, "world quit drops the back-off map");
        Chk(!s.Result(RecloudCore.kStepVerify, 1, "p1: RESULT REFUSED no paged-in lot", 0) && s.Off && s.OffWhy == "verify failed", "a refused verify is a failed round trip: latch");
        s = new RecloudCore.Session();
        Chk(!s.Result(RecloudCore.kStepDrop, 1, "p1: RESULT FAIL drop destroyed outside objects 1", 0) && s.Off && s.OffWhy == "drop failed" && s.Failed == 1, "failed drop: latch with its step");
        Chk(!s.Result(RecloudCore.kStepIn, 1, "FAIL loadA -20", 0) && s.OffWhy == "drop failed" && s.Failed == 2, "the first failure names the latch");
        s.WorldQuit(); Chk(s.Off, "the latch outlives the world");
        s = new RecloudCore.Session();
        Chk(!s.Result(RecloudCore.kStepIn, 1, null, 0) && s.Off && s.OffWhy == "in failed", "no result line is a fail");
        s = new RecloudCore.Session();
        Chk(!s.Result(RecloudCore.kStepOut, 1, "p1: RESULT FAIL page-out write -20", 0) && s.Off && s.OffWhy == "out failed", "failed out: latch");
        s = new RecloudCore.Session();
        Chk(!s.Result(RecloudCore.kStepVerify, 1, "p1: RESULT FAIL verify census differs", 0) && s.Off && s.RoundTrips == 0, "census differs: latch, no round trip");

        // the back-off grows with each refusal of the same lot in a row, to a cap, and starts again after a page-out
        s = new RecloudCore.Session();
        const string no = "p1: RESULT REFUSED lot 0x7: a Sim is routing within 250 m";
        s.Result(RecloudCore.kStepOut, 7, no, 0);
        Chk(s.BackedOff(7, 59999) && !s.BackedOff(7, 60000), "first refusal: BackOffMs");
        s.Result(RecloudCore.kStepOut, 7, no, 60000);
        Chk(s.BackedOff(7, 179999) && !s.BackedOff(7, 180000), "second refusal in a row: twice as long");
        s.Result(RecloudCore.kStepOut, 8, no, 60000);
        Chk(!s.BackedOff(8, 120000), "another lot starts at BackOffMs");
        long at = 180000;
        for (int i = 2; i < 12; i++) { s.Result(RecloudCore.kStepDrop, 7, no, at); at += (long)s.BackOffMs << Math.Min(i, RecloudCore.Session.kBackOffMaxShift); Chk(s.BackedOff(7, at - 1) && !s.BackedOff(7, at), "refusal " + (i + 1) + " in a row: doubled up to the cap"); }
        Chk(((long)s.BackOffMs << RecloudCore.Session.kBackOffMaxShift) == 1920000, "the longest back-off is 32 min");
        s.Result(RecloudCore.kStepOut, 7, "p1: RESULT PASS out", at); s.Result(RecloudCore.kStepDrop, 7, "p1: RESULT PASS drop 3", at);
        s.Result(RecloudCore.kStepOut, 7, no, at);
        Chk(s.BackedOff(7, at + 59999) && !s.BackedOff(7, at + 60000), "after the lot went out its back-off starts again");
        s.Result(RecloudCore.kStepOut, 7, no, at + 60000); s.WorldQuit(); s.Result(RecloudCore.kStepOut, 7, no, 0);
        Chk(!s.BackedOff(7, 60000), "world quit drops the refusal counts");

        // the pick: P1 is asked for the best lots in order, at most `ask`; refused lots are counted and backed off
        s = new RecloudCore.Session();
        List<RecloudCore.Lot> three = new List<RecloudCore.Lot>(); three.Add(Far(1)); three.Add(Far(2)); three.Add(Far(3));
        List<ulong> asked = new List<ulong>();
        RecloudCore.Lot got = RecloudCore.Pick(three, 8, delegate(RecloudCore.Lot x) { asked.Add(x.Id); return x.Id == 3 ? null : "a Sim is routing within 250 m"; }, s, 1000);
        Chk(got == three[2] && asked.Count == 3 && asked[0] == 1 && asked[1] == 2, "pick: the first lot P1 allows, asked best first");
        Chk(s.Refused == 2 && s.BackedOff(1, 1001) && s.BackedOff(2, 1001) && !s.BackedOff(3, 1001) && !s.Off, "pick: each refused lot is counted and backed off, the pick is not");
        asked.Clear();
        Chk(RecloudCore.Pick(three, 2, delegate(RecloudCore.Lot x) { asked.Add(x.Id); return x.Id == 3 ? null : "no"; }, s, 1000) == null && asked.Count == 2, "pick: at most `ask` lots in one scan");
        asked.Clear();
        Chk(RecloudCore.Pick(three, 8, delegate(RecloudCore.Lot x) { asked.Add(x.Id); return null; }, s, 1000) == three[0] && asked.Count == 1, "pick: nothing asked after the first allowed lot");
        Chk(RecloudCore.Pick(new List<RecloudCore.Lot>(), 8, delegate(RecloudCore.Lot x) { return null; }, s, 0) == null && RecloudCore.Pick(three, 0, delegate(RecloudCore.Lot x) { return null; }, s, 0) == null, "pick: no lot, or none asked: none");

        // no starvation (Sunset Valley 2026-12-05): 91 lots P1 always refuses rank above the one it allows. A scan every
        // 30 s asks 16 lots that are not backed off, as Recloud.Tick does; the allowed lot goes out inside 7 minutes.
        s = new RecloudCore.Session();
        List<RecloudCore.Lot> town = new List<RecloudCore.Lot>();
        for (ulong i = 1; i <= 92; i++) { RecloudCore.Lot t = Far(i); t.AddrMB = 200f - i; town.Add(t); }
        long outAt = -1; int scans = 0;
        for (long now = 0; now <= 420000 && outAt < 0; now += 30000, scans++)
        {
            List<RecloudCore.Lot> free = town.FindAll(delegate(RecloudCore.Lot x) { return !s.BackedOff(x.Id, now); });
            if (RecloudCore.Pick(RecloudCore.Order(free, outM, now), 16, delegate(RecloudCore.Lot x) { return x.Id == 92 ? null : "the household refers to an object on the lot"; }, s, now) != null) outAt = now;
        }
        Chk(outAt >= 0, "92 lots, 91 always refused: the allowed lot is reached inside 7 minutes (" + scans + " scans, " + s.Refused + " refusals)");

        Console.WriteLine("recloud selftest: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
