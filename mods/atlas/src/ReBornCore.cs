using System.Collections.Generic;

namespace Atlas
{
    // Re-born, pure part (docs/071 "Re-born", decision of 2026-12-04; game half ReBorn.cs). Offline-tested with mutation
    // runs (tools/selftest/reborn).
    //
    // Lot pages are not save data yet. A lot the cloud or the slide drops can come back only re-born: rebuilt from the
    // world file, so its live state is lost. That is allowed only where the loss is harmless: the lot is born-marked
    // (its world-file numbers exist) and no Sim of household scope touched it since load. This file holds what
    // "touched" means and the per-lot record. The record is session data: it is never saved.
    public static class ReBornCore
    {
        public const int kVersion = 1;

        // what touched a lot, as bits of its mask
        public const int kSimOnLot = 1,     // a household Sim was on the lot
                         kBuildBuy = 2,     // buy or build mode was used there (Edit Town counts for every lot)
                         kObject = 4,       // an object of it went into or came out of a household inventory
                         kInteraction = 8,  // a household Sim used, or queued to use, an object on it
                         kPurchase = 16,    // a household purchase or real-estate action involved it (home, property, bought object)
                         kLotUnknown = 32;  // a touch whose lot could not be named
        public static readonly string[] kTouch = { "sim-on-lot", "build-buy", "household-object", "interaction", "purchase", "lot-unknown" };

        // Household scope: a Sim of the active household, the selected Sim, or a Sim that cannot be told apart from them
        // (known = the active household, the selected Sim and this Sim's own household were all readable).
        public static bool HouseholdScope(bool known, bool inHousehold, bool selected) { return !known || inHousehold || selected; }

        public static string Names(int mask)
        {
            string s = "";
            for (int i = 0; i < kTouch.Length; i++) if ((mask & (1 << i)) != 0) s += (s.Length == 0 ? "" : "+") + kTouch[i];
            return s.Length == 0 ? "clean" : s;
        }

        public sealed class Session
        {
            readonly Dictionary<ulong, int> mTouched = new Dictionary<ulong, int>();
            int mAll;   // touches that count for every lot

            // A touch by household scope. lot 0 = the lot is not known: every lot is dirty from now on.
            public void Touch(ulong lot, int kind)
            {
                if (lot == 0) { mAll |= kind | kLotUnknown; return; }
                int m; mTouched.TryGetValue(lot, out m);
                mTouched[lot] = m | kind;
            }

            // A Sim seen on a lot or acting on an object of it. True = it counted (household scope).
            public bool Sim(ulong lot, int kind, bool known, bool inHousehold, bool selected)
            {
                if (!HouseholdScope(known, inHousehold, selected)) return false;
                Touch(lot, kind);
                return true;
            }

            // 0 = clean. A mask never loses a bit before the world closes.
            public int Mask(ulong lot) { int m; mTouched.TryGetValue(lot, out m); return m | mAll; }
            public int Lots { get { return mTouched.Count; } }
            public int All { get { return mAll; } }

            public void WorldQuit() { mTouched.Clear(); mAll = 0; }
        }
    }
}
