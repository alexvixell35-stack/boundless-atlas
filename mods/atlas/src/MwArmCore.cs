// MW-2 script half, pure part (docs/049 §6.1; docs/handoff/mw2-mask-1204.md §17). Offline-tested
// (tools/selftest/multiwindow). The slide's mask is armed in one place, Rebase.ArmSlot (the hub command, the slide
// driver per slot, and MW-7's cut once it is built); this is what that place knows and decides without the game:
//   Table: the slots that stand in cells of their own, each with the rectangle it was last armed for. Empty in a single
//     window, and then nothing of the script half asks it: the slide is the release's.
//   Refusal: the guard between two slots (the native gate knows one rectangle only), and no other slot is armed while
//     a slot's entered strip is still being built.
//   Find: the slot the slide driver follows, by the selected Sim's place.
//   Held: the slot a running command or a strip still being built holds (MwBudgetCore.Inputs.BusySlot).
//   Why: the names of the native slide's refusals for a slot.
//   Place: a slot's sidecar entry once content is moved: its cells in metres and its offset in cells.
//   Frame, SetWindow, LiveBox, Shown: a place's own frame for the readers that took the window's (LongRoute, LivePoint,
//     the parked objects of a save).
// Household rule: nothing here moves or waits for a Sim; a refusal leaves the mask and the window as they were.
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class MwArmCore
    {
        public const int kNoExtra = 0x7FFFFFFF;   // MultiWindowNative.Mask(-4 / -5): the cells are not one slot's

        public struct Cells { public int I0, J0, I1, J1; }   // 256 m terrain cells from the grid's origin, half open

        public sealed class Table
        {
            readonly Dictionary<int, Cells> mRect = new Dictionary<int, Cells>();
            public int Count { get { return mRect.Count; } }
            public bool Get(int slot, out Cells c) { return mRect.TryGetValue(slot, out c); }
            public void Set(int slot, Cells c) { mRect[slot] = c; }
            public void Clear() { mRect.Clear(); }
            public IEnumerable<KeyValuePair<int, Cells>> All { get { return mRect; } }
        }

        // May `slot` be armed for c? null = this table has nothing against it (the native gate still decides).
        // guard: the empty cells between two slots (MwSlotsCore.GuardCells). stripSlot: the slot whose entered strip is
        // still being built, 0 = none: its mask stays until the strip is in.
        public static string Refusal(Table t, int slot, Cells c, int guard, int stripSlot)
        {
            if (stripSlot != 0 && stripSlot != slot) return "strip-pending: the entered strip of slot " + stripSlot + " is still being built";
            foreach (KeyValuePair<int, Cells> o in t.All)
            {
                Cells q = o.Value;
                if (o.Key == slot) continue;   // its own old rectangle: a re-home replaces it
                if (!(c.I1 + guard <= q.I0 || q.I1 + guard <= c.I0 || c.J1 + guard <= q.J0 || q.J1 + guard <= c.J0))
                    return "guard: less than " + guard + " empty cells to slot " + o.Key + " at x [" + q.I0 + ", " + q.I1 + ") z [" + q.J0 + ", " + q.J1 + ")";
            }
            return null;
        }

        // the slot whose cells hold (x, z), window metres; 0 = none (the guard, or outside every slot)
        public static int Find(Table t, float x, float z)
        {
            foreach (KeyValuePair<int, Cells> o in t.All) if (In(o.Value, x, z)) return o.Key;
            return 0;
        }
        public static bool In(Cells q, float x, float z) { return x >= 256f * q.I0 && x < 256f * q.I1 && z >= 256f * q.J0 && z < 256f * q.J1; }

        // A frame (window = set + frame): the window shift plus a slot's extra. An extra that is not one slot's
        // (kNoExtra) leaves the window's frame.
        public static int Frame(int shift, int extraM) { return extraM == kNoExtra ? shift : shift + extraM; }

        // What a slot shows, in set coordinates (LongRoute's window): its cells less its frame, and their size
        public static void SetWindow(Cells c, int frameX, int frameZ, out float ox, out float oz, out float w, out float h)
        {
            ox = 256f * c.I0 - frameX; oz = 256f * c.J0 - frameZ; w = 256f * (c.I1 - c.I0); h = 256f * (c.J1 - c.J0);
        }

        // Rebase.LivePoint with a slot armed: a point is live anywhere in the whole window (another slot, the rest of
        // the world), not in the armed slot's box alone. whole: RebaseNative.Window(33..36); an atlas.asi without it
        // answers an empty box, and the armed box is all there is to ask.
        public static float[] LiveBox(float[] box, float[] whole) { return whole != null && whole[1] > whole[0] && whole[3] > whole[2] ? whole : box; }

        // Where a saved place stands at a load (Rebase.LoadParkedObjects). (setX, setZ): the place in set coordinates
        // (a tile-local record: tile * 2048 + local). The slot whose own frame puts the place inside that slot's cells
        // shows it: its id, with its frame. 0: no slot does, the window's frame. -1: the window's frame puts it inside a
        // slot that stands at another frame, so nothing shows the place now and the record stays parked.
        public delegate bool Extra(Cells c, out int exM, out int ezM);   // false: the cells are not one slot's
        public static int Shown(Table t, double setX, double setZ, int shiftX, int shiftZ, Extra extra, out int frameX, out int frameZ)
        {
            frameX = shiftX; frameZ = shiftZ;
            int hidden = 0;
            foreach (KeyValuePair<int, Cells> o in t.All)
            {
                int ex, ez;
                if (!extra(o.Value, out ex, out ez)) continue;
                if (In(o.Value, (float)(setX + shiftX + ex), (float)(setZ + shiftZ + ez))) { frameX = shiftX + ex; frameZ = shiftZ + ez; return o.Key; }
                if (In(o.Value, (float)(setX + shiftX), (float)(setZ + shiftZ))) hidden = -1;   // its cells show another place there
            }
            return hidden;
        }

        // slideSlot: the slot the running command's slide is limited to (0: the whole window, every slot waits through
        // Rebase.Busy as before). stripSlot: the slot that slid last, held while stripPending cells are not terrain-ready.
        public static int Held(bool busy, int slideSlot, int stripSlot, int stripPending)
        {
            return busy ? slideSlot : stripPending > 0 ? stripSlot : 0;
        }

        // the native slide's refusals for a slot (mwmaskcore.h); null = not one of them
        public static string Why(int code)
        {
            return code == -89 ? "mask-step-over-guard" : code == -96 ? "mask-not-cell-grid" : code == -97 ? "mask-slot-moved" : code == -98 ? "mask-needs-terrain" : null;
        }

        // A slot's sidecar entry once content is moved (MwSidecarCore.File.Moved): its cells in metres and its extra
        // shift (exM, exZ metres, MultiWindowNative.Mask(-4 / -5)) in cells. False, s untouched: the extra is not one
        // slot's or not whole cells; the entry then keeps its live rectangle and the load rule calls the line missing.
        public static bool Place(MwSidecarCore.Slot s, Cells c, int exM, int ezM)
        {
            if (exM % 256 != 0 || ezM % 256 != 0) return false;   // kNoExtra is no whole number of cells
            s.X0 = 256f * c.I0; s.Z0 = 256f * c.J0; s.X1 = 256f * c.I1; s.Z1 = 256f * c.J1;
            s.Ax = exM / 256; s.Az = ezM / 256;
            return true;
        }
    }
}
