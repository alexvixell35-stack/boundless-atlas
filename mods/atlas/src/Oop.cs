// Boundless Atlas script half of the region store gate (docs/025 §6). Does nothing unless atlas.asi runs with
// [PagedLots] Oop=1: without it the internal calls below are not registered, the first one throws and this stays idle.
//
//   D6 report   at script load (static constructor of Instantiator; may come before the native side registered its
//               calls, then it is dropped) and again at world load start with wait = 1: the native side then holds the
//               sim thread up to 10 s for its verdict, so the world-size patches are in before the world loads, or Atlas
//               is off for the session.
//   Notice      the stand-down and the host-loss sentence as an EA notification, once each per session, at world load
//               finished and from the probe's task.
//   Save gate   on sims3-modernization's ts3fixes OptionsModel.SaveGame hook (Ts3Fixes.SaveGates): after a host loss a
//               save that is not a save under the current name (Save As, a first save) is refused, because its page
//               copies cannot be verified (docs/025 §6.2 item 3). A same-name save goes on.
//
// D6 codes: 0 ts3fixes with its save gate present, 1 ts3fixes missing, 2 ts3fixes without Ts3Fixes.SaveGates (too old).
// Household Sims: nothing here pages or changes any Sim; the store only carries pages of lots the probe chose.
using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using Sims3.SimIFace;
using Sims3.UI;

namespace Atlas
{
    public static partial class Native
    {
        // Registered by atlas.asi only with [PagedLots] Oop=1 (oop.cpp).
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void OopGate(int code, int wait);
        // low byte: 0 off, 1 gate, 2 armed, 3 stood down, 4 host lost; next byte: the failed check (1-7)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OopState();
        // 0 = the save may run; 2 = refused (host lost and the save needs page copies)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OopSaveOk(int needsPageCopies);
        // writes the store's summary line to atlas.log; returns OopState
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OopStatus();
    }

    public static class Oop
    {
        static bool sGateAdded, sToldStoodDown, sToldLost;

        static Type Ts3FixesType(string name)
        {
            foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies())
            {
                Type t = a.GetType(name);
                if (t != null) return t;
            }
            return null;
        }

        static int ScriptCheck()
        {
            if (Ts3FixesType("Ts3Fixes.Instantiator") == null) return 1;
            return Ts3FixesType("Ts3Fixes.SaveGates") == null || Ts3FixesType("Ts3Fixes.SaveGate") == null ? 2 : 0;
        }

        public static void Report(bool wait)
        {
            int code = ScriptCheck();
            try { Native.OopGate(code, wait ? 1 : 0); }
            catch (Exception) { return; } // Oop=0, no asi, or the calls are not registered yet
            if (code == 0) AddSaveGate();
            PagedLots.Say("atlas:oop script D6 " + (code == 0 ? "ok" : "code " + code) + (wait ? " at world load" : " at script load"));
        }

        static void AddSaveGate()
        {
            if (sGateAdded) return;
            try
            {
                Type gates = Ts3FixesType("Ts3Fixes.SaveGates"), gate = Ts3FixesType("Ts3Fixes.SaveGate");
                Delegate d = Delegate.CreateDelegate(gate, typeof(Oop).GetMethod("SaveGate", BindingFlags.Static | BindingFlags.Public));
                gates.GetMethod("Add", BindingFlags.Static | BindingFlags.Public).Invoke(null, new object[] { d });
                sGateAdded = true;
                PagedLots.Say("atlas:oop save gate added to ts3fixes");
            }
            catch (Exception e) { PagedLots.Say("atlas:oop save gate NOT added: " + e.GetType().Name + ": " + e.Message); }
        }

        // Ts3Fixes.SaveGate: null = the save goes on, else why it is refused (ts3fixes then returns false without saving).
        public static string SaveGate(bool forceUseSaveName, bool forceSaveAs)
        {
            int r;
            try { r = Native.OopSaveOk(forceUseSaveName && !forceSaveAs ? 0 : 1); }
            catch (Exception) { return null; }
            if (r == 0) return null;
            string why = "Boundless Atlas: region streaming stopped this session, so this save cannot copy its region pages. Save under the current name, then restart the game.";
            Show(why);
            PagedLots.Say("atlas:oop save refused (forceUseSaveName " + forceUseSaveName + ", forceSaveAs " + forceSaveAs + ")");
            return why;
        }

        // Once per session each: the stand-down and the host-loss notice.
        public static void NoticeIfNeeded()
        {
            int s;
            try { s = Native.OopState(); } catch (Exception) { return; }
            int state = s & 0xFF, check = s >> 8;
            if (state == 3 && !sToldStoodDown)
            {
                sToldStoodDown = true;
                Show("Boundless Atlas is off this session: dependency check D" + check + " failed (" + CheckText(check) + "). The main world plays as without Atlas. Details: atlas.log next to atlas.asi.");
            }
            if (state == 4 && !sToldLost)
            {
                sToldLost = true;
                Show("Boundless Atlas: the Apex restart host ended, region streaming stopped. Far lots stay as they are; Save As is refused. Save under the current name and restart the game.");
            }
        }

        static string CheckText(int check)
        {
            switch (check)
            {
                case 1: return "Apex Radiance with the plugin host";
                case 2: return "the Apex restart host";
                case 3: return "atlas-oop.dll in Apex's plugin list";
                case 4: return "matching atlas.asi and atlas-oop.dll";
                case 5: return "sims3-modernization's ts3native";
                case 6: return "sims3-modernization's ts3fixes";
                case 7: return "the Apex helper channel";
                default: return "unknown";
            }
        }

        static void Show(string text)
        {
            try { StyledNotification.Show(new StyledNotification.Format(text, StyledNotification.NotificationStyle.kSystemMessage)); }
            catch (Exception) { }
        }
    }
}
