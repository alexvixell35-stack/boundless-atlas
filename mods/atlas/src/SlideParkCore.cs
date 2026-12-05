using System;
using System.Collections.Generic;

namespace Atlas
{
    // Dropped-column parking for one-way slides (docs/022 §8.8.31). Pure, offline-tested (tools/selftest/slidepark).
    // Household, selected and unknown-scope Sims are never moved: the hub takes a smaller step
    // that leaves none of them in the dropped column, or waits. Non-household Sims in the dropped column are parked
    // (EA's own leave-the-world pattern) and come back when their position is inside the window again.
    public static class SlideParkCore
    {
        public const int kChunk = 32;   // a slide step is whole routing chunks

        // the window box b = { x0, x1, z0, z1 }; a slide (dx, dz) adds (dx, dz) to every position
        public static bool InBox(float[] b, float x, float z) { return x >= b[0] && x < b[1] && z >= b[2] && z < b[3]; }
        public static bool Dropped(float[] b, float x, float z, int dx, int dz) { return InBox(b, x, z) && !InBox(b, x + dx, z + dz); }

        // A point leaves the window in some step of any split of (dx, dz) exactly when it leaves with (dx, dz) itself
        // (the box is convex, the end position is the same), so other step orders cannot spare a household Sim; a smaller
        // target can. Candidates: (dx, dz) first, then every whole-chunk (sx, sz) with the same signs and |sx| <= |dx|,
        // |sz| <= |dz|, largest progress first; (0, 0) is not a candidate.
        public static List<int[]> Targets(int dx, int dz)
        {
            List<int[]> t = new List<int[]>();
            int cx = dx / kChunk, cz = dz / kChunk, ax = cx < 0 ? -cx : cx, az = cz < 0 ? -cz : cz;
            int sx = cx < 0 ? -1 : 1, sz = cz < 0 ? -1 : 1;
            for (int sum = ax + az; sum > 0; sum--)
                for (int i = ax < sum ? ax : sum; i >= 0 && sum - i <= az; i--)
                    t.Add(new int[] { sx * i * kChunk, sz * (sum - i) * kChunk });
            return t;
        }

        // the largest target that drops no household point; null when every one drops one: the hub waits and asks again
        public static int[] Choose(float[] b, List<float[]> household, int dx, int dz)
        {
            foreach (int[] t in Targets(dx, dz)) if (Clear(b, household, t[0], t[1])) return t;
            return null;
        }
        public static bool Clear(float[] b, List<float[]> household, int dx, int dz)
        {
            foreach (float[] h in household) if (Dropped(b, h[0], h[1], dx, dz)) return false;
            return true;
        }

        // A parked item: its position in the current window frame (moved by every slide), restored once inside again
        public sealed class Parked
        {
            public ulong Id; public float X, Y, Z; public object Handle;
            public int Slot;   // MW-2: the one slot whose slide parked it (its frame: the window shift plus that slot's extra); 0 = the whole window
            public bool Tl; public int Tx, Tz; public double Lx, Lz;   // [Rebase] ParkTileLocal: tile id + position local to it (double: exact for every float position)
            public Parked(ulong id, float x, float y, float z, object handle) { Id = id; X = x; Y = y; Z = z; Handle = handle; }
        }
        public static void Shift(List<Parked> list, int dx, int dz) { foreach (Parked p in list) { p.X += dx; p.Z += dz; } }

        // [Rebase] ParkTileLocal (docs/022 §8.8.29 storage model, native tilelocal.h): the record at rest is the 2048 m tile
        // and the position local to that tile's origin; origin(tile, window shift s) = tile * 2048 + s
        public const int kTileM = 2048;
        static int TileOf(float v, int s) { return (int)Math.Floor(((double)v - s) / kTileM); }
        public static void ToTile(Parked p, int sx, int sz)
        {
            p.Tl = true; p.Tx = TileOf(p.X, sx); p.Tz = TileOf(p.Z, sz);
            p.Lx = (double)p.X - ((double)p.Tx * kTileM + sx); p.Lz = (double)p.Z - ((double)p.Tz * kTileM + sz);
        }
        // a record read back from the save's sidecar (§8.8.29 case 1): tile + local, placed at its tile's origin now
        public static void FromTile(Parked p, int tx, int tz, double lx, double lz, int sx, int sz)
        {
            p.Tl = true; p.Tx = tx; p.Tz = tz; p.Lx = lx; p.Lz = lz; Place(p, sx, sz);
        }
        static void Place(Parked p, int sx, int sz)
        {
            p.X = (float)(p.Lx + (double)p.Tx * kTileM + sx); p.Z = (float)(p.Lz + (double)p.Tz * kTileM + sz);
        }
        // after a slide (dx, dz) that left the window shift at (sx, sz): a tile-local record takes its tile's origin now,
        // any other record carries the step
        public static void Shift(List<Parked> list, int dx, int dz, int sx, int sz) { Shift(list, dx, dz, sx, sz, 0); }
        // MW-2: slot = the one slot that slid (its records only: another slot's content stood, and so do its records);
        // 0 = the whole window slid, every record follows. (sx, sz) is then that slot's frame.
        public static bool Of(Parked p, int slot) { return slot == 0 || p.Slot == slot; }
        public static void Shift(List<Parked> list, int dx, int dz, int sx, int sz, int slot)
        {
            foreach (Parked p in list)
            {
                if (!Of(p, slot)) continue;
                if (!p.Tl) { p.X += dx; p.Z += dz; continue; }
                Place(p, sx, sz);
            }
        }
        // §8.8.29 case 6: RebaseNative.ParkFollow's answer for the restore line
        public static string FollowText(int f)
        {
            if (f < 0) return "not read (code " + f + ")";
            return (f & 0xFF) + " found, " + ((f >> 8) & 0xFF) + " there, " + ((f >> 16) & 0xFF) + " shapes written, " + ((f >> 24) & 0xFF) + " models pending EA's posted move";
        }
        // the whole-metre step that brings an entity standing at (cx, cz) to its record; false: not whole metres or not exact
        public static bool Step(Parked p, float cx, float cz, out int dx, out int dz)
        {
            dx = (int)Math.Round((double)p.X - cx); dz = (int)Math.Round((double)p.Z - cz);
            return (float)(cx + dx) == p.X && (float)(cz + dz) == p.Z;
        }
        // the parked items whose position is inside the window now; they leave the list (the caller restores them)
        public static List<Parked> TakeDue(List<Parked> list, float[] b) { return TakeDue(list, b, 0); }
        // MW-2: b is the window of the slot that slid; a record of another slot is not measured against it
        public static List<Parked> TakeDue(List<Parked> list, float[] b, int slot)
        {
            List<Parked> due = new List<Parked>();
            for (int i = list.Count - 1; i >= 0; i--) if (Of(list[i], slot) && InBox(b, list[i].X, list[i].Z)) { due.Insert(0, list[i]); list.RemoveAt(i); }
            return due;
        }
        // §8.8.37: what a one-way slide does with a non-Sim object in its dropped column. Leave: not this rule's (a Sim:
        // its own rule; in an inventory or parented: never moved, its holder's rule; on an ordinary lot: the lot's page-out;
        // already out of the world: not ours). Hold: used by any Sim or owned by a household-scope Sim: never moved, the
        // hub takes a smaller step or waits, as for a household Sim. Park: a world-lot object nobody uses or owns leaves the
        // world (EA's RemoveFromWorld) and comes back when its position is inside the window again. An object whose state
        // cannot be read is the caller's: left in place (the native precheck refuses: safety net for unknown state).
        public enum ObjAction { Leave, Hold, Park }
        public static ObjAction ObjectRule(bool isSim, bool inWorld, bool inInventory, bool parented, bool worldLot, bool usedByAnySim, bool householdOwned)
        {
            if (isSim || inInventory || parented || !worldLot || !inWorld) return ObjAction.Leave;
            if (usedByAnySim || householdOwned) return ObjAction.Hold;
            return ObjAction.Park;
        }

        // R-9 leaving strip (docs/022 §8.8.16): what the hub does with a lot of the strip a slide drops. Shell: empty by the
        // pager, it leaves with the step: P1's dropped lot, or a born-paged lot not paged in yet (its page is the world
        // file; a P1 page-out of it would write an empty page over that). The native gate counts both the same way
        // (EaR9Shell). Refuse: held by the household rule or by P1's own refusal. Page: an ordinary loaded lot, paged out
        // first. The household rule stands before the born test: it only ever refuses more.
        public enum LotAction { Shell, Refuse, Page }
        public static LotAction LeavingLot(bool p1Dropped, bool householdHeld, bool bornEmpty, bool p1Refuses)
        {
            if (p1Dropped) return LotAction.Shell;
            if (householdHeld) return LotAction.Refuse;
            if (bornEmpty) return LotAction.Shell;
            return p1Refuses ? LotAction.Refuse : LotAction.Page;
        }

        // Does a leaving lot hold the window (docs/030 G-696, with re-born: docs/071)? A lot P1 dropped is session data:
        // the gate "p1-dropped" refuses every save while a lot is dropped, and a lot the window has left cannot be paged
        // in for the save. So the driver never leaves a lot of P1 behind. dropped: PagedLots.IsDropped, the lot is P1's
        // (dropped earlier, or still dropped after this slide's page-out and the offer to born; false once re-born).
        // mayReBorn: for a lot still loaded, ReBorn.May says it may come back as an empty born lot, which a save writes
        // as world-file state; a dirty lot may not, and holds. A test command is never held: it may leave a lot dropped.
        public static bool Holds(bool driver, bool dropped, bool mayReBorn) { return driver && (dropped || !mayReBorn); }

        // What the hub does once every leaving lot is classified and none refuses. holding: the lots that hold the
        // window (Holds), loaded or dropped (Hold: the window stays, nothing is paged). Else every loaded lot is paged
        // out (PageEach). many: P1 parks a dropped cycle (P1 version 4), so several lots can be out; without it P1
        // holds one page and two loaded lots refuse (OverPager). Classified: a dry look, nothing paged.
        public enum LotPlan { Go, Hold, Classified, OverPager, PageEach }
        public static LotPlan LeavingPlan(int loaded, int holding, bool page, bool many)
        {
            if (holding > 0) return LotPlan.Hold;
            if (loaded <= 0) return LotPlan.Go;
            if (!page) return LotPlan.Classified;
            return loaded > 1 && !many ? LotPlan.OverPager : LotPlan.PageEach;
        }

        // one entry per id: a second park of the same id (a Sim re-instantiated by EA and dropped again) replaces it
        public static void Add(List<Parked> list, Parked p)
        {
            for (int i = 0; i < list.Count; i++) if (list[i].Id == p.Id) { list[i] = p; return; }
            list.Add(p);
        }
    }
}
