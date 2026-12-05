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
        // ---- a place's own frame, for the readers that took the window's (LongRoute, LivePoint, the parked objects of a save) ----
        Chk(MwArmCore.Frame(-512, 256) == -256 && MwArmCore.Frame(-512, 0) == -512 && MwArmCore.Frame(0, -1024) == -1024 && MwArmCore.Frame(768, MwArmCore.kNoExtra) == 768,
            "frame: the window shift plus the slot's extra; cells that are not one slot's leave the window shift");
        float ox, oz, w, h;
        MwArmCore.SetWindow(AC(18, 17, 22, 20), -3584, -4096, out ox, out oz, out w, out h);   // cells x [4608, 5632) z [4352, 5120) of the window; set = window - frame
        Chk(ox == 8192 && oz == 8448 && w == 1024 && h == 768, "set window: a slot shows its cells less its own frame, x and z apart; its size is its cells'");
        float[] box = { 512, 1536, 512, 1536 }, whole = { 0, 4096, 0, 4096 }, empty = { 0, 0, 0, 0 }, thin = { 7, 7, 0, 4096 }, flat = { 0, 4096, 5, 5 };
        Chk(MwArmCore.LiveBox(box, whole) == whole && MwArmCore.LiveBox(box, empty) == box && MwArmCore.LiveBox(box, thin) == box && MwArmCore.LiveBox(box, flat) == box && MwArmCore.LiveBox(box, null) == box,
            "live box: with a slot armed a point is live in the whole window; an atlas.asi that answers no whole window leaves the armed box");
        // the parked objects of a save: slot 1 stands at an extra of (256, 0), slot 2 at home; the window shift is (-4096, 0)
        MwArmCore.Table t2 = new MwArmCore.Table();
        t2.Set(1, AC(2, 2, 6, 6)); t2.Set(2, AC(8, 2, 10, 4));
        int e1x = 256, e1z = 0; bool one1 = true;
        MwArmCore.Extra ext = delegate(MwArmCore.Cells c, out int ex, out int ez) { ex = c.I0 == 2 ? e1x : 0; ez = c.I0 == 2 ? e1z : 0; return c.I0 != 2 || one1; };
        int fx, fz;
        Chk(MwArmCore.Shown(t2, 4440, 700, -4096, 0, ext, out fx, out fz) == 1 && fx == -3840 && fz == 0, "shown: a place the moved slot shows in its own frame (600, 700) is that slot's, with the slot's frame");
        Chk(MwArmCore.Shown(t2, 6196, 600, -4096, 0, ext, out fx, out fz) == 2 && fx == -4096 && fz == 0, "shown: a place in a slot at home is that slot's, in the window's frame");
        Chk(MwArmCore.Shown(t2, 7096, 3000, -4096, 0, ext, out fx, out fz) == 0 && fx == -4096 && fz == 0, "shown: a place no slot shows stands in the window's frame");
        Chk(MwArmCore.Shown(t2, 5496, 700, -4096, 0, ext, out fx, out fz) == -1, "shown: a place the window's frame puts inside the moved slot's cells, which show another place there, is not shown: it stays parked");
        e1x = 0; e1z = -256;
        Chk(MwArmCore.Shown(t2, 4696, 1656, -4096, 0, ext, out fx, out fz) == 1 && fx == -4096 && fz == -256, "shown: the same on z");
        one1 = false;
        Chk(MwArmCore.Shown(t2, 4796, 700, -4096, 0, ext, out fx, out fz) == 0 && fx == -4096 && MwArmCore.Shown(new MwArmCore.Table(), 4796, 700, -4096, 0, ext, out fx, out fz) == 0 && fx == -4096,
            "shown: cells that are not one slot's take no record; without a slot table every place stands in the window's frame (the load of before)");
    }
}
