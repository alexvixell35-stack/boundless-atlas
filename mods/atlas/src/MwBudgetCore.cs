// MW-5 budget controller, pure part (docs/049 §5, §9, G-572; docs/handoff/mw-next-1204.md). Offline-tested
// (tools/selftest/multiwindow). Sizes every window from memory:
//   Budget: B = min(largest free block - 800, 700 - growth since load) - 100 MB (§5), minus the content still queued
//     for page-in (it has not reached the measured numbers yet). An unknown input drops its term; all unknown = unknown B:
//     no optional step either way.
//   Cost model (§9): content rate x area per window; the rows of the §9 table are reproduced by CostMB (self-test).
//   High-water model (G-572): a shrink never returns address space (Boehm grows in steps and never shrinks, EA's heap
//     cores stay), so HighWaterMB only rises. A grow is charged against B only for the part above the high-water mark;
//     a shrink adds headroom (HighWaterMB - LiveMB) that later growth reuses for free, and it stops once B + headroom >= 0.
//   Order (§5): required tiers always (never a household cut; Pressure says they do not fit); grow the render distance
//     back, then the camera window, then the secondaries smallest first, one tier step each; shrink in reverse.
//   Limits: grow only when B stays above +100 MB after it; shrink after B < 0 for 10 s; one tier step per window per
//     20 s; one strip or tile cut per slot per 5 s (TryCut); nothing optional while Busy (slide, save, travel, CAS, build);
//     a slide limited to one slot (BusySlot, MW-2) holds that window's optional steps and cuts only.
//   Fog follows the camera window's render radius R: start R - 128 m, end R + 256 m; the stand-in ring starts at R.
// Household rule: a window never goes below its required tier (the tier its household Sims' extent needs), whatever B.
// Logging only today (MultiWindow.cs, [MultiWindow] Budget=1): the tiers it picks are logged, not applied.
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class MwBudgetCore
    {
        public const int kVersion = 1;
        public const int kGrowthLineMB = 800, kGrowthCapMB = 700, kSaveMarginMB = 100, kGrowKeepMB = 100;   // §5
        public const int kShrinkAfterMs = 10000, kStepGapMs = 20000, kCutGapMs = 5000;                       // §5 rate limits
        public const int kCameraTier = 2048, kSecondaryTier = 1024, kSecondaryMax = 2048, kStepM = 512;      // §2.3, §5
        public const int kRenderStepM = 256, kRenderFloorM = 768;   // render radius steps; floor = the 1536 m camera window of §9
        // content rates in MB per km2, low and high (docs/049 fact 20, §9) [inferred there, unmeasured: G-560, G-572]
        public const float kD3Lo = 46f, kD3Hi = 103f, kD2Lo = 28f, kD2Hi = 61f, kD1Lo = 9.5f, kD1Hi = 16.4f;
        public const float kImpLo = 11f, kImpHi = 37f;            // imposters: 36-122 MB over the 3.29 km2 of a 2048 m window
        public const float kStandLo = 11f, kStandHi = 39f;        // stand-in set of the camera window, MB
        public const float kPocketLo = 1f, kPocketHi = 5f;        // MB
        public const float kLotLo = 0.61f, kLotHi = 3.03f;        // MB per queued lot: D3 rate over 75 / 34 lots per km2 (§1)

        static float Lerp(float lo, float hi, float t) { return lo + (hi - lo) * t; }
        static float Km2(float r) { return (float)(Math.PI * r * r / 1e6); }

        // content MB of one window. rate: 0 = the low content rates, 1 = the high ones. tier <= 0 = a pocket.
        // camera: D3 to 768 m, D2 to 1024 m, D1 beyond, imposters up to the 2048 m window (D1 replaces them above), stand-ins.
        // secondary: D3 256 m around its Sims (NPCs beyond are far machines), D2 for the rest, imposters.
        public static float CostMB(int tierM, bool camera, float rate)
        {
            if (tierM <= 0) return Lerp(kPocketLo, kPocketHi, rate);
            float r = tierM / 2f, r3 = Math.Min(r, camera ? 768f : 256f), r2 = camera ? Math.Min(r, 1024f) : r;
            float mb = Km2(r3) * Lerp(kD3Lo, kD3Hi, rate) + (Km2(r2) - Km2(r3)) * Lerp(kD2Lo, kD2Hi, rate);
            if (camera && r > 1024f) mb += (Km2(r) - Km2(r2)) * Lerp(kD1Lo, kD1Hi, rate);
            else mb += Km2(r) * Lerp(kImpLo, kImpHi, rate);
            return camera ? mb + Lerp(kStandLo, kStandHi, rate) : mb;
        }

        public struct Inputs
        {
            public int FreeBlockMB, GrowthMB;   // largest free block; commit growth since load; -1 = unknown
            public int QueueLots;               // lots queued for page-in and not live yet
            public bool Busy;                   // a slide of the whole window, a save, a travel, CAS or build mode
            public int BusySlot;                // MW-2: the one slot (location id) a running slide is limited to; 0 = none. Only that window's optional steps and cuts wait
            public long NowMs;
        }

        // §5 B in MB before the queue; false = every input unknown
        public static bool Budget(Inputs i, out int mb)
        {
            int a = i.FreeBlockMB >= 0 ? i.FreeBlockMB - kGrowthLineMB : int.MaxValue, b = i.GrowthMB >= 0 ? kGrowthCapMB - i.GrowthMB : int.MaxValue;
            mb = Math.Min(a, b);
            if (mb == int.MaxValue) { mb = 0; return false; }
            mb -= kSaveMarginMB;
            return true;
        }

        // required: the tier the members' extent needs (>= 512); normal: 2048 for the camera location, 1024 for the others
        public sealed class Loc { public int Id, Required, Normal; public bool Camera; }

        public sealed class Win
        {
            public int Id, Tier, Required, Normal;
            public bool Camera;
            public long LastStepMs = long.MinValue / 2, LastCutMs = long.MinValue / 2;
        }

        // the packer's answer: do these tiers (by location id) fit Q without a merge?
        public delegate bool Fits(Dictionary<int, int> tiers);

        public static int Up(int tier, int max) { int n = tier < kSecondaryMax ? tier + kStepM : tier * 2; return Math.Min(n, max); }
        public static int Down(int tier, int min) { int n = tier > kSecondaryMax ? Math.Max(kSecondaryMax, tier / 2) : tier - kStepM; return Math.Max(n, min); }

        public sealed class Controller
        {
            public float Rate = 1f;   // the high content rates until the G-572 job measures them
            public List<Win> Wins = new List<Win>();
            public float HighWaterMB, LiveMB, PendingMB, ChargedMB;
            public int BudgetMB, RenderCutM, Pockets;
            public bool Known, Pressure;
            public int Grows, Shrinks, Limited;
            public int BusySlot;   // as of the last Update (Inputs.BusySlot)
            bool SlideOf(Win w) { return BusySlot != 0 && w != null && w.Id == BusySlot; }
            long mNegSince = -1;

            public Win Find(int id) { foreach (Win w in Wins) if (w.Id == id) return w; return null; }
            Win Camera() { foreach (Win w in Wins) if (w.Camera) return w; return null; }
            public float Headroom { get { return HighWaterMB - LiveMB; } }
            // the camera window's render radius: fog start R - 128 m, end R + 256 m; the stand-in ring starts at R (§5 item 4)
            public int RenderR { get { Win c = Camera(); return c == null ? 0 : Math.Max(Math.Min(kRenderFloorM, c.Tier / 2), c.Tier / 2 - RenderCutM); } }
            public int FogStartM { get { return Math.Max(0, RenderR - 128); } }
            public int FogEndM { get { return RenderR + 256; } }
            public bool D1 { get { Win c = Camera(); return c != null && c.Tier > kCameraTier && RenderCutM == 0; } }

            float Live()
            {
                float mb = Pockets * CostMB(0, false, Rate);
                foreach (Win w in Wins) mb += CostMB(w.Camera ? Math.Min(w.Tier, 2 * RenderR) : w.Tier, w.Camera, Rate);
                return mb;
            }

            Dictionary<int, int> Tiers() { Dictionary<int, int> t = new Dictionary<int, int>(); foreach (Win w in Wins) t[w.Id] = w.Tier; return t; }

            // one optional step of a window (or, w == null, of the camera's render cut) to `to`: applied when it fits Q,
            // the 20 s limit allows it and B stays above the grow margin after the part above the high-water mark is
            // charged. fresh: a new window's first sizing (no 20 s limit; with B unknown the normal tier is the default).
            bool TryGrow(Win w, int to, long now, bool fresh, Fits fits, ref float spent)
            {
                Win clock = w ?? Camera();
                if (SlideOf(clock)) return false;   // its slot is sliding: the step waits, the other windows go on
                int oldTier = w != null ? w.Tier : 0, oldCut = RenderCutM;
                if (w != null && to <= w.Tier) return false;
                if (!fresh && now - clock.LastStepMs < kStepGapMs) { Limited++; return false; }
                if (w != null) w.Tier = to; else RenderCutM = to;
                float charge = Math.Max(0f, Live() - HighWaterMB);
                bool ok = ((fresh && !Known) || BudgetMB - spent - charge > kGrowKeepMB) && (w == null || fits == null || fits(Tiers()));
                if (!ok) { if (w != null) w.Tier = oldTier; else RenderCutM = oldCut; return false; }
                spent += charge; ChargedMB += charge; Grows++;
                HighWaterMB = Math.Max(HighWaterMB, Live());
                if (!fresh) clock.LastStepMs = now;
                return true;
            }

            // locs: every household location (pockets only counted). loneMaxTier: the whole Q in metres, the most a lone
            // camera window takes. fits may be null (no packer: everything fits).
            public void Update(Inputs inp, List<Loc> locs, int pockets, int loneMaxTier, Fits fits)
            {
                int raw;
                BusySlot = inp.BusySlot;
                Known = Budget(inp, out raw);
                PendingMB = Math.Max(0, inp.QueueLots) * Lerp(kLotLo, kLotHi, Rate);
                BudgetMB = Known ? raw - (int)Math.Ceiling(PendingMB) : 0;
                Pockets = pockets;
                List<Win> next = new List<Win>(), fresh = new List<Win>();
                foreach (Loc l in locs)
                {
                    Win w = Find(l.Id);
                    if (w == null) { w = new Win { Id = l.Id, Tier = l.Required }; fresh.Add(w); }
                    w.Camera = l.Camera; w.Required = l.Required; w.Normal = Math.Max(l.Normal, l.Required);
                    if (w.Tier < w.Required) w.Tier = w.Required;   // served at once, whatever B: never a household cut
                    next.Add(w);
                }
                Wins = next;
                if (Camera() == null) RenderCutM = 0;
                // required tiers are charged without asking. Pressure tells the caller to ask the §6.5 policy: the required
                // tiers do not fit Q, B does not cover their growth, or (below) B stays short with nothing optional left
                float need = Math.Max(0f, Live() - HighWaterMB);
                Pressure = (Known && need > 0f && BudgetMB - need < 0) || (fits != null && !fits(Tiers()));
                HighWaterMB = Math.Max(HighWaterMB, Live());
                ChargedMB += need;
                float spent = need;
                if (!inp.Busy)
                {
                    // a new window starts at its normal tier when that fits (the camera's first), else at its required tier
                    fresh.Sort(delegate (Win a, Win b) { return a.Camera != b.Camera ? (a.Camera ? -1 : 1) : a.Id - b.Id; });
                    foreach (Win w in fresh) TryGrow(w, w.Normal, inp.NowMs, true, fits, ref spent);
                }
                LiveMB = Live();
                if (Known && !inp.Busy)
                {
                    if (BudgetMB + Headroom < 0)
                    {
                        if (mNegSince < 0) mNegSince = inp.NowMs;
                        if (inp.NowMs - mNegSince >= kShrinkAfterMs) Shrink(inp.NowMs);
                    }
                    else
                    {
                        mNegSince = -1;
                        Win cam = Camera();
                        if (RenderCutM > 0) TryGrow(null, RenderCutM - kRenderStepM, inp.NowMs, false, fits, ref spent);
                        else if (cam != null) TryGrow(cam, Up(cam.Tier, Math.Max(cam.Normal, locs.Count == 1 ? loneMaxTier : kCameraTier)), inp.NowMs, false, fits, ref spent);
                        List<Win> sec = new List<Win>();
                        foreach (Win w in Wins) if (!w.Camera) sec.Add(w);
                        sec.Sort(delegate (Win a, Win b) { return a.Tier != b.Tier ? a.Tier - b.Tier : a.Id - b.Id; });   // smallest first
                        foreach (Win w in sec) TryGrow(w, Up(w.Tier, Math.Max(w.Required, kSecondaryMax)), inp.NowMs, false, fits, ref spent);
                    }
                }
                LiveMB = Live();
                if (Known && BudgetMB + Headroom < 0 && !Shrinkable()) Pressure = true;
            }

            bool Shrinkable()
            {
                foreach (Win w in Wins) if (!w.Camera && w.Tier > w.Required) return true;
                Win cam = Camera();
                return cam != null && (cam.Tier > cam.Normal || cam.Tier / 2 - RenderCutM > kRenderFloorM);
            }

            // one step down per update: the largest optional secondary tier, then the camera window to its normal tier,
            // then the render radius; never below a required tier
            void Shrink(long now)
            {
                Win pick = null;
                foreach (Win w in Wins)
                    if (!w.Camera && !SlideOf(w) && w.Tier > w.Required && (pick == null || w.Tier > pick.Tier || (w.Tier == pick.Tier && w.Id > pick.Id))) pick = w;
                Win cam = Camera();
                if (SlideOf(cam)) cam = null;   // the camera slot is sliding: neither its tier nor its render radius steps
                if (pick == null && cam != null && cam.Tier > cam.Normal) pick = cam;
                if (pick != null)
                {
                    if (now - pick.LastStepMs < kStepGapMs) { Limited++; return; }
                    pick.Tier = Down(pick.Tier, pick.Camera ? pick.Normal : pick.Required);
                    pick.LastStepMs = now; Shrinks++;
                }
                else if (cam != null && cam.Tier / 2 - RenderCutM > kRenderFloorM)
                {
                    if (now - cam.LastStepMs < kStepGapMs) { Limited++; return; }
                    RenderCutM += kRenderStepM; cam.LastStepMs = now; Shrinks++;
                }
            }

            // §5: one terrain strip or routing tile cut per slot per 5 s
            public bool TryCut(int id, long now)
            {
                Win w = Find(id);
                if (w == null || SlideOf(w) || now - w.LastCutMs < kCutGapMs) return false;
                w.LastCutMs = now;
                return true;
            }

            // B, live and the mark in one line; PRESSURE = ask the §6.5 policy
            public string Describe()
            {
                System.Text.StringBuilder s = new System.Text.StringBuilder();
                s.Append("B " + (Known ? BudgetMB + " MB" : "unknown") + " pending " + PendingMB.ToString("F0") + " live " + LiveMB.ToString("F0") + " high-water " + HighWaterMB.ToString("F0")
                    + " headroom " + Headroom.ToString("F0") + (Pressure ? " PRESSURE" : ""));
                foreach (Win w in Wins) s.Append("; L" + w.Id + (w.Camera ? "*" : "") + " " + w.Tier + " (required " + w.Required + ")");
                s.Append("; pockets " + Pockets + "; fog " + FogStartM + ".." + FogEndM + " ring " + RenderR + " d1 " + (D1 ? 1 : 0));
                return s.ToString();
            }

            public void Clear() { Wins.Clear(); HighWaterMB = LiveMB = PendingMB = ChargedMB = 0; BudgetMB = RenderCutM = Pockets = Grows = Shrinks = Limited = 0; Known = Pressure = false; mNegSince = -1; }
        }
    }
}
