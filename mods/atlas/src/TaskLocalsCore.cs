// G-690 (docs/022 §8.5): the slide hub's wait on yielded script tasks whose interpreter frames hold a position in the
// window (native scan: native/atlas/rebase-tl.inl, [Rebase] TaskLocals). No game types: the rebasewalk self-test runs it.
//
// The native scan types every saved frame (rebase-tl.inl): Vector3 locals, args, struct fields and boxes shift with the
// slide, household and selected Sims' tasks too (exact). Only a pattern hit in an unknown frame layout (generic local, live
// eval or vt stack, a cell whose arrays do not add up) reaches this wait: a crash-guard ceiling, never the normal path. A task's ceiling counts from the first scan of its current run of hits:
// household, selected and unknown scope (an owner that is not a Sim counts as unknown) 10 s, any other Sim 2 s (no seen
// test exists in Rebase.cs, so a non-household Sim gets 2 s seen or not). The whole wait has the household ceiling too
// (tasks that take turns leave no clean moment). Past a ceiling the slide is vetoed (slideVetoed): there is no existing
// reset path for a non-household Sim's task in this mod, so it is vetoed as well; never a move of any Sim.
using System.Collections.Generic;

namespace Atlas
{
    internal sealed class TaskLocalsCore
    {
        internal const int kHousehold = 0, kNpc = 1;
        internal const long kHouseholdCeilingUs = 10000000L, kNpcCeilingUs = 2000000L;
        readonly Dictionary<uint, long> mFirst = new Dictionary<uint, long>();
        readonly long mStart;

        internal TaskLocalsCore(long nowUs) { mStart = nowUs; }

        internal static long Ceiling(int scope) { return scope == kNpc ? kNpcCeilingUs : kHouseholdCeilingUs; }

        // one scan: the hit tasks and their scopes. Returns null to keep waiting, else why the slide is vetoed; isNew[i]
        // is true for a task not hit in the scan before (the hub logs it once per run of hits)
        internal string Step(uint[] states, int[] scopes, int n, long nowUs, bool[] isNew)
        {
            Dictionary<uint, long> keep = new Dictionary<uint, long>();
            string veto = null;
            for (int i = 0; i < n; i++)
            {
                long first;
                isNew[i] = !mFirst.TryGetValue(states[i], out first);
                if (isNew[i]) first = nowUs;
                keep[states[i]] = first;
                if (veto == null && nowUs - first >= Ceiling(scopes[i]))
                    veto = "task 0x" + states[i].ToString("X8") + " (" + (scopes[i] == kNpc ? "npc" : "household") + " scope) held a window position " + ((nowUs - first) / 1000) + " ms";
            }
            mFirst.Clear();
            foreach (KeyValuePair<uint, long> kv in keep) mFirst[kv.Key] = kv.Value;
            if (veto == null && n > 0 && nowUs - mStart >= kHouseholdCeilingUs) veto = "no clean scan in " + ((nowUs - mStart) / 1000) + " ms";
            return veto;
        }

        internal static string WaitLine(uint state, ulong owner, string scope, int depth, string method, int off, float x, float y, float z, int hits, string layout)
        {
            return "hub: waiting: task locals: task 0x" + state.ToString("X8") + " owner 0x" + owner.ToString("X16") + " scope " + scope
                + ", frame depth " + depth + ", method " + (method == null || method.Length == 0 ? "?" : method) + ", cell +0x" + off.ToString("X")
                + ", values (" + x.ToString("R") + ", " + y.ToString("R") + ", " + z.ToString("R") + "), hits " + hits + ", unknown layout: " + (layout == null || layout.Length == 0 ? "?" : layout) + "; checked again every tick";
        }
    }
}
