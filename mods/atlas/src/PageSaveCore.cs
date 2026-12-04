using System;
using System.Globalization;

namespace Atlas
{
    // Pages as save data, pure part (docs/071: "a re-clouded lot keeps its current state, so its page file is save
    // data"). Rules only: which lot may stay out across a save, the page reference a save manifest carries, what a load
    // does with it, and the save gate once lots may stay out. Not wired: the native manifest write and the load path are
    // not built (docs/071 "Pages as save data"), so the gate "p1-dropped" still refuses every save with a lot out.
    // Offline-tested with mutation runs (tools/selftest/pagesave).
    //
    // Safe for saves by construction: the page is optional. A lot stays out over a save only when the world file can
    // rebuild it (it is a lot of the world file and its vanilla census is known), so a save whose page is lost, damaged
    // or from another game still loads with the lot's vanilla contents, never with an empty lot. Nothing goes into the
    // .sims3: the reference is a line of a sidecar manifest.
    public static class PageSaveCore
    {
        public const int kVersion = 1;

        // may this lot stay out across a save; kStay = yes
        public const int kStay = 0, kOff = 1, kPageBad = 2, kKeptContents = 3, kNotInWorldFile = 4, kVanillaUnknown = 5;
        public static readonly string[] kWhy = { "stay", "switch-off", "page-not-good", "kept-contents", "not-in-world-file", "vanilla-census-unknown" };

        // kept: inventory contents and slotted children the page-out kept live (PageSetCore). They are not in the page and
        // nothing a save writes holds them, so a lot with any comes back before the save. Negative = unreadable.
        public static int MayStayOut(bool on, bool pageGood, int kept, bool inWorldFile, bool vanillaKnown)
        {
            if (!on) return kOff;
            if (!pageGood) return kPageBad;
            if (kept != 0) return kKeptContents;
            if (!inWorldFile) return kNotInWorldFile;
            if (!vanillaKnown) return kVanillaUnknown;
            return kStay;
        }

        // The save gate with pages as save data: stay = MayStayOut of every lot that is out (the current cycle and the
        // parked ones). Refused when any lot must come back first; a lot loader A is paging in passes as before only
        // when it is the one lot that is out.
        public static bool SaveRefused(bool loaderInFlight, int[] stay)
        {
            if (stay == null || stay.Length == 0) return false;
            if (loaderInFlight && stay.Length == 1) return false;
            foreach (int s in stay) if (s != kStay) return true;
            return false;
        }

        // the page of one lot as a manifest names it
        public sealed class Ref
        {
            public ulong Lot; public uint Generation, Crc, Count, Census;
            public string Header;   // header file name under the page folder, no path
        }

        const string kTag = "p1page";

        // "p1page <version> <lot hex> <generation> <crc hex> <count> <census hex> <header file name>"
        public static string Line(Ref r)
        {
            if (r == null || r.Lot == 0 || r.Generation == 0 || !NameOk(r.Header)) return null;
            return string.Format(CultureInfo.InvariantCulture, "{0} {1} {2:X16} {3} {4:X8} {5} {6:X8} {7}", kTag, kVersion, r.Lot, r.Generation, r.Crc, r.Count, r.Census, r.Header);
        }

        // a file name only: no folder part, no drive, nothing that leaves the page folder
        public static bool NameOk(string name)
        {
            if (string.IsNullOrEmpty(name) || name.Length > 200 || name == "." || name == "..") return false;
            foreach (char c in name) if (c == '/' || c == '\\' || c == ':' || c < ' ' || c == ' ') return false;
            return true;
        }

        // null = not a page reference this version reads (another line, another version, a damaged line): the lot is
        // then rebuilt from the world file
        public static Ref Parse(string line)
        {
            if (line == null) return null;
            string[] f = line.Trim().Split(' ');
            if (f.Length != 8 || f[0] != kTag || f[1] != kVersion.ToString(CultureInfo.InvariantCulture)) return null;
            Ref r = new Ref();
            if (!ulong.TryParse(f[2], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out r.Lot) || r.Lot == 0) return null;
            if (!uint.TryParse(f[3], NumberStyles.None, CultureInfo.InvariantCulture, out r.Generation) || r.Generation == 0) return null;
            if (!uint.TryParse(f[4], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out r.Crc)) return null;
            if (!uint.TryParse(f[5], NumberStyles.None, CultureInfo.InvariantCulture, out r.Count)) return null;
            if (!uint.TryParse(f[6], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out r.Census)) return null;
            if (!NameOk(f[7])) return null;
            r.Header = f[7];
            return r;
        }

        // what a load does with a lot its manifest lists as out
        public const int kNothing = 0, kFromPage = 1, kFromWorld = 2, kEmptyNotice = 3;
        public static readonly string[] kSource = { "nothing", "page", "world-file", "empty-notice" };

        // lotEmpty: the loaded lot has no objects. reference: the manifest line parsed. pageMatches: the page on disk
        // has this lot, generation, crc, census and game. Anything unsure falls to the world file; only a lot the world
        // file does not hold can end empty, and MayStayOut never lets such a lot stay out.
        public static int Source(bool lotEmpty, Ref reference, bool pageMatches, bool inWorldFile)
        {
            if (!lotEmpty) return kNothing;
            if (reference != null && pageMatches) return kFromPage;
            return inWorldFile ? kFromWorld : kEmptyNotice;
        }

        // does the page on disk match the reference (header fields as read from the page's own header)
        public static bool Matches(Ref r, ulong lot, uint generation, uint crc, uint count, uint census, bool sameGame)
        {
            return r != null && sameGame && r.Lot == lot && r.Generation == generation && r.Crc == crc && r.Count == count && r.Census == census;
        }
    }
}
