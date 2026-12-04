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

        Console.WriteLine("slidepark self-check: " + (fails == 0 ? "PASS" : "FAIL") + " (" + checks + " checks, " + fails + " failed)");
        return fails == 0 ? 0 : 1;
    }
}
