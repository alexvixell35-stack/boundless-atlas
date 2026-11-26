// Boundless Atlas docs/041 G1 look test: places a far terrain stand-in (an object baked by tools/standin-bake.ts, OBJK
// visibility 2) at a world position and removes it again. Called only by the harness through reflect_call; nothing
// calls it on its own and no switch is needed. Touches no Sim, no lot and no save data (the test game is never saved).
using System;
using System.Collections.Generic;
using System.Globalization;
using Sims3.Gameplay;
using Sims3.Gameplay.Abstracts;
using Sims3.SimIFace;
using Sims3.Gameplay.Interfaces;

namespace Atlas
{
    public static class FarTerrain
    {
        const uint kObjd = 0x319E4F1D;
        static readonly List<GameObject> sPlaced = new List<GameObject>();

        // objdHex: the OBJD instance standin-bake prints; the object is created out of world, moved, then added.
        public static string Place(string objdHex, float x, float y, float z)
        {
            string hex = objdHex.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? objdHex.Substring(2) : objdHex;
            ulong inst = ulong.Parse(hex, NumberStyles.HexNumber, CultureInfo.InvariantCulture);
            string at = x.ToString("0.0", CultureInfo.InvariantCulture) + " " + y.ToString("0.0", CultureInfo.InvariantCulture) + " " + z.ToString("0.0", CultureInfo.InvariantCulture);
            IGameObject o = GlobalFunctions.CreateObjectOutOfWorld(new ResourceKey(inst, kObjd, 0u));
            GameObject g = o as GameObject;
            if (g == null)
            {
                string why = o == null ? "create returned null" : "not a GameObject: " + o.GetType().Name;
                if (o != null) o.Destroy();
                AtlasNative.Say("atlas:farterrain place FAIL objd=0x" + inst.ToString("X16") + " at " + at + " why=" + why);
                return "FAIL " + why;
            }
            g.SetPosition(new Vector3(x, y, z));
            g.AddToWorld();
            sPlaced.Add(g);
            Vector3 p = g.Position;
            string line = "atlas:farterrain place objd=0x" + inst.ToString("X16") + " id=0x" + g.ObjectId.Value.ToString("X16") + " at " + at
                + " now " + p.x.ToString("0.0", CultureInfo.InvariantCulture) + " " + p.y.ToString("0.0", CultureInfo.InvariantCulture) + " " + p.z.ToString("0.0", CultureInfo.InvariantCulture)
                + " class=" + g.GetType().Name;
            AtlasNative.Say(line);
            return line;
        }

        public static int Clear()
        {
            int n = 0;
            foreach (GameObject g in sPlaced) { try { g.Destroy(); n++; } catch (Exception) { } }
            sPlaced.Clear();
            AtlasNative.Say("atlas:farterrain clear removed=" + n);
            return n;
        }
    }
}
