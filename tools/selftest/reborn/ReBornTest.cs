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

        // ---- names ----
        Chk(ReBornCore.Names(0) == "clean" && ReBornCore.Names(ReBornCore.kSimOnLot | ReBornCore.kInteraction) == "sim-on-lot+interaction", "mask names");
        Chk(ReBornCore.kTouch.Length == 6 && (1 << (ReBornCore.kTouch.Length - 1)) == ReBornCore.kLotUnknown, "a name per touch bit");

        Console.WriteLine("reborn self-check: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
