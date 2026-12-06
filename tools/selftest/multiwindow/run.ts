// Offline self-check of multi-window MW-1 (slot packer, mods/atlas/src/MwSlotsCore.cs) and MW-3 (location tracker,
// mods/atlas/src/MwTrackCore.cs), docs/049 §2-§6, docs/069: Q from world extents, packings for 1-8 locations, guard bands,
// the merge-else-world-switch policy, a fuzz, the small-scale test-mode fit numbers, clustering with hysteresis, pockets,
// tiers and dwell, the TestTier gate. MW-4 (content pager per 64 m square, MwPageCore.cs; MwPageTest.cs), MW-5 (budget
// controller, MwBudgetCore.cs; MwBudgetTest.cs), MW-8 (sidecar `slots`, MwSidecarCore.cs; MwSidecarTest.cs),
// MW-10 first piece (InSameSlot, MwSameSlotCore.cs; MwSameSlotTest.cs), the MW-2 script half (MwArmCore.cs; MwArmTest.cs).
// Then mutation runs: each mutant of a core must compile and fail the check.
//   node tools/selftest/multiwindow/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const src = join(ROOT, 'mods', 'atlas', 'src');
const tests = ['MwTest.cs', 'MwPageTest.cs', 'MwBudgetTest.cs', 'MwSidecarTest.cs', 'MwSameSlotTest.cs', 'MwArmTest.cs'].map(f => join(import.meta.dirname, f));
const cores = ['MwSlotsCore.cs', 'MwTrackCore.cs', 'MwPageCore.cs', 'MwBudgetCore.cs', 'MwSidecarCore.cs', 'MwSameSlotCore.cs', 'MwArmCore.cs'];

function build(exe: string, swap?: [string, string]) {
  execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`, ...tests,
    ...cores.map(c => swap && swap[0] === c ? swap[1] : join(src, c))], { stdio: 'inherit' });
}
const exe = join(out, 'multiwindow-test.exe');
build(exe);
execFileSync(exe, [], { stdio: 'inherit' });

// [core, from, to, what]: each `from` must occur exactly once in its core
const mutants: [string, string, string, string][] = [
  ['MwPageCore.cs', 'if (dist > rk) continue;', 'if (dist > w.R) continue;', 'hysteresis lost: kept = wanted'],
  ['MwPageCore.cs', 'keep[k] = true;\n                                if (dist > w.R) continue;', 'keep[k] = true;', 'wanted out to R + 64 m'],
  ['MwPageCore.cs', 'Class = dist <= kNearM ? 0 : 2', 'Class = 2', 'squares around a household Sim not first'],
  ['MwPageCore.cs', 'Class = 1, Order = along + t * len', 'Class = 2, Order = along + t * len', 'corridor not ahead of the sides'],
  ['MwPageCore.cs', 'if (w.Clip && !w.Rect.Has(sx, sz)) continue;', '', 'live rectangle not applied'],
  ['MwPageCore.cs', 'return Compare(b, a); });', 'return Compare(a, b); });', 'drops nearest first'],
  ['MwPageCore.cs', 'if (lots > 0 && lots + n > maxLots) break;\n                    lots += n; LotsLoaded += n; Loads++;', 'if (lots + n > maxLots) break;\n                    lots += n; LotsLoaded += n; Loads++;', 'a dense square stalls the queue'],
  ['MwPageCore.cs', 'if (lots > 0 && lots + n > maxLots) break;\n                    lots += n; LotsDropped += n; Drops++;', 'lots += n; LotsDropped += n; Drops++;', 'drops ignore the budget'],
  ['MwPageCore.cs', 'Get(x, z).WorldObjs.Add(id); WorldObjs++;', 'WorldObjs++;', 'world-lot objects in no square (G-569)'],
  ['MwPageCore.cs', 'if (w.R <= 0f) { long pk = KeyAt(cx, cz); keep[pk] = true; want[pk] = new Pick { Key = pk }; continue; }', 'if (w.R <= 0f) continue;', 'a pocket wants nothing'],
  ['MwPageCore.cs', 'if (fresh && (!w.SimOnly || (w.Clip', 'if (fresh && (w.R >= 0f || (w.Clip','MW-11: a sim-only corridor adds nothing'],
  ['MwPageCore.cs', 'if (fresh && (!w.SimOnly || (w.Clip && !w.Rect.Has(Centre(ix), Centre(iz))))) continue;', 'if (fresh && !w.SimOnly) continue;', 'MW-11: the sim-only corridor leaves the live rectangle'],
  ['MwPageCore.cs', '{ want[k] = p; keep[k] = true; }', '{ want[k] = p; }', 'MW-11: corridor squares dropped while the route lasts'],
  ['MwPageCore.cs', '{ return selectedHere || live.Has(camX, camZ); }', '{ return selectedHere; }', 'MW-11: the camera target does not keep its location full'],
  ['MwTrackCore.cs', 'if (g == camG) loc.Camera = true;', '', 'MW-3: a pocketed selected Sim leaves no camera location'],
  ['MwTrackCore.cs', 'if (sims[i].Selected) pk.Selected = true;', '', 'MW-3: the selected Sim\'s pocket not marked'],
  ['MwTrackCore.cs', 'if (d <= best) { best = d; camG = g; }', '{ best = d; camG = g; }', 'MW-3: any location takes the camera, however far the target'],
  ['MwTrackCore.cs', 'if (!selLive && !float.IsNaN(camX)', 'if ((selLive || !selLive) && !float.IsNaN(camX)', 'MW-3: the target overrides the selected Sim'],
  ['MwPageCore.cs', '{ return selectedHere || live.Has(camX, camZ); }', '{ return live.Has(camX, camZ); }', 'MW-11: the selected Sim\'s location goes sim-only'],
  ['MwBudgetCore.cs', 'LiveMB = Live();\n                if (Known && BudgetMB + Headroom < 0 && !Shrinkable()) Pressure = true;', 'LiveMB = Live(); HighWaterMB = LiveMB;\n                if (Known && BudgetMB + Headroom < 0 && !Shrinkable()) Pressure = true;', 'a shrink returns address space (G-572)'],
  ['MwBudgetCore.cs', 'if (w.Tier < w.Required) w.Tier = w.Required;', '', 'required tier not served'],
  ['MwBudgetCore.cs', 'BudgetMB - spent - charge > kGrowKeepMB)', 'BudgetMB - spent - charge > 0)', 'grow margin lost'],
  ['MwBudgetCore.cs', 'if (inp.NowMs - mNegSince >= kShrinkAfterMs) Shrink(inp.NowMs);', 'Shrink(inp.NowMs);', 'shrink without the 10 s wait'],
  ['MwBudgetCore.cs', 'if (!fresh && now - clock.LastStepMs < kStepGapMs) { Limited++; return false; }', '', 'two grow steps of a window within 20 s'],
  ['MwBudgetCore.cs', 'if (now - pick.LastStepMs < kStepGapMs) { Limited++; return; }', '', 'two shrink steps of a window within 20 s'],
  ['MwBudgetCore.cs', 'if (Known && !inp.Busy)', 'if (Known)', 'optional steps while Busy'],
  ['MwBudgetCore.cs', 'if (SlideOf(clock)) return false;', '', 'MW-2: the sliding slot grows'],
  ['MwBudgetCore.cs', 'if (!w.Camera && !SlideOf(w) && w.Tier > w.Required', 'if (!w.Camera && w.Tier > w.Required', 'MW-2: the sliding slot shrinks'],
  ['MwBudgetCore.cs', 'if (SlideOf(cam)) cam = null;', '', 'MW-2: the sliding camera slot shrinks'],
  ['MwBudgetCore.cs', 'if (w == null || SlideOf(w) || now - w.LastCutMs < kCutGapMs) return false;', 'if (w == null || now - w.LastCutMs < kCutGapMs) return false;', 'MW-2: a cut in the sliding slot'],
  ['MwBudgetCore.cs', 'return BusySlot != 0 && w != null && w.Id == BusySlot; }', 'return BusySlot != 0 && w != null; }', 'MW-2: a slide of one slot holds every window'],
  ['MwBudgetCore.cs', 'BusySlot = inp.BusySlot;\n', '', 'MW-2: the sliding slot never reaches the controller'],
  ['MwBudgetCore.cs', 'BudgetMB = Known ? raw - (int)Math.Ceiling(PendingMB) : 0;', 'BudgetMB = Known ? raw : 0;', 'queued content not taken off B'],
  ['MwBudgetCore.cs', 'return a.Tier != b.Tier ? a.Tier - b.Tier : a.Id - b.Id; });   // smallest first', 'return a.Tier != b.Tier ? b.Tier - a.Tier : a.Id - b.Id; });', 'largest secondary grows first'],
  ['MwBudgetCore.cs', 'mb -= kSaveMarginMB;', '', 'save margin lost'],
  ['MwBudgetCore.cs', 'Pressure = (Known && need > 0f && BudgetMB - need < 0) ||', 'Pressure =', 'pressure not reported for required growth'],
  ['MwBudgetCore.cs', 'Pressure = (Known && need > 0f && BudgetMB - need < 0) ||', 'Pressure = (Known && BudgetMB - need < 0) ||', 'pressure while optional tiers can still shrink'],
  ['MwBudgetCore.cs', 'if (Known && BudgetMB + Headroom < 0 && !Shrinkable()) Pressure = true;', '', 'no pressure when nothing optional is left'],
  ['MwBudgetCore.cs', 'else if (cam != null && cam.Tier / 2 - RenderCutM > kRenderFloorM)', 'else if (cam != null && cam.Tier / 2 - RenderCutM > 0)', 'render radius below its floor'],
  ['MwBudgetCore.cs', 'float charge = Math.Max(0f, Live() - HighWaterMB);\n                bool ok', 'float charge = Live() - CostMB(oldTier, w != null && w.Camera, Rate);\n                bool ok', 'regrowth under the mark charged again'],
  ['MwSidecarCore.cs', 'if (f.Key != key) { r.Why = "another save\'s key"; return r; }', '', 'another save\'s sidecar accepted'],
  ['MwSidecarCore.cs', 'if (f.Ticks != ticks) {', 'if (f.Ticks != ticks && ticks < 0) {', 'a stale sidecar accepted'],
  ['MwSidecarCore.cs', 'if (f.Moved && !r1Window) {', 'if (f.Moved && !r1Window && ticks < 0) {', 'MW-2: moved slots placed without the R-1 window'],
  ['MwSidecarCore.cs', 'if (f.Moved && !r1Window) {', 'if (!r1Window) {', 'MW-2: a line that moved nothing refused without R-1'],
  ['MwSidecarCore.cs', 'if (!t.Has(sims[i].X, sims[i].Z))\n                    {', 'if (!t.Has(sims[i].X, sims[i].Z) && s == 0)\n                    {', 'a listed Sim outside its slot not damage'],
  ['MwSidecarCore.cs', 'if (!sims[i].Placed) { r.Unplaced++; continue; }', '', 'an unplaced listed Sim counted as damage'],
  ['MwSidecarCore.cs', 'if (t.Ax != 0 || t.Az != 0) return "slot " + t.Id + " has an offset but nothing moved"; continue;', 'continue;', 'offset without a move accepted'],
  ['MwSidecarCore.cs', 'float g = MwSlotsCore.kGuardM;', 'float g = 0;', 'moved slots without a guard accepted'],
  ['MwSidecarCore.cs', 'if (v != kVersion) { why = "version"; return null; }', '', 'another version read'],
  ['MwSidecarCore.cs', 'if (!c.Lit("}") || c.I != c.S.Length) return null;', 'if (!c.Lit("}")) return null;', 'trailing text accepted'],
  ['MwSidecarCore.cs', 'return x >= X0 && x < X1 && z >= Z0 && z < Z1;', 'return x >= X0 && x <= X1 && z >= Z0 && z <= Z1;', 'closed rectangle'],
  ['MwSidecarCore.cs', 'if (t.X0 < lx || t.Z0 < lz || t.X1 > lx + qx * c || t.Z1 > lz + qz * c) return "slot " + t.Id + " outside Q";', '', 'a moved slot outside Q accepted'],
  ['MwSidecarCore.cs', 'if (real > MwSlotsCore.kCap) return real + " locations over the cap";', '', 'over the cap accepted'],
  ['MwSidecarCore.cs', 'foreach (ulong s in t.Sims) { if (sims.ContainsKey(s)) return "a Sim in two slots"; sims[s] = true; }', 'foreach (ulong s in t.Sims) sims[s] = true;', 'a Sim in two slots accepted'],
  ['MwSidecarCore.cs', 'if (t.Has(sims[i].X, sims[i].Z) && (home == null || (home.Pocket && !t.Pocket))) home = t;', 'if (t.Has(sims[i].X, sims[i].Z) && home == null) home = t;', 'an unlisted Sim joins the pocket, not the location'],
  ['MwSidecarCore.cs', 'return sims > kMaxSims || s.Length > kMaxChars ? null : s.ToString();', 'return s.ToString();', 'a line over the limits written'],
  ['MwSameSlotCore.cs', 'if (t == null || t.N < 2 || !t.Moved) return true;', 'if (t == null || t.N < 1 || !t.Moved) return true;', 'a single window is filtered'],
  ['MwSameSlotCore.cs', 'if (t == null || t.N < 2 || !t.Moved) return true;', 'if (t == null || t.N < 2) return true;', 'MW-2: slots separated before any content is moved'],
  ['MwSameSlotCore.cs', 'if (float.IsNaN(ax) || float.IsNaN(az) || float.IsNaN(bx) || float.IsNaN(bz)) return true;', '', 'an unknown position is filtered'],
  ['MwSameSlotCore.cs', 'if (a && b) return true;', 'if (a || b) return true;', 'a slot sees outside itself'],
  ['MwSameSlotCore.cs', 'return !any;', 'return false;', 'points outside every slot are separated'],
  ['MwSameSlotCore.cs', 'if (farthest) c = -c;', '', 'H1 order: farthest picks the nearest'],
  ['MwSameSlotCore.cs', 'return c != 0 ? c : a.CompareTo(b);', 'return c != 0 ? c : b.CompareTo(a);', 'H1 order: equal distances not in list order'],
  ['MwSameSlotCore.cs', 'any |= a || b;', '', 'a slot sees the space outside the windows'],
  ['MwSameSlotCore.cs', 'mE = new Entry[n]; Array.Copy(e, mE, n);', 'mE = e;', 'the table follows the caller\'s buffer'],
  ['MwSameSlotCore.cs', 'return x >= X0 && x < X1 && z >= Z0 && z < Z1;', 'return x >= X0 && x <= X1 && z >= Z0 && z <= Z1;', 'closed rectangle'],
  ['MwArmCore.cs', 'if (stripSlot != 0 && stripSlot != slot) return', 'if (stripSlot != 0) return', 'MW-2 arm: the slot whose strip pends cannot be armed again'],
  ['MwArmCore.cs', 'if (stripSlot != 0 && stripSlot != slot) return', 'if (stripSlot < 0 && stripSlot != slot) return', 'MW-2 arm: another slot armed while a strip is being built'],
  ['MwArmCore.cs', 'if (o.Key == slot) continue;', '', 'MW-2 arm: a slot is its own neighbour'],
  ['MwArmCore.cs', 'c.I1 + guard <= q.I0 || q.I1 + guard <= c.I0 || c.J1 + guard <= q.J0 || q.J1 + guard <= c.J0', 'c.I1 <= q.I0 || q.I1 + guard <= c.I0 || c.J1 + guard <= q.J0 || q.J1 + guard <= c.J0', 'MW-2 guard: none to the east of the new slot'],
  ['MwArmCore.cs', 'c.I1 + guard <= q.I0 || q.I1 + guard <= c.I0 || c.J1 + guard <= q.J0 || q.J1 + guard <= c.J0', 'c.I1 + guard <= q.I0 || q.I1 <= c.I0 || c.J1 + guard <= q.J0 || q.J1 + guard <= c.J0', 'MW-2 guard: none to the west of the new slot'],
  ['MwArmCore.cs', 'c.I1 + guard <= q.I0 || q.I1 + guard <= c.I0 || c.J1 + guard <= q.J0 || q.J1 + guard <= c.J0', 'c.I1 + guard <= q.I0 || q.I1 + guard <= c.I0 || c.J1 <= q.J0 || q.J1 + guard <= c.J0', 'MW-2 guard: none to the south of the new slot'],
  ['MwArmCore.cs', 'c.I1 + guard <= q.I0 || q.I1 + guard <= c.I0 || c.J1 + guard <= q.J0 || q.J1 + guard <= c.J0', 'c.I1 + guard <= q.I0 || q.I1 + guard <= c.I0 || c.J1 + guard <= q.J0 || q.J1 <= c.J0', 'MW-2 guard: none to the north of the new slot'],
  ['MwArmCore.cs', 'x >= 256f * q.I0 && x < 256f * q.I1 && z >= 256f * q.J0 && z < 256f * q.J1', 'x >= 256f * q.I0 && x <= 256f * q.I1 && z >= 256f * q.J0 && z < 256f * q.J1', 'MW-2 find: the east edge is the slot\'s'],
  ['MwArmCore.cs', 'x >= 256f * q.I0 && x < 256f * q.I1 && z >= 256f * q.J0 && z < 256f * q.J1', 'x >= 256f * q.I0 && x < 256f * q.I1 && z >= 256f * q.J0 && z <= 256f * q.J1', 'MW-2 find: the south edge is the slot\'s'],
  ['MwArmCore.cs', 'x >= 256f * q.I0 && x < 256f * q.I1 && z >= 256f * q.J0 && z < 256f * q.J1', 'x > 256f * q.I0 && x < 256f * q.I1 && z >= 256f * q.J0 && z < 256f * q.J1', 'MW-2 find: the west edge is not the slot\'s'],
  ['MwArmCore.cs', 'x >= 256f * q.I0 && x < 256f * q.I1 && z >= 256f * q.J0 && z < 256f * q.J1', 'x >= 256f * q.I0 && x < 256f * q.I1 && z >= 256f * q.I0 && z < 256f * q.I1', 'MW-2 find: z measured against the x cells'],
  ['MwArmCore.cs', 'return busy ? slideSlot : stripPending > 0 ? stripSlot : 0;', 'return busy ? slideSlot : stripSlot;', 'MW-2 held: a slot held with no strip pending'],
  ['MwArmCore.cs', 'return busy ? slideSlot : stripPending > 0 ? stripSlot : 0;', 'return stripPending > 0 ? stripSlot : busy ? slideSlot : 0;', 'MW-2 held: a pending strip hides the running command\'s slot'],
  ['MwArmCore.cs', 'return busy ? slideSlot : stripPending > 0 ? stripSlot : 0;', 'return busy ? slideSlot : 0;', 'MW-2 held: a pending strip holds nothing'],
  ['MwArmCore.cs', 'return busy ? slideSlot : stripPending > 0 ? stripSlot : 0;', 'return busy ? slideSlot : stripPending > 1 ? stripSlot : 0;', 'MW-2 held: the last pending cell does not hold'],
  ['MwArmCore.cs', 'return code == -89 ? "mask-step-over-guard"', 'return code == -95 ? "mask-step-over-guard"', 'MW-2 why: the guard refusal is not named'],
  ['MwArmCore.cs', 'code == -97 ? "mask-slot-moved" : code == -98 ? "mask-needs-terrain"', 'code == -98 ? "mask-slot-moved" : code == -97 ? "mask-needs-terrain"', 'MW-2 why: two refusals swapped'],
  ['MwArmCore.cs', 'if (exM % 256 != 0 || ezM % 256 != 0) return false;', 'if (ezM % 256 != 0) return false;', 'MW-2 place: an x extra that is not one slot\'s is written'],
  ['MwArmCore.cs', 'if (exM % 256 != 0 || ezM % 256 != 0) return false;', 'if (exM % 256 != 0) return false;', 'MW-2 place: a z extra that is not one slot\'s is written'],
  ['MwArmCore.cs', 's.Ax = exM / 256; s.Az = ezM / 256;', 's.Ax = ezM / 256; s.Az = exM / 256;', 'MW-2 place: the offset\'s axes swapped'],
  ['MwArmCore.cs', 's.X0 = 256f * c.I0; s.Z0 = 256f * c.J0;', 's.X0 = 256f * c.J0; s.Z0 = 256f * c.I0;', 'MW-2 place: the rectangle\'s axes swapped'],
  ['MwArmCore.cs', 'return extraM == kNoExtra ? shift : shift + extraM; }', 'return shift + extraM; }', 'MW-2 frame: cells of no one slot add their refusal to the shift'],
  ['MwArmCore.cs', 'return extraM == kNoExtra ? shift : shift + extraM; }', 'return extraM == kNoExtra ? shift : shift; }', 'MW-2 frame: a slot\'s place read in the window\'s frame (LongRoute)'],
  ['MwArmCore.cs', 'ox = 256f * c.I0 - frameX; oz = 256f * c.J0 - frameZ;', 'ox = 256f * c.I0 + frameX; oz = 256f * c.J0 - frameZ;', 'MW-2 set window: the frame added, not taken off'],
  ['MwArmCore.cs', 'ox = 256f * c.I0 - frameX; oz = 256f * c.J0 - frameZ;', 'ox = 256f * c.I0 - frameX; oz = 256f * c.J0 - frameX;', 'MW-2 set window: z in x\'s frame'],
  ['MwArmCore.cs', 'w = 256f * (c.I1 - c.I0); h = 256f * (c.J1 - c.J0);', 'w = 256f * (c.J1 - c.J0); h = 256f * (c.J1 - c.J0);', 'MW-2 set window: the width is the height'],
  ['MwArmCore.cs', 'return whole != null && whole[1] > whole[0] && whole[3] > whole[2] ? whole : box; }', 'return whole != null && whole[1] > whole[0] && whole[3] > whole[2] ? box : box; }', 'MW-2 live box: only the armed slot is live (LivePoint)'],
  ['MwArmCore.cs', 'return whole != null && whole[1] > whole[0] && whole[3] > whole[2] ? whole : box; }', 'return whole != null && whole[3] > whole[2] ? whole : box; }', 'MW-2 live box: a box empty on x taken for the whole window'],
  ['MwArmCore.cs', 'return whole != null && whole[1] > whole[0] && whole[3] > whole[2] ? whole : box; }', 'return whole != null && whole[1] > whole[0] ? whole : box; }', 'MW-2 live box: a box empty on z taken for the whole window'],
  ['MwArmCore.cs', 'if (In(o.Value, (float)(setX + shiftX + ex), (float)(setZ + shiftZ + ez))) { frameX = shiftX + ex; frameZ = shiftZ + ez; return o.Key; }', 'if (In(o.Value, (float)(setX + shiftX), (float)(setZ + shiftZ + ez))) { frameX = shiftX + ex; frameZ = shiftZ + ez; return o.Key; }', 'MW-2 shown: the slot\'s frame not tried on x (the parked objects of a save)'],
  ['MwArmCore.cs', 'if (In(o.Value, (float)(setX + shiftX + ex), (float)(setZ + shiftZ + ez))) { frameX = shiftX + ex; frameZ = shiftZ + ez; return o.Key; }', 'if (In(o.Value, (float)(setX + shiftX + ex), (float)(setZ + shiftZ))) { frameX = shiftX + ex; frameZ = shiftZ + ez; return o.Key; }', 'MW-2 shown: the slot\'s frame not tried on z'],
  ['MwArmCore.cs', 'if (In(o.Value, (float)(setX + shiftX + ex), (float)(setZ + shiftZ + ez))) { frameX = shiftX + ex; frameZ = shiftZ + ez; return o.Key; }', 'if (In(o.Value, (float)(setX + shiftX + ex), (float)(setZ + shiftZ + ez))) { return o.Key; }', 'MW-2 shown: the slot\'s record placed in the window\'s frame'],
  ['MwArmCore.cs', 'hidden = -1;', 'hidden = 0;', 'MW-2 shown: a record restored into cells that show another place'],
  ['MwArmCore.cs', 'if (!extra(o.Value, out ex, out ez)) continue;', 'extra(o.Value, out ex, out ez);', 'MW-2 shown: cells that are not one slot\'s take a record'],
];
let caught = 0;
for (const [i, [core, from, to, what]] of mutants.entries()) {
  const text = readFileSync(join(src, core), 'utf8').replace(/\r\n/g, '\n');  // patterns use \n; the working copy may be CRLF
  if (text.split(from).length !== 2) throw new Error(`mutant ${i} (${what}): pattern not found exactly once in ${core}`);
  const f = join(out, `${core.replace('.cs', '')}.m${i}.cs`), e = join(out, `multiwindow-m${i}.exe`);
  writeFileSync(f, text.replace(from, to));
  build(e, [core, f]);
  let failed = false;
  try { execFileSync(e, [], { stdio: 'pipe' }); } catch { failed = true; }
  if (failed) caught++; else console.log(`MUTANT SURVIVED ${i}: ${what}`);
}
console.log(`multiwindow mutations: ${caught}/${mutants.length} caught`);
if (caught !== mutants.length) process.exit(1);
