// Offline self-check of mods/atlas/src/ReBornCore.cs (re-born, docs/071): what makes a lot dirty, who counts as
// household scope, when a dropped lot may be rebuilt from the world file and what the save gate does with it. run.ts
// also compiles mutants of the core and requires each to fail here.
using System;
using Atlas;

static class ReBornTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    const ulong A = 0x4F3A21, B = 0x4F3A22;
    static readonly int[] kKinds = { ReBornCore.kSimOnLot, ReBornCore.kBuildBuy, ReBornCore.kObject, ReBornCore.kInteraction, ReBornCore.kPurchase, ReBornCore.kLotUnknown };

    static int Main()
    {
        // ---- household scope ----
        Chk(ReBornCore.HouseholdScope(true, true, false), "a Sim of the active household is household scope");
        Chk(ReBornCore.HouseholdScope(true, false, true), "the selected Sim is household scope");
        Chk(!ReBornCore.HouseholdScope(true, false, false), "a known NPC is not household scope");
        Chk(ReBornCore.HouseholdScope(false, false, false), "a Sim of unknown scope counts as household");

        // ---- touches ----
        ReBornCore.Session s = new ReBornCore.Session();
        Chk(s.Mask(A) == 0 && s.Lots == 0 && s.All == 0, "a new session: every lot clean");
        Chk(!s.Sim(A, ReBornCore.kSimOnLot, true, false, false) && s.Mask(A) == 0, "an NPC on a lot leaves it clean");
        Chk(s.Sim(A, ReBornCore.kSimOnLot, true, true, false) && s.Mask(A) == ReBornCore.kSimOnLot, "a household Sim on a lot makes it dirty");
        Chk(s.Mask(B) == 0, "another lot stays clean");
        Chk(s.Sim(B, ReBornCore.kInteraction, false, false, false) && s.Mask(B) == ReBornCore.kInteraction, "an unknown-scope Sim makes a lot dirty");
        s.Touch(A, ReBornCore.kBuildBuy);
        Chk(s.Mask(A) == (ReBornCore.kSimOnLot | ReBornCore.kBuildBuy) && s.Lots == 2, "a second touch adds its bit, the first stays");
        s.Touch(A, ReBornCore.kSimOnLot);
        Chk(s.Mask(A) == (ReBornCore.kSimOnLot | ReBornCore.kBuildBuy), "a repeated touch changes nothing");
        foreach (int k in kKinds)
        {
            ReBornCore.Session one = new ReBornCore.Session();
            one.Touch(A, k);
            Chk(one.Mask(A) == k && one.Mask(B) == 0, "touch kind " + ReBornCore.Names(k) + " makes its lot dirty, no other");
        }
        ReBornCore.Session all = new ReBornCore.Session();
        all.Touch(0, ReBornCore.kBuildBuy);
        Chk(all.Mask(A) == (ReBornCore.kBuildBuy | ReBornCore.kLotUnknown) && all.Mask(B) != 0 && all.Lots == 0, "a touch with no lot named makes every lot dirty");
        all.Touch(A, ReBornCore.kPurchase);
        Chk(all.Mask(A) == (ReBornCore.kBuildBuy | ReBornCore.kLotUnknown | ReBornCore.kPurchase), "a lot's own bits join the bits of every lot");
        all.WorldQuit(); s.WorldQuit();
        Chk(all.Mask(A) == 0 && all.All == 0 && s.Mask(A) == 0 && s.Lots == 0, "world quit: the record goes with the world");

        // ---- may a dropped lot come back re-born ----
        Chk(ReBornCore.May(true, true, 0, true, false) == ReBornCore.kMay, "born-marked, clean, built from the world file: may");
        Chk(ReBornCore.May(false, true, 0, true, false) == ReBornCore.kOff, "switch off: never");
        Chk(ReBornCore.May(true, false, 0, true, false) == ReBornCore.kNotBornMarked, "no world-file numbers: never");
        foreach (int k in kKinds)
            Chk(ReBornCore.May(true, true, k, true, false) == ReBornCore.kDirty && ReBornCore.May(true, true, k, true, true) == ReBornCore.kDirty, "a dirty lot never re-borns (" + ReBornCore.Names(k) + ")");
        Chk(ReBornCore.May(true, true, 63, true, true) == ReBornCore.kDirty, "a lot with every touch never re-borns");
        Chk(ReBornCore.May(true, true, 0, false, false) == ReBornCore.kHistoryUnknown, "loaded from a save and never rebuilt: history unknown, never");
        Chk(ReBornCore.May(true, true, 0, false, true) == ReBornCore.kMay && ReBornCore.May(true, true, 0, true, true) == ReBornCore.kMay, "ReBorn=2: this session's touches only");
        Chk(ReBornCore.May(false, false, 1, false, false) == ReBornCore.kOff && ReBornCore.May(true, false, 1, false, false) == ReBornCore.kNotBornMarked
            && ReBornCore.May(true, true, 1, false, false) == ReBornCore.kDirty, "the first reason in order is named");
        Chk(ReBornCore.kWhy.Length == ReBornCore.kHistoryUnknown + 1, "a name per answer");

        // ---- the rule on the record ----
        ReBornCore.Session e = new ReBornCore.Session();
        Chk(ReBornCore.May(true, true, e.Mask(A), e.IsFromWorld(A), false) == ReBornCore.kHistoryUnknown, "a new session: no lot's history is known");
        e.FromWorld(A);
        Chk(ReBornCore.May(true, true, e.Mask(A), e.IsFromWorld(A), false) == ReBornCore.kMay && !e.IsFromWorld(B), "a born page-in makes that lot's history known, no other lot's");
        e.Sim(B, ReBornCore.kSimOnLot, true, false, false); e.FromWorld(B);
        Chk(ReBornCore.May(true, true, e.Mask(B), e.IsFromWorld(B), false) == ReBornCore.kMay, "an NPC visit does not stop a re-born (its changes are lost, accepted)");
        e.Sim(A, ReBornCore.kSimOnLot, false, false, false);
        Chk(ReBornCore.May(true, true, e.Mask(A), e.IsFromWorld(A), false) == ReBornCore.kDirty, "an unknown-scope Sim on a lot: the lot never re-borns");
        e.FromWorld(A);
        Chk(ReBornCore.May(true, true, e.Mask(A), e.IsFromWorld(A), true) == ReBornCore.kDirty, "a later page-in does not clean a dirty lot");
        e.FromWorld(0);
        Chk(!e.IsFromWorld(0), "lot 0 is no lot");
        e.WorldQuit();
        Chk(!e.IsFromWorld(A) && !e.IsFromWorld(B) && e.Mask(A) == 0, "world quit: no history is known any more");

        // ---- the save gate: which dropped lot is handed back to born ----
        Chk(ReBornCore.Take(ReBornCore.kMay, false), "a clean dropped lot is taken: the save writes it as world-file state");
        Chk(!ReBornCore.Take(ReBornCore.kMay, true), "a lot loader A is paging in is never taken");
        for (int why = ReBornCore.kOff; why <= ReBornCore.kHistoryUnknown; why++)
            Chk(!ReBornCore.Take(why, false) && !ReBornCore.Take(why, true), "a lot that may not re-born stays out, the gate refuses (" + ReBornCore.kWhy[why] + ")");
        {
            // two lots dropped, one visited by the household: only the other is taken, so one lot is still out
            ReBornCore.Session g = new ReBornCore.Session();
            g.FromWorld(A); g.FromWorld(B);
            g.Sim(B, ReBornCore.kSimOnLot, true, true, false);
            int left = 0;
            foreach (ulong lot in new ulong[] { A, B }) if (!ReBornCore.Take(ReBornCore.May(true, true, g.Mask(lot), g.IsFromWorld(lot), false), false)) left++;
            Chk(left == 1 && ReBornCore.May(true, true, g.Mask(B), g.IsFromWorld(B), false) == ReBornCore.kDirty, "a clean and a dirty lot dropped: the dirty one stays out");
            left = 0;
            foreach (ulong lot in new ulong[] { A, B }) if (!ReBornCore.Take(ReBornCore.May(false, true, g.Mask(lot), g.IsFromWorld(lot), false), false)) left++;
            Chk(left == 2, "switch off: every dropped lot stays out, the gate is the old gate");
        }

        // ---- counters ----
        ReBornCore.Session c = new ReBornCore.Session();
        Chk(c.Counters() == "reBorn=0 reBornRefusedDirty=0 reBornRefusedOther=0 npcStateLost=0", "counters start at 0");
        c.Refused(ReBornCore.kDirty);
        Chk(c.RefusedDirty == 1 && c.RefusedOther == 0 && c.ReBorn == 0, "a dirty refusal counts as dirty");
        c.Refused(ReBornCore.kHistoryUnknown); c.Refused(ReBornCore.kNotBornMarked); c.Refused(ReBornCore.kOff); c.Refused(ReBornCore.kMay);
        Chk(c.RefusedDirty == 1 && c.RefusedOther == 4, "every other refusal counts as other");
        c.Done(false);
        Chk(c.ReBorn == 1 && c.NpcStateLost == 0, "a re-born with the vanilla census: no loss seen");
        c.Done(true); c.Done(true);
        Chk(c.ReBorn == 3 && c.NpcStateLost == 2 && c.RefusedDirty == 1, "a re-born of a changed lot counts the lost NPC state");
        Chk(c.Counters() == "reBorn=3 reBornRefusedDirty=1 reBornRefusedOther=4 npcStateLost=2", "the counters line");
        c.WorldQuit();
        Chk(c.ReBorn == 0 && c.RefusedDirty == 0 && c.RefusedOther == 0 && c.NpcStateLost == 0, "world quit: the counters start again");

        // ---- names ----
        Chk(ReBornCore.Names(0) == "clean" && ReBornCore.Names(ReBornCore.kSimOnLot | ReBornCore.kInteraction) == "sim-on-lot+interaction", "mask names");
        Chk(ReBornCore.kTouch.Length == 6 && (1 << (ReBornCore.kTouch.Length - 1)) == ReBornCore.kLotUnknown, "a name per touch bit");

        Console.WriteLine("reborn self-check: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
