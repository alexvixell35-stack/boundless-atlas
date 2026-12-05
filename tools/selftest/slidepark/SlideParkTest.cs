using System;
using System.Collections.Generic;
using Atlas;

static class SlideParkTest
{
    static int checks, fails;
    static void Chk(bool ok, string what) { checks++; if (!ok) { fails++; Console.WriteLine("FAIL " + what); } }

    static int Main()
    {
        float[] b = { 0f, 1024f, 0f, 1024f };
        // one-way slide (-64, 0): positions move by -64, x in [0, 64) leaves
        Chk(SlideParkCore.Dropped(b, 10f, 500f, -64, 0), "a point at x 10 leaves with (-64, 0)");
        Chk(!SlideParkCore.Dropped(b, 64f, 500f, -64, 0), "a point at x 64 stays (lands on 0)");
        Chk(!SlideParkCore.Dropped(b, 2000f, 500f, -64, 0), "a point outside the window is not dropped");

        List<int[]> t = SlideParkCore.Targets(-96, 64);
        Chk(t.Count == 11 && t[0][0] == -96 && t[0][1] == 64, "targets: the full step first (" + t.Count + ")");
        bool signs = true, chunks = true, prog = true;
        for (int i = 0; i < t.Count; i++)
        {
            if (t[i][0] > 0 || t[i][1] < 0 || t[i][0] < -96 || t[i][1] > 64) signs = false;
            if (t[i][0] % 32 != 0 || t[i][1] % 32 != 0 || (t[i][0] == 0 && t[i][1] == 0)) chunks = false;
            if (i > 0 && Math.Abs(t[i][0]) + Math.Abs(t[i][1]) > Math.Abs(t[i - 1][0]) + Math.Abs(t[i - 1][1])) prog = false;
        }
        Chk(signs, "targets keep the signs and never pass the asked step");
        Chk(chunks, "targets are whole chunks, never (0, 0)");
        Chk(prog, "targets ordered by progress, largest first");
        Chk(SlideParkCore.Targets(0, 0).Count == 0, "no target for (0, 0)");
        Chk(SlideParkCore.Targets(32, 0).Count == 1, "one chunk: one target");

        // household Sim at x 40: (-64, 0) drops it, (-32, 0) keeps it (lands on 8)
        List<float[]> hh = new List<float[]> { new float[] { 40f, 500f } };
        int[] c = SlideParkCore.Choose(b, hh, -64, 0);
        Chk(c != null && c[0] == -32 && c[1] == 0, "household at x 40: the smaller step (-32, 0) is taken");
        Chk(SlideParkCore.Clear(b, hh, c[0], c[1]), "the chosen step drops no household point");
        // household at x 10: every step west drops it; the z half of a diagonal still goes
        hh[0] = new float[] { 10f, 500f };
        Chk(SlideParkCore.Choose(b, hh, -64, 0) == null, "household at x 10: no west step clears it (the hub waits)");
        c = SlideParkCore.Choose(b, hh, -64, 64);
        Chk(c != null && c[0] == 0 && c[1] == 64, "household at x 10: the z part (0, 64) of (-64, 64) is taken");
        Chk(SlideParkCore.Choose(b, new List<float[]>(), -64, 64)[0] == -64, "no household: the asked step");

        // parking: an NPC at x 10 is parked, follows (-64, 0) to -54, (+64, 0) brings it back to 10 inside the window
        List<SlideParkCore.Parked> parked = new List<SlideParkCore.Parked>();
        SlideParkCore.Add(parked, new SlideParkCore.Parked(7, 10f, 3f, 500f, "npc"));
        SlideParkCore.Add(parked, new SlideParkCore.Parked(7, 11f, 3f, 500f, "npc again"));
        Chk(parked.Count == 1 && parked[0].X == 11f, "one entry per id, the later park wins");
        SlideParkCore.Add(parked, new SlideParkCore.Parked(8, 20f, 3f, 600f, "obj"));
        SlideParkCore.Shift(parked, -64, 0);
        Chk(SlideParkCore.TakeDue(parked, b).Count == 0 && parked.Count == 2, "after the slide both are outside: nothing due");
        Chk(parked[0].X == -53f && parked[1].X == -44f && parked[0].Z == 500f, "positions follow the slide");
        SlideParkCore.Shift(parked, 32, 0);
        List<SlideParkCore.Parked> due = SlideParkCore.TakeDue(parked, b);
        Chk(due.Count == 0, "a half step back: x -21 / -12 still outside");
        SlideParkCore.Shift(parked, 32, 0);
        due = SlideParkCore.TakeDue(parked, b);
        Chk(due.Count == 2 && parked.Count == 0 && due[0].Id == 7 && due[0].X == 11f && due[1].X == 20f && due[0].Y == 3f, "back in the window: both due at their old positions, the list empties");

        // §8.8.37 objects: world-lot, nobody's: parked; household-owned or in use: held (smaller step / wait); Sims,
        // inventory, parented, lot and already-out objects: not this rule's (never moved by it)
        SlideParkCore.ObjAction P = SlideParkCore.ObjAction.Park, H = SlideParkCore.ObjAction.Hold, L = SlideParkCore.ObjAction.Leave;
        Chk(SlideParkCore.ObjectRule(false, true, false, false, true, false, false) == P, "object: world lot, in the world, nobody's: parked");
        Chk(SlideParkCore.ObjectRule(false, true, false, false, true, false, true) == H, "object: owned by a household-scope Sim: held, never parked");
        Chk(SlideParkCore.ObjectRule(false, true, false, false, true, true, false) == H, "object: in use by a Sim: held, never parked");
        Chk(SlideParkCore.ObjectRule(false, true, true, false, true, false, false) == L, "object: in an inventory: never parked");
        Chk(SlideParkCore.ObjectRule(false, true, false, true, true, false, false) == L, "object: parented (on a Sim or a slot): never parked");
        Chk(SlideParkCore.ObjectRule(false, true, false, false, false, false, false) == L, "object: on an ordinary lot: the lot's page-out, not parked");
        Chk(SlideParkCore.ObjectRule(true, true, false, false, true, false, false) == L, "a Sim: the Sim rule, not the object rule");
        Chk(SlideParkCore.ObjectRule(false, false, false, false, true, false, false) == L, "object already out of the world: not ours");
        Chk(SlideParkCore.ObjectRule(false, true, true, true, true, true, true) == L, "inventory wins over use and ownership: never moved");
        // a held object counts as a household point: the step that keeps it inside is taken
        List<float[]> held = new List<float[]> { new float[] { 40f, 500f } };
        c = SlideParkCore.Choose(b, held, -64, 0);
        Chk(c != null && c[0] == -32, "held object at x 40: the smaller step (-32, 0), as for a household Sim");
        // re-entry: a parked object at z 100 follows (0, -256) to -156 and is due after (0, +256)
        List<SlideParkCore.Parked> objs = new List<SlideParkCore.Parked>();
        SlideParkCore.Add(objs, new SlideParkCore.Parked(0xF87500F5F88B72F0UL, 500f, 0f, 100f, "pond-side object"));
        SlideParkCore.Shift(objs, 0, -256);
        Chk(SlideParkCore.TakeDue(objs, b).Count == 0 && objs[0].Z == -156f, "parked object after the slide: outside, not due");
        SlideParkCore.Shift(objs, 0, 256);
        due = SlideParkCore.TakeDue(objs, b);
        Chk(due.Count == 1 && objs.Count == 0 && due[0].Z == 100f && due[0].Id == 0xF87500F5F88B72F0UL, "parked object back in the window: due at its old position (AddToWorld)");

        // a slide refused after the park step never ran: the parked Sim is still inside the window, due at (0, 0)
        List<SlideParkCore.Parked> late = new List<SlideParkCore.Parked>();
        SlideParkCore.Add(late, new SlideParkCore.Parked(7UL, 10f, 0f, 500f, "npc"));
        SlideParkCore.Shift(late, 0, 0, 0, 0);
        due = SlideParkCore.TakeDue(late, b);
        Chk(due.Count == 1 && late.Count == 0 && due[0].X == 10f && due[0].Z == 500f, "a Sim parked for a slide that did not run is due at once, at its place");
        SlideParkCore.Parked tl = new SlideParkCore.Parked(8UL, 10f, 0f, 500f, "npc"); SlideParkCore.ToTile(tl, -256, 0); SlideParkCore.Add(late, tl);
        SlideParkCore.Shift(late, 0, 0, -256, 0);
        due = SlideParkCore.TakeDue(late, b);
        Chk(due.Count == 1 && due[0].X == 10f && due[0].Z == 500f, "the same with a tile-local record at a slid window: placed where it stood");

        // leaving-strip lots: the script half counts shells as the native gate does (P1's dropped lot, born paged and empty)
        Chk(SlideParkCore.LeavingLot(true, false, false, false) == SlideParkCore.LotAction.Shell, "leaving lot: P1's dropped lot is a shell");
        Chk(SlideParkCore.LeavingLot(false, false, true, false) == SlideParkCore.LotAction.Shell, "leaving lot: a born-paged lot still empty is a shell, never paged out by P1");
        Chk(SlideParkCore.LeavingLot(false, false, true, true) == SlideParkCore.LotAction.Shell, "leaving lot: a born-empty shell does not ask P1 at all");
        Chk(SlideParkCore.LeavingLot(false, true, true, false) == SlideParkCore.LotAction.Refuse, "leaving lot: a household-held lot refuses even when born empty");
        Chk(SlideParkCore.LeavingLot(false, true, false, false) == SlideParkCore.LotAction.Refuse && SlideParkCore.LeavingLot(false, false, false, true) == SlideParkCore.LotAction.Refuse, "leaving lot: the household rule and P1's refusal refuse");
        Chk(SlideParkCore.LeavingLot(false, false, false, false) == SlideParkCore.LotAction.Page, "leaving lot: an ordinary loaded lot is paged out first");

        // the plan for the loaded lots of the leaving strip (G-696)
        Chk(SlideParkCore.LeavingPlan(0, 0, true, true) == SlideParkCore.LotPlan.Go && SlideParkCore.LeavingPlan(0, 0, false, false) == SlideParkCore.LotPlan.Go, "leaving plan: only shells, the slide goes on");
        Chk(SlideParkCore.LeavingPlan(1, 0, true, false) == SlideParkCore.LotPlan.PageEach && SlideParkCore.LeavingPlan(1, 0, true, true) == SlideParkCore.LotPlan.PageEach, "leaving plan: one loaded lot is paged out");
        Chk(SlideParkCore.LeavingPlan(2, 0, true, false) == SlideParkCore.LotPlan.OverPager, "leaving plan: two loaded lots are over the one page of a P1 that cannot park");
        Chk(SlideParkCore.LeavingPlan(2, 0, true, true) == SlideParkCore.LotPlan.PageEach && SlideParkCore.LeavingPlan(5, 0, true, true) == SlideParkCore.LotPlan.PageEach, "leaving plan: P1 parks, every loaded lot is paged out");
        Chk(SlideParkCore.LeavingPlan(2, 0, false, true) == SlideParkCore.LotPlan.Classified && SlideParkCore.LeavingPlan(2, 0, false, false) == SlideParkCore.LotPlan.Classified, "leaving plan: a dry look pages nothing");

        // re-born (docs/071) and the window: mayReBorn is ReBorn.May before the page-out, dropped is PagedLots.IsDropped
        // clean -> re-born: the driver pages the lot out, born takes it, it is no longer dropped and the slide goes on
        Chk(!SlideParkCore.Holds(true, false, true), "clean lot: it may be re-born, so it does not hold the driver's window");
        Chk(SlideParkCore.LeavingPlan(1, 0, true, true) == SlideParkCore.LotPlan.PageEach && SlideParkCore.LeavingPlan(3, 0, true, true) == SlideParkCore.LotPlan.PageEach, "clean lots: the driver's slide pages each out for born");
        Chk(SlideParkCore.LeavingPlan(1, 0, false, true) == SlideParkCore.LotPlan.Classified, "clean lot: the driver's dry look passes and pages nothing");
        Chk(!SlideParkCore.Holds(true, false, true) && SlideParkCore.LeavingPlan(0, 0, true, true) == SlideParkCore.LotPlan.Go, "clean lot re-born: an empty born lot, not dropped; the next look goes on");
        // dirty -> hold: today's rule. The driver never drops the lot, and never leaves a dropped one behind
        Chk(SlideParkCore.Holds(true, false, false), "dirty lot: it may not be re-born, so it holds the driver's window");
        Chk(SlideParkCore.Holds(true, true, true) && SlideParkCore.Holds(true, true, false), "a lot that stayed P1's (still dropped) holds the driver's window, whatever born said before");
        Chk(SlideParkCore.LeavingPlan(1, 1, true, true) == SlideParkCore.LotPlan.Hold && SlideParkCore.LeavingPlan(1, 1, false, true) == SlideParkCore.LotPlan.Hold && SlideParkCore.LeavingPlan(1, 1, true, false) == SlideParkCore.LotPlan.Hold,
            "dirty lot: the window is held on the dry look and on the slide, nothing paged (a dropped lot outside the window would refuse every save)");
        Chk(SlideParkCore.LeavingPlan(3, 1, true, true) == SlideParkCore.LotPlan.Hold, "one dirty lot among clean ones holds the window, and no clean one is paged for it");
        Chk(SlideParkCore.LeavingPlan(0, 1, true, true) == SlideParkCore.LotPlan.Hold && SlideParkCore.LeavingPlan(0, 1, false, true) == SlideParkCore.LotPlan.Hold, "a dropped lot holds the window with no loaded lot beside it");
        // a test command is never held: it may leave a lot dropped, as before (J16 records why the driver holds)
        Chk(!SlideParkCore.Holds(false, false, false) && !SlideParkCore.Holds(false, true, false) && !SlideParkCore.Holds(false, true, true), "a test command is not held by a dirty or a dropped lot");

        // MW-2: one slot slides alone. Only its own records follow the step and are measured against its window
        {
            float[] sb = { 0f, 512f, 0f, 512f };   // the window of slot 1
            SlideParkCore.Parked mine = new SlideParkCore.Parked(1, 600f, 0f, 100f, null), other = new SlideParkCore.Parked(2, 100f, 0f, 100f, null),
                whole = new SlideParkCore.Parked(3, 700f, 0f, 100f, null), tile = new SlideParkCore.Parked(4, 600f, 0f, 200f, null);
            mine.Slot = 1; other.Slot = 2; tile.Slot = 1;
            SlideParkCore.ToTile(tile, 0, 0);
            List<SlideParkCore.Parked> ps = new List<SlideParkCore.Parked>(new SlideParkCore.Parked[] { mine, other, whole, tile });
            SlideParkCore.Shift(ps, -256, 0, -256, 0, 1);   // slot 1 steps west: its frame is the window shift plus its extra
            Chk(mine.X == 344f && tile.X == 344f && tile.Z == 200f && other.X == 100f && whole.X == 700f, "slot slide: the slot's own records take the step (a tile-local one its frame), another slot's and the whole window's stand");
            List<SlideParkCore.Parked> back = SlideParkCore.TakeDue(ps, sb, 1);
            Chk(back.Count == 2 && back[0] == mine && back[1] == tile && ps.Count == 2, "slot slide: its own records inside its window come back; another slot's record that reads inside this window does not");
            SlideParkCore.Shift(ps, 256, 0, 0, 0, 0);       // the whole window slides: every record follows
            back = SlideParkCore.TakeDue(ps, sb, 0);
            Chk(other.X == 356f && whole.X == 956f && back.Count == 1 && back[0] == other && ps.Count == 1, "whole-window slide: every record follows and is measured, whatever slot parked it (as before)");
        }
        Console.WriteLine("slidepark self-check: " + (fails == 0 ? "PASS" : "FAIL") + " (" + checks + " checks, " + fails + " failed)");
        return fails == 0 ? 0 : 1;
    }
}
