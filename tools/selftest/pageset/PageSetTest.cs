using System;
using System.Collections.Generic;
using Atlas;

// Offline self-check of the P1 page set (mods/atlas/src/PageSetCore.cs, option B "keep contents loaded"): the rule, and a
// model of out / drop / in with EA's destroy semantics as read in the script DLLs (container dispose destroys its inventory
// items, Destroy cascades over containment slots). The model checks the plan, not EA's code; the in-game queue
// (atlas-stream-reader-diag-rerun3-1204) proves it on the dense lot.
static class PageSetTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    // ---- world model ----
    class Obj
    {
        public ulong Id; public string Cls; public bool InVector, IsSim, Alive = true, Touched;
        public ulong InvOwner, Parent; public uint Slot;
        public List<ulong> Inv = new List<ulong>(); // inventory order = stack order (one item per stack in the model)
    }
    class World
    {
        public Dictionary<ulong, Obj> Objs = new Dictionary<ulong, Obj>();
        public Obj Add(ulong id, string cls, bool vec) { Obj o = new Obj(); o.Id = id; o.Cls = cls; o.InVector = vec; Objs[id] = o; return o; }
        public void Put(ulong container, ulong item) { Objs[container].Inv.Add(item); Objs[item].InvOwner = container; }
        public void Slot(ulong parent, ulong child, uint slot) { Objs[child].Parent = parent; Objs[child].Slot = slot; }
        public Dictionary<ulong, PageNode> Nodes()
        {
            Dictionary<ulong, PageNode> r = new Dictionary<ulong, PageNode>();
            foreach (Obj o in Objs.Values)
            {
                if (!o.Alive) continue;
                PageNode p = new PageNode(); p.InVector = o.InVector; p.IsSim = o.IsSim; p.InvOwner = o.InvOwner; p.Parent = o.Parent;
                r[o.Id] = p;
            }
            return r;
        }
        // EA: Destroy -> containment children destroyed, then dispose -> inventory items destroyed (recursively)
        public void Destroy(ulong id)
        {
            Obj o = Objs[id];
            if (!o.Alive) return;
            o.Alive = false;
            foreach (Obj c in new List<Obj>(Objs.Values)) if (c.Alive && c.Parent == id) Destroy(c.Id);
            foreach (ulong i in new List<ulong>(o.Inv)) Destroy(i);
            o.Inv.Clear();
        }
        public List<string> Census()
        {
            List<string> r = new List<string>();
            foreach (Obj o in Objs.Values) if (o.Alive && o.InVector) r.Add(o.Id.ToString("X16") + ":" + o.Cls);
            r.Sort(string.CompareOrdinal);
            return r;
        }
        public List<string> Layout(List<ulong> containers)
        {
            List<string> r = new List<string>();
            foreach (ulong c in containers) { Obj o = Objs[c]; for (int i = 0; i < o.Inv.Count; i++) r.Add(PageSetCore.Slot(c, (uint)(i + 1), 0, o.Inv[i])); }
            r.Sort(string.CompareOrdinal);
            return r;
        }
    }

    // one paged object's record: class, slot parent, inventory entries ("T<id>" a token, "I<id>" an inline paged object)
    class Rec { public ulong Id; public string Cls; public ulong Parent; public uint Slot; public List<string> Inv = new List<string>(); }

    class Result { public bool Unbound, Unresolved, Duplicate, Orphan, KeptLost, CensusEqual, LayoutEqual; public int Kept; }

    // out, drop, in, reattach. oldRule = the pre-fix Seed (every object of the lot inline, nothing detached)
    static Result RoundTrip(World w, bool oldRule, bool detach)
    {
        Result r = new Result();
        Dictionary<ulong, int> kinds = PageSetCore.ClassifyAll(w.Nodes());
        List<string> before = w.Census();
        List<ulong> kept = new List<ulong>(), containers = new List<ulong>();
        foreach (KeyValuePair<ulong, int> e in kinds)
            if (e.Value == PageSetCore.kKeptInventory || e.Value == PageSetCore.kKeptSlotted)
            {
                kept.Add(e.Key);
                ulong c = e.Value == PageSetCore.kKeptInventory ? w.Objs[e.Key].InvOwner : 0;
                if (c != 0 && !containers.Contains(c)) containers.Add(c);
            }
        r.Kept = kept.Count;
        List<string> layoutBefore = w.Layout(containers);
        // out: what Seed writes inline
        List<Rec> page = new List<Rec>();
        foreach (Obj o in w.Objs.Values)
        {
            bool inline = oldRule ? (o.InVector || kept.Contains(o.Id)) : !PageSetCore.Token(kinds[o.Id]);
            if (!inline) continue;
            if (!o.InVector) r.Unbound = true; // EA's lot save writes the vector's native objects only: an inline record of anything else binds to none (docs/007 rows 6, 8)
            Rec rec = new Rec(); rec.Id = o.Id; rec.Cls = o.Cls; rec.Parent = o.Parent; rec.Slot = o.Slot;
            foreach (ulong i in o.Inv)
            {
                bool itemInline = oldRule ? (w.Objs[i].InVector || kept.Contains(i)) : !PageSetCore.Token(kinds[i]);
                rec.Inv.Add((itemInline ? "I" : "T") + i);
            }
            page.Add(rec);
        }
        // drop: detach kept, destroy the vector (the old rule destroyed the vector only, too)
        if (detach)
            foreach (ulong k in kept)
            {
                Obj o = w.Objs[k]; o.Touched = true;
                if (o.InvOwner != 0) w.Objs[o.InvOwner].Inv.Remove(k); // the old Inventory emptied; the item's parent pointer stays stale
                else o.Parent = 0;                                     // unparented from its slot
            }
        foreach (Obj o in new List<Obj>(w.Objs.Values)) if (o.InVector) w.Destroy(o.Id);
        foreach (ulong k in kept) if (!w.Objs[k].Alive) r.KeptLost = true;
        // in: recreate the page's objects with their ids; tokens resolve to live objects
        Dictionary<ulong, int> live = new Dictionary<ulong, int>();
        foreach (Obj o in w.Objs.Values) if (o.Alive) live[o.Id] = 1;
        foreach (Rec rec in page)
        {
            if (live.ContainsKey(rec.Id)) { r.Duplicate = true; continue; } // an inline copy of a still-live object
            Obj o = w.Add(rec.Id, rec.Cls, w.Objs.ContainsKey(rec.Id) && w.Objs[rec.Id].InVector);
            o.Parent = rec.Parent; o.Slot = rec.Slot;
            live[rec.Id] = 1;
        }
        foreach (Rec rec in page)
        {
            Obj o = w.Objs[rec.Id];
            o.Inv.Clear();
            foreach (string s in rec.Inv)
            {
                ulong i = ulong.Parse(s.Substring(1));
                if (s[0] == 'T' && (!w.Objs.ContainsKey(i) || !w.Objs[i].Alive)) { r.Unresolved = true; continue; }
                o.Inv.Add(i);
                if (s[0] == 'I') w.Objs[i].InvOwner = rec.Id; // paged item: its record names the container
            }
        }
        // reattach: inventory items are listed by the paged-in container through their token (InvOwner is the id, so the
        // stale pointer fix of the game is implicit here); slotted children go back to the slot recorded at page-out
        foreach (ulong k in kept)
        {
            if (!detach || kinds[k] != PageSetCore.kKeptSlotted) continue;
            // the slot parent and slot recorded at page-out
            w.Objs[k].Parent = sSlotParent[k]; w.Objs[k].Slot = sSlotName[k];
        }
        r.CensusEqual = string.Join("|", before.ToArray()) == string.Join("|", w.Census().ToArray());
        r.LayoutEqual = PageSetCore.Missing(layoutBefore, w.Layout(containers)).Count + PageSetCore.Missing(w.Layout(containers), layoutBefore).Count == 0;
        // orphan: a live object whose inventory owner is dead or does not list it
        foreach (Obj o in w.Objs.Values)
        {
            if (!o.Alive || o.InvOwner == 0) continue;
            Obj c; if (!w.Objs.TryGetValue(o.InvOwner, out c) || !c.Alive || !c.Inv.Contains(o.Id)) r.Orphan = true;
        }
        return r;
    }

    static Dictionary<ulong, ulong> sSlotParent = new Dictionary<ulong, ulong>();
    static Dictionary<ulong, uint> sSlotName = new Dictionary<ulong, uint>();

    // Condor-like lot: bookshelves with windows and a fridge inside, a counter with a slotted vase (in the vector) and a
    // slotted lamp outside the vector, a box in a bookshelf holding a book, a household Sim with an item from this lot
    static World Lot()
    {
        World w = new World();
        w.Add(0x10, "Bookshelf", true); w.Add(0x11, "Bookshelf", true); w.Add(0x12, "Counter", true); w.Add(0x13, "Vase", true);
        w.Add(0x20, "Window", false); w.Add(0x21, "Fridge", false); w.Add(0x22, "Lamp", false); w.Add(0x23, "ComputerLaptop", false);
        w.Put(0x10, 0x20); w.Put(0x10, 0x21); w.Put(0x11, 0x23);
        w.Slot(0x12, 0x13, 7); w.Slot(0x12, 0x22, 8);
        w.Add(0x30, "Box", false); w.Add(0x31, "Book", false); w.Put(0x11, 0x30); w.Put(0x30, 0x31);
        Obj sim = w.Add(0x40, "Sim", false); sim.IsSim = true;
        w.Add(0x41, "Guitar", false); w.Put(0x40, 0x41);      // household Sim's inventory
        w.Add(0x42, "Phone", false); w.Slot(0x40, 0x42, 3);   // held by the Sim
        w.Add(0x50, "Mailbox", false);                        // outside the lot entirely
        sSlotParent[0x22] = 0x12; sSlotName[0x22] = 8;
        return w;
    }

    static int Main()
    {
        // ---- rule coverage ----
        World w = Lot();
        Dictionary<ulong, PageNode> nodes = w.Nodes();
        Chk(PageSetCore.Classify(0x10, nodes) == PageSetCore.kPaged, "vector object paged");
        Chk(PageSetCore.Classify(0x13, nodes) == PageSetCore.kPaged, "slotted child in the vector paged");
        Chk(PageSetCore.Classify(0x20, nodes) == PageSetCore.kKeptInventory, "inventory content of a paged container kept");
        Chk(PageSetCore.Classify(0x30, nodes) == PageSetCore.kKeptInventory, "container inside an inventory kept");
        Chk(PageSetCore.Classify(0x31, nodes) == PageSetCore.kRiding, "nested inventory content rides with its kept container");
        Chk(PageSetCore.Classify(0x22, nodes) == PageSetCore.kKeptSlotted, "slotted child outside the vector kept");
        Chk(PageSetCore.Classify(0x41, nodes) == PageSetCore.kHousehold, "Sim inventory item household");
        Chk(PageSetCore.Classify(0x42, nodes) == PageSetCore.kHousehold, "Sim-held object household");
        Chk(PageSetCore.Classify(0x40, nodes) == PageSetCore.kHousehold, "Sim household");
        Chk(PageSetCore.Classify(0x50, nodes) == PageSetCore.kOutside, "unrelated object outside");
        Chk(PageSetCore.Classify(0x99, nodes) == PageSetCore.kHousehold, "unknown id counts as household");
        PageNode orphan = new PageNode(); orphan.InvOwner = 0x77; nodes[0x60] = orphan;
        Chk(PageSetCore.Classify(0x60, nodes) == PageSetCore.kHousehold, "inventory owner of unknown scope counts as household");
        PageNode noOwner = new PageNode(); noOwner.InvOwner = ulong.MaxValue; nodes[0x61] = noOwner;
        Chk(PageSetCore.Classify(0x61, nodes) == PageSetCore.kHousehold, "inventory without owner counts as household");
        PageNode a = new PageNode(), b = new PageNode(); a.Parent = 0x63; b.Parent = 0x62; nodes[0x62] = a; nodes[0x63] = b;
        Chk(PageSetCore.Classify(0x62, nodes) == PageSetCore.kHousehold, "parent cycle counts as household");
        PageNode deepSim = new PageNode(); deepSim.InvOwner = 0x42; nodes[0x64] = deepSim;
        Chk(PageSetCore.Classify(0x64, nodes) == PageSetCore.kHousehold, "inside a Sim-held object household");
        PageNode inVecInv = new PageNode(); inVecInv.InVector = true; inVecInv.InvOwner = 0x10; nodes[0x65] = inVecInv;
        Chk(PageSetCore.Classify(0x65, nodes) == PageSetCore.kPaged, "inventory item in the vector paged with its container");
        Chk(!PageSetCore.Token(PageSetCore.kPaged), "paged objects written inline");
        for (int k = 0; k < PageSetCore.kNames.Length; k++) if (k != PageSetCore.kPaged) Chk(PageSetCore.Token(k), "kind " + PageSetCore.kNames[k] + " is a token");
        Chk(PageSetCore.Missing(new List<string> { "a", "a", "b" }, new List<string> { "a", "b" }).Count == 1, "layout diff is a multiset difference");

        // ---- round trip: inventory and nested inventory, slotted child, household untouched ----
        w = Lot();
        Result r = RoundTrip(w, false, true);
        Chk(r.Kept == 5, "kept 5 (window, fridge, laptop, box, slotted lamp), got " + r.Kept);
        Chk(!r.KeptLost, "no kept object destroyed by the drop");
        Chk(!r.Unresolved, "every token resolved");
        Chk(!r.Unbound, "every inline record has a native object (vector only)");
        Chk(!r.Duplicate, "no duplicate objects");
        Chk(!r.Orphan, "no orphans: every inventory item listed by a live container");
        Chk(r.CensusEqual, "census equal");
        Chk(r.LayoutEqual, "kept inventory layout equal (same stacks, same order)");
        Chk(w.Objs[0x20].InvOwner == 0x10 && w.Objs[0x10].Inv.IndexOf(0x20) == 0 && w.Objs[0x10].Inv.IndexOf(0x21) == 1, "contents reattached in order");
        Chk(w.Objs[0x31].Alive && w.Objs[0x31].InvOwner == 0x30 && w.Objs[0x30].Inv.Contains(0x31) && w.Objs[0x30].InvOwner == 0x11 && w.Objs[0x11].Inv.Contains(0x30), "nested: box keeps its book, box back in the bookshelf");
        Chk(w.Objs[0x31].Alive && !w.Objs[0x31].Touched, "nested content untouched");
        Chk(w.Objs[0x22].Alive && w.Objs[0x22].Parent == 0x12 && w.Objs[0x22].Slot == 8, "slotted child back on its slot");
        Chk(w.Objs[0x41].Alive && !w.Objs[0x41].Touched && w.Objs[0x40].Inv.Count == 1 && w.Objs[0x41].InvOwner == 0x40, "household inventory untouched");
        Chk(w.Objs[0x42].Alive && !w.Objs[0x42].Touched && w.Objs[0x42].Parent == 0x40, "Sim-held object untouched");

        // ---- the checks catch the old behaviour ----
        r = RoundTrip(Lot(), true, false);
        Chk(r.Unbound, "old rule (contents inline, nothing detached) detected: inline records without a native object");
        r = RoundTrip(Lot(), false, false);
        Chk(r.KeptLost && r.Unresolved, "no detach detected: contents die with the container, tokens unresolved");

        // ---- save gate (docs/071 order of work 1): only a dropped lot with no loader in flight refuses ----
        Chk(PageSetCore.SaveRefused(2, false, 0), "save gate: a dropped lot refuses the save");
        Chk(!PageSetCore.SaveRefused(2, true, 0), "save gate: loader A in flight passes (its drain finishes the lot)");
        for (int st = 0; st <= 4; st++) if (st != 2) Chk(!PageSetCore.SaveRefused(st, false, 0) && !PageSetCore.SaveRefused(st, true, 0), "save gate: stage " + st + " passes");
        for (int st = 0; st <= 4; st++) Chk(PageSetCore.SaveRefused(st, false, 1) && PageSetCore.SaveRefused(st, true, 3), "save gate: a parked lot refuses at stage " + st + ", loader A in flight or not");

        Console.WriteLine("pageset selftest: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
