using System;
using Atlas;

static class SlideDriveTest
{
    static int checks, fails;
    static void Chk(bool ok, string what) { checks++; if (!ok) { fails++; Console.WriteLine("FAIL " + what); } }

    static int Main()
    {
        const int C = SlideDriveCore.kCell;
        // ---- trigger distance ----
        Chk(SlideDriveCore.EdgeOf(0f, 2048f, 512) == 512, "edge: 512 fits a 2048 m window");
        Chk(SlideDriveCore.EdgeOf(0f, 2048f, 900) == 768, "edge: capped at half the window less one cell");
        Chk(SlideDriveCore.EdgeOf(0f, 512f, 512) == 64 && SlideDriveCore.EdgeOf(0f, 512f, 32) == 32 && SlideDriveCore.EdgeOf(0f, 256f, 64) == 0, "edge: a two-cell window triggers at a quarter cell, one cell never slides");
        Chk(SlideDriveCore.AxisStep(0f, 512f, 64f, 512) == 256 && SlideDriveCore.AxisStep(0f, 512f, 64f + 256f, 512) == 0 && SlideDriveCore.AxisStep(0f, 512f, 65f, 512) == 0 && SlideDriveCore.AxisStep(0f, 512f, 448f, 512) == -256 && SlideDriveCore.AxisStep(0f, 512f, 192f, 512) == 0,
            "two-cell window: a step at the trigger lands 192 m from the far edge and is not asked back");
        Chk(SlideDriveCore.EdgeOf(0f, 2048f, 0) == 0 && SlideDriveCore.EdgeOf(0f, 2048f, -5) == 0, "edge: 0 or less is off");

        // ---- one axis ----
        Chk(SlideDriveCore.AxisStep(0f, 2048f, 1536f, 512) == -256, "viewer 512 m from the high edge: one cell, -256");
        Chk(SlideDriveCore.AxisStep(0f, 2048f, 1535f, 512) == 0, "viewer 513 m from the high edge: no step");
        Chk(SlideDriveCore.AxisStep(0f, 2048f, 2047.5f, 512) == -256, "viewer at the high edge: still one cell (asked again after it)");
        Chk(SlideDriveCore.AxisStep(0f, 2048f, 100f, 512) == 256, "viewer 100 m from the low edge: +256");
        Chk(SlideDriveCore.AxisStep(0f, 2048f, -5f, 512) == 0 && SlideDriveCore.AxisStep(0f, 2048f, 2048f, 512) == 0 && SlideDriveCore.AxisStep(0f, 2048f, float.NaN, 512) == 0,
            "a viewer outside the window (or unreadable) asks for nothing");
        Chk(SlideDriveCore.AxisStep(0f, 2048f, 100f, 0) == 0, "trigger 0: off");

        // every viewer place, several windows and triggers: a step is one cell, keeps the viewer inside, moves it toward
        // the centre, and whatever is asked from where it lands goes the same way (no back and forth)
        bool cells = true, inside = true, toward = true, calm = true, fires = true; int steps = 0;
        float[] los = { 0f, 4096f, -2048f }; int[] sizes = { 512, 768, 1024, 2048, 4096 }; int[] edges = { 64, 256, 512, 768, 1000, 5000 };
        foreach (float lo in los) foreach (int size in sizes) foreach (int edge in edges)
        {
            float hi = lo + size; int e = SlideDriveCore.EdgeOf(lo, hi, edge);
            for (float v = lo; v < hi; v += 3.25f)
            {
                int s = SlideDriveCore.AxisStep(lo, hi, v, edge);
                double near = Math.Min(v - lo, hi - v), mid = (lo + (double)hi) / 2;
                if ((near <= e && e > 0) != (s != 0)) fires = false;
                if (s == 0) continue;
                steps++;
                if (Math.Abs(s) != C) cells = false;
                float after = v + s;
                if (!(after >= lo && after < hi)) inside = false;
                if (Math.Abs(mid - after) >= Math.Abs(mid - v)) toward = false;
                int again = SlideDriveCore.AxisStep(lo, hi, after, edge);
                if (again != 0 && again != s) calm = false;
            }
        }
        Chk(steps > 1000, "sweep: steps seen (" + steps + ")");
        Chk(fires, "sweep: a step exactly when the viewer is within the trigger");
        Chk(cells, "sweep: every step is one cell");
        Chk(inside, "sweep: the viewer stays inside the window");
        Chk(toward, "sweep: every step brings the viewer nearer the centre");
        Chk(calm, "sweep: a second step from where a step leaves the viewer never goes back");

        // ---- both axes ----
        float[] b = { 4096f, 6144f, 4096f, 6144f };
        Chk(SlideDriveCore.Want(b, 5000f, 5000f, 512) == null, "window centre: nothing wanted");
        int[] w = SlideDriveCore.Want(b, 6000f, 5000f, 512);
        Chk(w != null && w[0] == -256 && w[1] == 0, "near the high x edge: an x step only");
        w = SlideDriveCore.Want(b, 5000f, 4200f, 512);
        Chk(w != null && w[0] == 0 && w[1] == 256, "near the low z edge: a z step only");
        w = SlideDriveCore.Want(b, 6000f, 4200f, 512);
        Chk(w != null && w[0] == 0 && w[1] == 256, "a corner: the nearer edge first (z, 104 m against 144 m)");
        w = SlideDriveCore.Want(b, 6044f, 4196f, 512);
        Chk(w != null && w[0] == -256 && w[1] == 0, "a corner, both 100 m: x first");
        Chk(SlideDriveCore.Want(b, 6000f, 100f, 512) == null && SlideDriveCore.Want(b, 7000f, 5000f, 512) == null, "a viewer outside the window on either axis: nothing");

        // ---- the set's low edge, whole cells ----
        Chk(SlideDriveCore.ClipLow(512, 0) == 0, "low edge: the window at the set origin cannot move below it");
        Chk(SlideDriveCore.ClipLow(512, -256) == 256, "low edge: one cell left");
        Chk(SlideDriveCore.ClipLow(512, -1024) == 512 && SlideDriveCore.ClipLow(-512, 0) == -512, "low edge: room enough, and steps away from it, are untouched");
        Chk(SlideDriveCore.ClipLow(512, -100) == 0, "low edge: less than a cell left is no step");
        Chk(SlideDriveCore.WholeCells(96) == 0 && SlideDriveCore.WholeCells(-300) == -256 && SlideDriveCore.WholeCells(512) == 512, "a household-shortened step is cut to whole cells");
        Chk(SlideDriveCore.Dir(5, 0) == 0 && SlideDriveCore.Dir(-5, 0) == 1 && SlideDriveCore.Dir(0, 5) == 2 && SlideDriveCore.Dir(0, -5) == 3, "four directions");

        // ---- when the driver may not ask ----
        Chk(SlideDriveCore.Off(true, false, false, false, false, true, 0) == null, "live, idle, restore on: may ask");
        Chk(SlideDriveCore.Off(false, false, false, false, false, true, 0) != null, "not live: off");
        Chk(SlideDriveCore.Off(true, true, false, false, false, true, 0) != null, "Edit Town: off");
        Chk(SlideDriveCore.Off(true, false, true, false, false, true, 0).Contains("save"), "a save or trip running: off");
        Chk(SlideDriveCore.Off(true, false, false, true, false, true, 0) != null, "a command running: off");
        Chk(SlideDriveCore.Off(true, false, false, false, true, true, 0).Contains("damaged"), "damaged: off");
        Chk(SlideDriveCore.Off(true, false, false, false, false, false, 0).Contains("window restore"), "window restore off: no slide a save could not come back from");
        Chk(SlideDriveCore.Off(true, false, false, false, false, true, 3) != null, "strip cells pending: off");

        // ---- back-off, settle, set edge, hold ----
        SlideDriveCore.State st = new SlideDriveCore.State();
        long t = 1000;
        Chk(st.MayAsk(1, 0, t), "fresh: may ask");
        Chk(st.OnRefused(1, t) == SlideDriveCore.kRetryUs && !st.MayAsk(1, 0, t + SlideDriveCore.kRetryUs - 1) && st.MayAsk(1, 0, t + SlideDriveCore.kRetryUs), "refused: 10 s for that direction");
        Chk(st.MayAsk(0, 0, t + 1) && st.MayAsk(2, 0, t + 1), "the other directions are not held back");
        long wait = 0; for (int i = 0; i < 12; i++) wait = st.OnRefused(1, t);
        Chk(wait == SlideDriveCore.kRetryMaxUs, "refused again and again: doubled, at most 10 min");
        st.Idle();
        Chk(st.MayAsk(1, 0, t), "the viewer left the edge: refusals forgotten");
        st.OnPassed(1, t);
        Chk(!st.MayAsk(1, -512, t + SlideDriveCore.kSettleUs - 1) && !st.MayAsk(2, 0, t + 1) && st.MayAsk(1, -512, t + SlideDriveCore.kSettleUs), "after a slide: every direction waits for the strip to settle");
        t += 10 * SlideDriveCore.kSettleUs;
        st.SetEdge(1, -2048);
        Chk(!st.MayAsk(1, -2048, t) && st.Closed(1, -2048) && st.MayAsk(0, -2048, t), "set edge: that direction is closed, the way back is open");
        st.Idle();
        Chk(!st.MayAsk(1, -2048, t + SlideDriveCore.kRetryMaxUs), "set edge: stays closed however long, and after the viewer left and came back");
        Chk(st.MayAsk(1, -1536, t) && st.MayAsk(1, -2048, t), "set edge: open again once the window has moved on that axis");
        Chk(st.Held(0, t) == 1 && st.Holding && st.Held(0, t + 1) == 0, "hold: logged once when it starts");
        Chk(!st.MayAsk(0, -2048, t + SlideDriveCore.kHoldPollUs) && st.MayAsk(0, -2048, t + 1 + SlideDriveCore.kHoldPollUs), "hold: the household is looked at again a second later, not every tick");
        Chk(st.Held(0, t + SlideDriveCore.kHoldTellUs) == 2 && st.Held(0, t + 2 * SlideDriveCore.kHoldTellUs) == 0, "hold: the player is told once, after 10 s");
        st.Unheld();
        Chk(!st.Holding && st.Held(0, t) == 1, "hold over: the next one starts fresh");
        Chk(st.OnRefused(0, t) == SlideDriveCore.kRetryUs, "hold: it grew no back-off");
        st.Idle();
        st.OnPassed(0, t);
        Chk(!st.Holding && st.Asked == 0 && st.Passed == 2 && st.Refused == 14 && st.Edges == 1 && st.Holds == 2, "a slide that ran ends the hold; counters");
        st.Clear();
        Chk(st.MayAsk(1, -2048, 0) && st.Passed == 0 && st.Edges == 0, "world start: everything forgotten");
        Chk(st.NeedProbe(0, -512) && !st.NeedProbe(0, 0) && !st.NeedProbe(0, 256), "a step past the set origin's column is probed first; the origin is known");
        st.Reached(0, -1024);
        Chk(!st.NeedProbe(0, -1024) && !st.NeedProbe(0, -512) && st.NeedProbe(0, -1536) && st.NeedProbe(1, -512), "where the window has stood needs no probe; the other axis is its own");
        st.Reached(0, -512);
        Chk(st.NeedProbe(0, -1536) && !st.NeedProbe(0, -1024), "the lowest shift seen is kept");
        st.Clear();
        Chk(st.NeedProbe(0, -512), "world start: the visited range is forgotten");

        // ---- a walk across a 4096 m set with a 2048 m window (frame: window box fixed, positions carry the shift) ----
        {
            float[] box = { 0f, 2048f, 0f, 2048f };
            SlideDriveCore.State d = new SlideDriveCore.State();
            int shift = 0, slides = 0, back = 0, askedAtEdge = 0; bool lost = false; long now = 0;
            for (float setX = 1000f; setX < 4090f; setX += 1.5f, now += 1000000)
            {
                float vx = setX + shift;
                if (!(vx >= 0f && vx < 2048f)) { lost = true; break; }
                int[] want = SlideDriveCore.Want(box, vx, 1000f, 384);
                if (want == null) { d.Idle(); continue; }
                int dx = SlideDriveCore.ClipLow(want[0], shift), dir = SlideDriveCore.Dir(dx, 0);
                if (dx == 0 || !d.MayAsk(dir, shift, now)) continue;
                d.OnAsked();
                if (shift + dx < -2048) { d.SetEdge(dir, shift); askedAtEdge++; continue; }   // the native dry run: no source past the set
                if (dx > 0) back++;
                shift += dx; slides++; d.OnPassed(dir, now);
            }
            Chk(!lost, "walk east: the viewer never leaves the window");
            Chk(shift == -2048 && slides == 8 && back == 0, "walk east: eight slides of one cell, none back (" + slides + ", shift " + shift + ")");
            Chk(askedAtEdge == 1, "walk east: the set edge is asked once, then left alone (" + askedAtEdge + ")");
            // and home again: the low edge needs no dry run
            int west = 0;
            for (float setX = 4089f; setX > 5f; setX -= 1.5f, now += 1000000)
            {
                float vx = setX + shift;
                if (!(vx >= 0f && vx < 2048f)) { lost = true; break; }
                int[] want = SlideDriveCore.Want(box, vx, 1000f, 384);
                if (want == null) { d.Idle(); continue; }
                int dx = SlideDriveCore.ClipLow(want[0], shift);
                if (dx == 0 || !d.MayAsk(SlideDriveCore.Dir(dx, 0), shift, now)) continue;
                shift += dx; west++; d.OnPassed(SlideDriveCore.Dir(dx, 0), now);
            }
            Chk(!lost && shift == 0 && west == 8, "walk west: back at the set origin in eight slides, never past it (" + west + ", shift " + shift + ")");
        }

        Console.WriteLine("slidedrive self-check: " + (fails == 0 ? "PASS" : "FAIL") + " (" + checks + " checks, " + fails + " failed)");
        return fails == 0 ? 0 : 1;
    }
}
