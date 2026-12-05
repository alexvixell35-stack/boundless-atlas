using System;

namespace Atlas
{
    // The slide driver's decisions (docs/022 §8.1 trigger, §8.8.54; [Rebase] AutoSlide, default 0). Pure, offline-tested
    // (tools/selftest/slidedrive); the game binder is Rebase.DriveTick. The window follows the selected Sim: when it comes
    // within EdgeM of a window edge the driver asks the hub for a one-axis slide of one terrain cell toward the centre: the
    // step [Rebase] StripPrebuild builds ahead (rebase-strip-pre.inl), so its strip is a hit. The driver only asks: every
    // rule of the hub and of the native gate still decides.
    //
    // Household rule: household, selected and unknown-scope Sims are never dropped (the hub's SlideParkCore.Choose). A
    // household Sim in the column the step would drop makes the step smaller or holds the window; nobody is left behind,
    // moved or frozen (the interim answer to docs/030 G-207). The player is told once per hold.
    public static class SlideDriveCore
    {
        public const int kCell = 256;                    // R-8 / R-9 move whole terrain cells; one cell per slide
        public const long kRetryUs = 10000000L;          // back-off after a refusal, per direction: 10 s, doubled each time
        public const long kRetryMaxUs = 600000000L;      // at most 10 min
        public const long kSettleUs = 2000000L;          // after a slide that ran: the entered strip and its lots get this long
        public const long kHoldTellUs = 10000000L;       // the household holds the window this long before the player is told
        public const long kHoldPollUs = 1000000L;        // while it holds, the household is looked at again this often (the look walks every object)

        // The trigger distance on one axis. A step must never leave the viewer inside the opposite trigger, or the
        // window would slide back and forth: at most half the window less one cell. A window of two cells (a 512 m slot,
        // handoff mw2-mask-1204 §17.5 item 7) gets a quarter cell: a step leaves the viewer 192 m from the opposite edge,
        // 128 m past its trigger.
        public static int EdgeOf(float lo, float hi, int edgeM)
        {
            int max = (int)Math.Floor(((double)hi - lo) / 2) - kCell;
            if (max <= 0 && (double)hi - lo >= 2 * kCell) max = kCell / 4;
            int e = edgeM < max ? edgeM : max;
            return e > 0 ? e : 0;
        }

        // The step on one axis for a viewer at v: 0 when it is farther than the trigger from both edges (or outside the
        // window), else one cell toward the centre. A slide adds its step to every position, so a viewer near the high
        // edge gets a negative step. A viewer still inside the trigger after it is asked again (same direction).
        public static int AxisStep(float lo, float hi, float v, int edgeM)
        {
            if (!(v >= lo && v < hi)) return 0;
            int e = EdgeOf(lo, hi, edgeM);
            if (e <= 0 || Near(lo, hi, v) > e) return 0;
            return ((double)lo + hi) / 2 > v ? kCell : -kCell;
        }
        static double Near(float lo, float hi, float v) { double a = (double)v - lo, b = (double)hi - v; return a < b ? a : b; }

        // The window box b = { x0, x1, z0, z1 }. One axis per slide (R-9 builds one strip per step): the axis whose edge
        // is nearer, x on a tie. null: no slide wanted, or the viewer is not in the window.
        public static int[] Want(float[] b, float vx, float vz, int edgeM)
        {
            if (!(vx >= b[0] && vx < b[1] && vz >= b[2] && vz < b[3])) return null;
            int sx = AxisStep(b[0], b[1], vx, edgeM), sz = AxisStep(b[2], b[3], vz, edgeM);
            if (sx == 0 && sz == 0) return null;
            if (sx != 0 && sz != 0) { if (Near(b[0], b[1], vx) <= Near(b[2], b[3], vz)) sz = 0; else sx = 0; }
            return new int[] { sx, sz };
        }

        // The set's low edge: the window's place in the set is minus the shift and R-9 has no source below 0
        // (r9-source-range), so the shift never goes above 0. The high edge is not known here: the native dry run
        // answers it (State.SetEdge).
        public static int ClipLow(int step, int shiftNow)
        {
            if (step <= 0 || shiftNow + step <= 0) return step;
            return WholeCells(-shiftNow);
        }
        public static int WholeCells(int step) { return step / kCell * kCell; }

        public const int kDirs = 4;
        public static int Dir(int dx, int dz) { return dx > 0 ? 0 : dx < 0 ? 1 : dz > 0 ? 2 : 3; }
        static readonly string[] kOff = { "not live mode", "Edit Town", "a save or a trip is running", "a rebase command is running", "the session is damaged", "window restore is off (a slid save could not be loaded again)", "an entered strip is still being built" };
        // Why the driver may not ask now; null = it may. Order: the cheapest and the most lasting first.
        public static string Off(bool live, bool editTown, bool saveOrTravel, bool busy, bool damaged, bool restoreOn, int stripPending)
        {
            return !live ? kOff[0] : editTown ? kOff[1] : saveOrTravel ? kOff[2] : busy ? kOff[3] : damaged ? kOff[4] : !restoreOn ? kOff[5] : stripPending > 0 ? kOff[6] : null;
        }

        // What the driver remembers between ticks. One per world; Clear at world start.
        public sealed class State
        {
            readonly long[] mNext = new long[kDirs], mWait = new long[kDirs];
            readonly bool[] mClosed = new bool[kDirs];
            readonly int[] mClosedShift = new int[kDirs];
            readonly int[] mLowest = new int[2];   // the lowest shift each axis has stood at this session (0 = the set origin)
            long mSettle, mHoldFrom;
            bool mHolding, mTold;
            public int Asked, Passed, Refused, Edges, Holds;

            public void Clear()
            {
                for (int i = 0; i < kDirs; i++) { mNext[i] = mWait[i] = 0; mClosed[i] = false; mClosedShift[i] = 0; }
                mSettle = mHoldFrom = 0; mHolding = mTold = false; Asked = Passed = Refused = Edges = Holds = 0;
                mLowest[0] = mLowest[1] = 0;
            }

            // The window stands at this shift, so that part of the set exists. A step past the lowest shift seen enters a
            // part the window has not been in: the native dry run says first whether there is world there (the set's high
            // edge), before the hub parks or pages anything for it.
            public void Reached(int axis, int shift) { if (shift < mLowest[axis]) mLowest[axis] = shift; }
            public bool NeedProbe(int axis, int shiftAfter) { return shiftAfter < mLowest[axis]; }

            // shiftOnAxis: the window shift on the step's axis now. A direction closed at the set edge opens again only
            // when the window has moved on that axis.
            public bool MayAsk(int dir, int shiftOnAxis, long nowUs)
            {
                if (mClosed[dir]) { if (mClosedShift[dir] == shiftOnAxis) return false; mClosed[dir] = false; }
                return nowUs >= mSettle && nowUs >= mNext[dir];
            }
            public bool Closed(int dir, int shiftOnAxis) { return mClosed[dir] && mClosedShift[dir] == shiftOnAxis; }
            public void SetEdge(int dir, int shiftOnAxis) { mClosed[dir] = true; mClosedShift[dir] = shiftOnAxis; Edges++; }
            public void OnAsked() { Asked++; }
            public void OnPassed(int dir, long nowUs) { mWait[dir] = mNext[dir] = 0; mSettle = nowUs + kSettleUs; Unheld(); Passed++; }
            // returns the wait until the next ask in this direction
            public long OnRefused(int dir, long nowUs)
            {
                long w = mWait[dir] == 0 ? kRetryUs : mWait[dir] * 2;
                if (w > kRetryMaxUs) w = kRetryMaxUs;
                mWait[dir] = w; mNext[dir] = nowUs + w; Refused++;
                return w;
            }
            // the viewer is away from every edge: refusals are forgotten (set edges are not: the window has not moved)
            public void Idle() { for (int i = 0; i < kDirs; i++) mNext[i] = mWait[i] = 0; Unheld(); }

            // The household holds the window. 1: the hold starts (log it), 2: it has lasted kHoldTellUs (tell the player,
            // once per hold), 0: nothing new. The direction is asked again after kHoldPollUs; no back-off grows from a hold.
            public int Held(int dir, long nowUs)
            {
                if (mNext[dir] < nowUs + kHoldPollUs) mNext[dir] = nowUs + kHoldPollUs;
                if (!mHolding) { mHolding = true; mTold = false; mHoldFrom = nowUs; Holds++; return 1; }
                if (!mTold && nowUs - mHoldFrom >= kHoldTellUs) { mTold = true; return 2; }
                return 0;
            }
            public void Unheld() { mHolding = mTold = false; }
            public bool Holding { get { return mHolding; } }
        }
    }
}
