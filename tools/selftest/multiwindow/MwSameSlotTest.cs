// MW-10 first-piece checks (mods/atlas/src/MwSameSlotCore.cs): the slot table and the InSameSlot predicate.
using System;
using Atlas;

static partial class MwTest
{
    static MwSameSlotCore.Table ST(params float[] r)
    {
        MwSameSlotCore.Entry[] e = new MwSameSlotCore.Entry[r.Length / 4];
        for (int i = 0; i < e.Length; i++) e[i] = new MwSameSlotCore.Entry { Id = i + 1, X0 = r[i * 4], Z0 = r[i * 4 + 1], X1 = r[i * 4 + 2], Z1 = r[i * 4 + 3] };
        return new MwSameSlotCore.Table(e, e.Length, true);
    }

    static void SameSlotTests()
    {
        Chk(string.Join(",", Array.ConvertAll(MwSameSlotCore.Order(new float[] { 3, 1, 2, 1 }, false), delegate(int i) { return i.ToString(); })) == "1,3,2,0"
            && string.Join(",", Array.ConvertAll(MwSameSlotCore.Order(new float[] { 3, 1, 3, 2 }, true), delegate(int i) { return i.ToString(); })) == "0,2,3,1"
            && MwSameSlotCore.Order(new float[0], true).Length == 0, "sameslot H1 order: nearest and farthest first, equal distances in list order");
        MwSameSlotCore.Table one = ST(1000, 1000, 2000, 2000), two = ST(1000, 1000, 2000, 2000, 60000, 60000, 61000, 61000), lap = ST(0, 0, 1000, 1000, 800, 0, 1800, 1000);
        Chk(MwSameSlotCore.InSameSlot(null, 0, 0, 9e6f, 9e6f) && MwSameSlotCore.InSameSlot(ST(), 0, 0, 9e6f, 9e6f) && MwSameSlotCore.InSameSlot(one, 1500, 1500, 5000, 5000) && MwSameSlotCore.InSameSlot(one, 1, 1, 5000, 5000),
            "sameslot: no table or a single window: nothing is filtered (the vanilla town)");
        Chk(MwSameSlotCore.InSameSlot(two, 1100, 1100, 1900, 1900) && MwSameSlotCore.InSameSlot(two, 60500, 60500, 60001, 60999) && !MwSameSlotCore.InSameSlot(two, 1100, 1100, 60500, 60500) && !MwSameSlotCore.InSameSlot(two, 60500, 60500, 1100, 1100),
            "sameslot: two slots: same slot yes, across slots no (any world size)");
        Chk(!MwSameSlotCore.InSameSlot(two, 1100, 1100, 30000, 30000) && !MwSameSlotCore.InSameSlot(two, 30000, 30000, 60500, 60500) && MwSameSlotCore.InSameSlot(two, 30000, 30000, 31000, 500),
            "sameslot: a slot never sees outside the windows; two points outside every slot are left alone");
        Chk(MwSameSlotCore.InSameSlot(two, float.NaN, 1100, 60500, 60500) && MwSameSlotCore.InSameSlot(two, 1100, 1100, 60500, float.NaN), "sameslot: an unknown position is never filtered");
        Chk(MwSameSlotCore.InSameSlot(lap, 100, 500, 900, 500) && MwSameSlotCore.InSameSlot(lap, 900, 500, 1700, 500) && !MwSameSlotCore.InSameSlot(lap, 100, 500, 1700, 500),
            "sameslot: overlapping rectangles (nothing moved yet): one slot must hold both");
        Chk(MwSameSlotCore.InSameSlot(two, 1000, 1000, 1999.9f, 1999.9f) && !MwSameSlotCore.InSameSlot(two, 1000, 1000, 2000, 1500) && MwSameSlotCore.SlotOf(two, 1000, 1000) == 1 && MwSameSlotCore.SlotOf(two, 2000, 1000) == 0
            && MwSameSlotCore.SlotOf(two, 60999, 60000) == 2 && MwSameSlotCore.SlotOf(null, 0, 0) == 0 && MwSameSlotCore.SlotOf(lap, 900, 500) == 1, "sameslot: half-open rectangles, SlotOf");
        MwSameSlotCore.Entry[] src = { new MwSameSlotCore.Entry { Id = 1, X0 = 0, Z0 = 0, X1 = 10, Z1 = 10 }, new MwSameSlotCore.Entry { Id = 2, X0 = 50, Z0 = 0, X1 = 60, Z1 = 10 } };
        MwSameSlotCore.Table still = new MwSameSlotCore.Table(src, 2, false);
        Chk(MwSameSlotCore.InSameSlot(still, 5, 5, 55, 5) && MwSameSlotCore.InSameSlot(still, 5, 5, 30, 5) && MwSameSlotCore.SlotOf(still, 55, 5) == 2 && !still.Moved,
            "sameslot: before a masked slide has moved content the slots lie in one real world: nothing is separated");
        MwSameSlotCore.Table snap = new MwSameSlotCore.Table(src, 2, true);
        src[1].X0 = 0; src[1].X1 = 10;   // the tracker reuses its buffer: the snapshot must not follow
        Chk(!MwSameSlotCore.InSameSlot(snap, 5, 5, 55, 5) && MwSameSlotCore.SlotOf(snap, 55, 5) == 2 && snap.N == 2, "sameslot: the table is a snapshot");
        Random rnd = new Random(562);
        int bad = 0;
        for (int i = 0; i < 20000; i++)
        {
            float ax = rnd.Next(2500), az = rnd.Next(1200), bx = rnd.Next(2500), bz = rnd.Next(1200);
            bool ab = MwSameSlotCore.InSameSlot(lap, ax, az, bx, bz);
            int sa = MwSameSlotCore.SlotOf(lap, ax, az), sb = MwSameSlotCore.SlotOf(lap, bx, bz);
            if (ab != MwSameSlotCore.InSameSlot(lap, bx, bz, ax, az) || !MwSameSlotCore.InSameSlot(lap, ax, az, ax, az)) bad++;
            if ((sa == 0) != (sb == 0) && ab) bad++;        // in a slot and in none: never together
            if (sa == 0 && sb == 0 && !ab) bad++;
        }
        Chk(bad == 0, "sameslot fuzz: symmetric, reflexive, in-a-slot never with in-none (" + bad + " bad)");
    }
}
