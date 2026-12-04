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

            // The lot's objects were built from the world file in this session (a born page-in that passed).
            public void FromWorld(ulong lot) { if (lot != 0) mWorld[lot] = true; }
            public bool IsFromWorld(ulong lot) { return mWorld.ContainsKey(lot); }
            readonly Dictionary<ulong, bool> mWorld = new Dictionary<ulong, bool>();

            // Counters of this world's session. A refused ask counts once per ask (a save asks every dropped lot).
            public int ReBorn, RefusedDirty, RefusedOther, NpcStateLost;

            // An ask that did not end in a re-born. may = May's answer; kMay here = refused later (loader A has the lot,
            // P1 is busy, born refused it).
            public void Refused(int may) { if (may == kDirty) RefusedDirty++; else RefusedOther++; }

            // A lot was re-born. changed = at page-out its object count or class census differed from the world file's:
            // what NPCs changed there (dishes, trash, used objects) is lost, accepted by the decision. Equal numbers do
            // not prove that nothing was lost (a moved object keeps both).
            public void Done(bool changed) { ReBorn++; if (changed) NpcStateLost++; }

            public string Counters() { return "reBorn=" + ReBorn + " reBornRefusedDirty=" + RefusedDirty + " reBornRefusedOther=" + RefusedOther + " npcStateLost=" + NpcStateLost; }

            public void WorldQuit() { mTouched.Clear(); mAll = 0; mWorld.Clear(); ReBorn = RefusedDirty = RefusedOther = NpcStateLost = 0; }
        }

        // May a dropped lot come back re-born, rebuilt from the world file with its live state lost; kMay = yes.
        public const int kMay = 0, kOff = 1, kNotBornMarked = 2, kDirty = 3, kHistoryUnknown = 4;
        public static readonly string[] kWhy = { "may", "switch-off", "not-born-marked", "dirty", "history-unknown" };

        // on: [Stream] ReBorn. bornMarked: the lot's world-file numbers exist (it is in the born skip list of this
        // session's world file and that file is unchanged). mask: Session.Mask, 0 = no household-scope touch since load.
        // fromWorld: the lot's objects came from the world file in this session (the session loaded the world file, or
        // a born page-in built the lot). A lot loaded from a save may hold what the household did in an earlier
        // session; the record does not reach that far back, and unknown counts as household. sinceLoadOnly: the
        // decision as first written, this session's touches only ([Stream] ReBorn=2).
        public static int May(bool on, bool bornMarked, int mask, bool fromWorld, bool sinceLoadOnly)
        {
            if (!on) return kOff;
            if (!bornMarked) return kNotBornMarked;
            if (mask != 0) return kDirty;
            if (!fromWorld && !sinceLoadOnly) return kHistoryUnknown;
            return kMay;
        }

        // The save gate "p1-dropped" with re-born (PagedLots.DropGate): before it judges, each dropped lot that may is
        // handed back to born, so the save writes it as world-file state (born's manifest lists it). Every other dropped
        // lot stays out and the gate refuses as before. A lot loader A is paging in is never taken: it is being built.
        public static bool Take(int may, bool loaderHasIt) { return may == kMay && !loaderHasIt; }
    }
}
