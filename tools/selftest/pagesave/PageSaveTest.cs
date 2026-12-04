// Offline self-check of mods/atlas/src/PageSaveCore.cs (pages as save data, docs/071): which lot may stay out across a
// save, the manifest's page reference (round trip, damaged lines), the load decision and the save gate. run.ts also
// compiles mutants of the core and requires each to fail here. Nothing of this is wired in the game yet.
using System;
using Atlas;

static class PageSaveTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    static PageSaveCore.Ref Ref()
    {
        PageSaveCore.Ref r = new PageSaveCore.Ref();
        r.Lot = 0x1122334455667788ul; r.Generation = 3; r.Crc = 0xCAFEF00D; r.Count = 412; r.Census = 0x0000BEEF; r.Header = "1122334455667788.3.page.hdr";
        return r;
    }

    static int Main()
    {
        // ---- may a lot stay out across a save ----
        Chk(PageSaveCore.MayStayOut(true, true, 0, true, true) == PageSaveCore.kStay, "a good page, nothing kept, rebuildable: stays out");
        Chk(PageSaveCore.MayStayOut(false, true, 0, true, true) == PageSaveCore.kOff, "switch off: comes back");
        Chk(PageSaveCore.MayStayOut(true, false, 0, true, true) == PageSaveCore.kPageBad, "page not good: comes back");
        Chk(PageSaveCore.MayStayOut(true, true, 2, true, true) == PageSaveCore.kKeptContents, "kept contents: comes back");
        Chk(PageSaveCore.MayStayOut(true, true, -1, true, true) == PageSaveCore.kKeptContents, "unreadable kept count: comes back");
        Chk(PageSaveCore.MayStayOut(true, true, 0, false, true) == PageSaveCore.kNotInWorldFile, "not a lot of the world file: comes back (no rebuild)");
        Chk(PageSaveCore.MayStayOut(true, true, 0, true, false) == PageSaveCore.kVanillaUnknown, "vanilla census unknown: comes back (rebuild not checkable)");
        Chk(PageSaveCore.kWhy.Length == PageSaveCore.kVanillaUnknown + 1 && PageSaveCore.kSource.Length == PageSaveCore.kEmptyNotice + 1, "a name per code");

        // ---- the gate ----
        Chk(!PageSaveCore.SaveRefused(false, new int[0]) && !PageSaveCore.SaveRefused(false, null), "no lot out: the save passes");
        Chk(!PageSaveCore.SaveRefused(false, new int[] { PageSaveCore.kStay, PageSaveCore.kStay }), "every lot may stay: the save passes");
        Chk(PageSaveCore.SaveRefused(false, new int[] { PageSaveCore.kStay, PageSaveCore.kKeptContents }), "one lot must come back: refused");
        Chk(PageSaveCore.SaveRefused(false, new int[] { PageSaveCore.kOff }), "switch off: refused as before");
        Chk(!PageSaveCore.SaveRefused(true, new int[] { PageSaveCore.kOff }), "the one lot out is in loader A's hands: passes as before");
        Chk(PageSaveCore.SaveRefused(true, new int[] { PageSaveCore.kOff, PageSaveCore.kStay }), "loader A in flight does not cover a second lot");
        Chk(!PageSaveCore.SaveRefused(true, new int[] { PageSaveCore.kStay, PageSaveCore.kStay }), "loader A in flight and the rest may stay: passes");

        // ---- the page reference ----
        string line = PageSaveCore.Line(Ref());
        Chk(line == "p1page 1 1122334455667788 3 CAFEF00D 412 0000BEEF 1122334455667788.3.page.hdr", "line format: " + line);
        PageSaveCore.Ref back = PageSaveCore.Parse(line);
        Chk(back != null && back.Lot == 0x1122334455667788ul && back.Generation == 3 && back.Crc == 0xCAFEF00D && back.Count == 412 && back.Census == 0xBEEF && back.Header == "1122334455667788.3.page.hdr", "round trip");
        Chk(PageSaveCore.Parse("  " + line + "\r") != null, "surrounding white space is ignored");
        PageSaveCore.Ref r = Ref(); r.Lot = 0; Chk(PageSaveCore.Line(r) == null, "no line for lot 0");
        r = Ref(); r.Generation = 0; Chk(PageSaveCore.Line(r) == null, "no line for generation 0");
        Chk(PageSaveCore.Line(null) == null, "no line for no reference");
        foreach (string bad in new string[] { "..", ".", "", "a/b.hdr", "a\\b.hdr", "C:x.hdr", "a b.hdr", "a\tb.hdr", null })
        {
            r = Ref(); r.Header = bad;
            Chk(PageSaveCore.Line(r) == null && !PageSaveCore.NameOk(bad), "a header name that is no plain file name is refused: " + (bad ?? "null"));
        }
        Chk(!PageSaveCore.NameOk(new string('a', 201)) && PageSaveCore.NameOk(new string('a', 200)), "name length capped at 200");
        Chk(PageSaveCore.Parse(null) == null && PageSaveCore.Parse("") == null && PageSaveCore.Parse("1122334455667788 412 BEEF 1000") == null, "another line is no reference");
        Chk(PageSaveCore.Parse(line.Replace("p1page 1 ", "p1page 2 ")) == null, "another version is not read");
        Chk(PageSaveCore.Parse(line.Replace("p1page", "p1pagex")) == null, "another tag is not read");
        Chk(PageSaveCore.Parse(line + " extra") == null && PageSaveCore.Parse(line.Substring(0, line.LastIndexOf(' '))) == null, "a line with a field too many or too few is not read");
        Chk(PageSaveCore.Parse(line.Replace("1122334455667788 3", "0000000000000000 3")) == null, "lot 0 is not read");
        Chk(PageSaveCore.Parse(line.Replace(" 3 CAFEF00D", " 0 CAFEF00D")) == null, "generation 0 is not read");
        Chk(PageSaveCore.Parse(line.Replace("CAFEF00D", "CAFEZ00D")) == null && PageSaveCore.Parse(line.Replace(" 412 ", " 4x2 ")) == null
            && PageSaveCore.Parse(line.Replace("0000BEEF", "0000BEEG")) == null && PageSaveCore.Parse(line.Replace("1122334455667788 3", "11223344556677ZZ 3")) == null
            && PageSaveCore.Parse(line.Replace(" 3 CAFEF00D", " x CAFEF00D")) == null, "a damaged number is not read");
        Chk(PageSaveCore.Parse(line.Replace("1122334455667788.3.page.hdr", "..")) == null, "a header name that leaves the folder is not read");

        // ---- does the page on disk match ----
        r = Ref();
        Chk(PageSaveCore.Matches(r, r.Lot, 3, 0xCAFEF00D, 412, 0xBEEF, true), "the same page matches");
        Chk(!PageSaveCore.Matches(null, r.Lot, 3, 0xCAFEF00D, 412, 0xBEEF, true), "no reference matches nothing");
        Chk(!PageSaveCore.Matches(r, r.Lot + 1, 3, 0xCAFEF00D, 412, 0xBEEF, true), "another lot's page does not match");
        Chk(!PageSaveCore.Matches(r, r.Lot, 4, 0xCAFEF00D, 412, 0xBEEF, true), "a later page of the lot does not match");
        Chk(!PageSaveCore.Matches(r, r.Lot, 3, 0xCAFEF00E, 412, 0xBEEF, true), "a changed page does not match");
        Chk(!PageSaveCore.Matches(r, r.Lot, 3, 0xCAFEF00D, 411, 0xBEEF, true), "another object count does not match");
        Chk(!PageSaveCore.Matches(r, r.Lot, 3, 0xCAFEF00D, 412, 0xBEEE, true), "another census does not match");
        Chk(!PageSaveCore.Matches(r, r.Lot, 3, 0xCAFEF00D, 412, 0xBEEF, false), "a page of another game does not match");

        // ---- what a load does ----
        Chk(PageSaveCore.Source(true, r, true, true) == PageSaveCore.kFromPage, "a matching page: the lot comes from its page");
        Chk(PageSaveCore.Source(true, r, false, true) == PageSaveCore.kFromWorld, "page lost or changed: rebuilt from the world file");
        Chk(PageSaveCore.Source(true, null, true, true) == PageSaveCore.kFromWorld, "no reference: rebuilt from the world file");
        Chk(PageSaveCore.Source(true, null, false, false) == PageSaveCore.kEmptyNotice && PageSaveCore.Source(true, r, false, false) == PageSaveCore.kEmptyNotice, "no page and no world source: empty, with a notice");
        Chk(PageSaveCore.Source(true, r, true, false) == PageSaveCore.kFromPage, "a matching page needs no world source");
        Chk(PageSaveCore.Source(false, r, true, true) == PageSaveCore.kNothing && PageSaveCore.Source(false, null, false, false) == PageSaveCore.kNothing, "a lot that has objects is left alone");
        // the two rules together: a lot allowed to stay out never ends empty, whatever happens to its page
        bool safe = true;
        for (int m = 0; m < 32; m++)
        {
            bool pageGood = (m & 1) != 0, inWorld = (m & 2) != 0, vanilla = (m & 4) != 0, later = (m & 8) != 0, haveRef = (m & 16) != 0;
            if (PageSaveCore.MayStayOut(true, pageGood, 0, inWorld, vanilla) != PageSaveCore.kStay) continue;
            if (PageSaveCore.Source(true, haveRef ? r : null, later, inWorld) == PageSaveCore.kEmptyNotice) safe = false;
        }
        Chk(safe, "a lot that may stay out is never left empty by a load, with or without its page");

        Console.WriteLine("pagesave selftest: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
