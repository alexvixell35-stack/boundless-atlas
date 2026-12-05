// MW-2 script-half checks (mods/atlas/src/MwArmCore.cs): the slot table, the guard between two slots, the slot the
// driver follows, the slot a pending strip holds, the refusal names, the sidecar entry of a moved slot.
using System;
using Atlas;

static partial class MwTest
{
    static MwArmCore.Cells AC(int i0, int j0, int i1, int j1) { return new MwArmCore.Cells { I0 = i0, J0 = j0, I1 = i1, J1 = j1 }; }

    static void ArmTests()
    {
        MwArmCore.Table none = new MwArmCore.Table(), t = new MwArmCore.Table();
        MwArmCore.Cells got;
        Chk(none.Count == 0 && !none.Get(1, out got) && MwArmCore.Find(none, 500, 500) == 0 && MwArmCore.Refusal(none, 1, AC(0, 0, 16, 16), 1, 0) == null && MwArmCore.Refusal(none, 7, AC(2, 2, 11, 11), 1, 0) == null,
            "arm: a single window has no slot table: nothing is found and nothing is refused here (the native gate decides)");
        t.Set(1, AC(2, 2, 6, 6)); t.Set(2, AC(7, 2, 9, 4));
        Chk(t.Count == 2 && t.Get(2, out got) && got.I0 == 7 && got.J1 == 4 && !t.Get(3, out got), "arm: the table keeps each slot's cells");
        // the guard: one empty cell between two slots, on either axis, either side
        Chk(MwArmCore.Refusal(t, 3, AC(10, 2, 12, 4), 1, 0) == null && MwArmCore.Refusal(t, 3, AC(2, 7, 6, 9), 1, 0) == null && MwArmCore.Refusal(t, 3, AC(0, 0, 1, 16), 1, 0) == null && MwArmCore.Refusal(t, 3, AC(2, 0, 9, 1), 1, 0) == null,
            "arm guard: a slot one empty cell from the others, east, south, west and north of them, is not refused");
        Chk(MwArmCore.Refusal(t, 3, AC(9, 2, 11, 4), 1, 0) != null && MwArmCore.Refusal(t, 3, AC(2, 6, 6, 8), 1, 0) != null && MwArmCore.Refusal(t, 3, AC(0, 2, 2, 4), 1, 0) != null && MwArmCore.Refusal(t, 3, AC(7, 0, 9, 2), 1, 0) != null,
            "arm guard: a slot that touches another, on any of the four sides, is refused");
        Chk(MwArmCore.Refusal(t, 3, AC(4, 4, 8, 8), 1, 0) != null && MwArmCore.Refusal(t, 3, AC(0, 0, 16, 16), 1, 0) != null && MwArmCore.Refusal(t, 3, AC(6, 6, 8, 8), 1, 0) != null,
            "arm guard: an overlap, the whole grid over two slots, and a corner neighbour are refused");
        string g = MwArmCore.Refusal(t, 3, AC(9, 2, 11, 4), 1, 0);
        Chk(g != null && g.StartsWith("guard: ") && g.Contains("slot 2") && MwArmCore.Refusal(t, 3, AC(10, 2, 12, 4), 2, 0) != null && MwArmCore.Refusal(t, 3, AC(11, 2, 13, 4), 2, 0) == null,
            "arm guard: the refusal names the neighbour; a wider guard asks for more cells");
        Chk(MwArmCore.Refusal(t, 1, AC(2, 2, 6, 6), 1, 0) == null && MwArmCore.Refusal(t, 1, AC(1, 1, 5, 5), 1, 0) == null && MwArmCore.Refusal(t, 1, AC(3, 2, 7, 6), 1, 0) != null,
            "arm guard: a slot is not its own neighbour (armed again, or re-homed over its old cells); slot 2 still is");
        // a strip still being built keeps its slot's mask
        string sp = MwArmCore.Refusal(t, 2, AC(7, 2, 9, 4), 1, 1);
        Chk(sp != null && sp.StartsWith("strip-pending") && MwArmCore.Refusal(t, 1, AC(2, 2, 6, 6), 1, 1) == null && MwArmCore.Refusal(none, 5, AC(0, 0, 4, 4), 1, 1) != null && MwArmCore.Refusal(t, 2, AC(7, 2, 9, 4), 1, 0) == null,
            "arm: while a slot's entered strip is being built no other slot is armed; the same slot may be, and without a pending strip any");
        // the slot the driver follows
        Chk(MwArmCore.Find(t, 512, 512) == 1 && MwArmCore.Find(t, 1535.9f, 1535.9f) == 1 && MwArmCore.Find(t, 1536, 600) == 0 && MwArmCore.Find(t, 600, 1536) == 0 && MwArmCore.Find(t, 511.9f, 600) == 0 && MwArmCore.Find(t, 600, 511.9f) == 0,
            "arm find: a slot's cells in metres, half open on both axes");
        Chk(MwArmCore.Find(t, 1792, 512) == 2 && MwArmCore.Find(t, 2303, 1023) == 2 && MwArmCore.Find(t, 2304, 600) == 0 && MwArmCore.Find(t, 1700, 600) == 0 && MwArmCore.Find(t, 1800, 1024) == 0 && MwArmCore.Find(t, float.NaN, 600) == 0,
            "arm find: the second slot; the guard between them and an unknown position are no slot");
        t.Clear();
        Chk(t.Count == 0 && MwArmCore.Find(t, 600, 600) == 0, "arm: cleared (world quit, or the whole grid armed: one window)");
        // the slot a command or a pending strip holds
        Chk(MwArmCore.Held(true, 3, 0, 0) == 3 && MwArmCore.Held(true, 0, 0, 0) == 0 && MwArmCore.Held(true, 3, 4, 9) == 3 && MwArmCore.Held(true, 0, 4, 9) == 0,
            "held: a running command holds the slot its slide is limited to (0: every slot, through Busy), whatever strip pends");
        Chk(MwArmCore.Held(false, 0, 4, 9) == 4 && MwArmCore.Held(false, 0, 4, 1) == 4 && MwArmCore.Held(false, 0, 4, 0) == 0 && MwArmCore.Held(false, 0, 0, 9) == 0 && MwArmCore.Held(false, 3, 4, 0) == 0 && MwArmCore.Held(false, 0, 0, 0) == 0,
            "held: after the command the slot that slid stays held while strip cells pend; the whole window's strip holds no single slot");
        // the native slide's refusals for a slot
        Chk(MwArmCore.Why(-89) == "mask-step-over-guard" && MwArmCore.Why(-96) == "mask-not-cell-grid" && MwArmCore.Why(-97) == "mask-slot-moved" && MwArmCore.Why(-98) == "mask-needs-terrain", "why: the four refusals of a slot's slide by name");
        Chk(MwArmCore.Why(-5) == null && MwArmCore.Why(-1) == null && MwArmCore.Why(-95) == null && MwArmCore.Why(-99) == null && MwArmCore.Why(-90) == null && MwArmCore.Why(0) == null && MwArmCore.Why(1) == null, "why: every other result is left to the hub's own line");
        // the sidecar entry of a slot once content is moved
        MwSidecarCore.Slot s = new MwSidecarCore.Slot { Id = 1, X0 = 5000.5f, Z0 = 5100.5f, X1 = 5900, Z1 = 5800 };
        Chk(MwArmCore.Place(s, AC(18, 17, 22, 20), -512, 256) && s.X0 == 4608 && s.Z0 == 4352 && s.X1 == 5632 && s.Z1 == 5120 && s.Ax == -2 && s.Az == 1, "place: a moved slot is written as its cells in metres, with its extra in cells (x and z apart)");
        MwSidecarCore.Slot k = new MwSidecarCore.Slot { Id = 2, X0 = 5000.5f, Z0 = 5100.5f, X1 = 5900, Z1 = 5800 };
        Chk(!MwArmCore.Place(k, AC(18, 17, 22, 20), MwArmCore.kNoExtra, 0) && !MwArmCore.Place(k, AC(18, 17, 22, 20), 0, MwArmCore.kNoExtra) && !MwArmCore.Place(k, AC(18, 17, 22, 20), 100, 0) && !MwArmCore.Place(k, AC(18, 17, 22, 20), 0, -300)
            && k.X0 == 5000.5f && k.Z1 == 5800 && k.Ax == 0 && k.Az == 0, "place: cells that are not one slot's, or an extra that is not whole cells, leave the entry as it was");
        Chk(MwArmCore.Place(k, AC(16, 16, 18, 18), 0, 0) && k.X0 == 4096 && k.X1 == 4608 && k.Ax == 0 && k.Az == 0, "place: a slot at home has offset 0 and its cells");
        // a moved line built this way passes the load rule's geometry; the same slots on live rectangles do not
        MwSidecarCore.File f = new MwSidecarCore.File { Key = "k", Ticks = 1, Moved = true };
        MwSidecarCore.Slot a = new MwSidecarCore.Slot { Id = 1, Tier = 1024 }, b = new MwSidecarCore.Slot { Id = 2, Tier = 512 };
        MwArmCore.Place(a, AC(18, 17, 22, 21), -512, 0); MwArmCore.Place(b, AC(23, 17, 25, 19), 0, 256);
        f.Slots.Add(a); f.Slots.Add(b);
        string why;
        MwSidecarCore.File back = MwSidecarCore.Parse(MwSidecarCore.Line(f), out why);
        Chk(MwSidecarCore.Check(f, 8192, 8192) == null && back != null && back.Moved && back.Slots[0].Ax == -2 && back.Slots[1].Az == 1 && back.Slots[1].X0 == 5888, "place: two placed slots a guard apart make a moved line the load rule accepts, offsets kept through the line");
        b.X0 += 3.5f;
        Chk(MwSidecarCore.Check(f, 8192, 8192) != null, "place: a moved line with a slot left on its live rectangle is not accepted (off the cell grid)");
    }
}
