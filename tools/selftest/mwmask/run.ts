// Offline self-check of the masked slide's pure core (native/atlas/mwmaskcore.h, docs/049 MW-2) with mutation runs:
// builds native/atlas/test-mwmask against the header, runs it, then builds one copy of the header per mutant and
// requires the same test to fail on each (a mutant that survives, or one that does not compile, fails the run).
//   node tools/selftest/mwmask/run.ts
// Windows-only by nature: the x86 MSVC tools atlas.asi is built with.
import { spawnSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const dir = join(ROOT, 'native', 'atlas', 'test-mwmask');
const run = (args: string[]) => spawnSync('cmd.exe', ['/d', '/c', join(dir, 'build.cmd'), ...args], { encoding: 'utf8' });

const a = run([]);
process.stdout.write(a.stdout ?? '');
if (a.status !== 0) process.exit(a.status ?? 1);

// [from, to, what]: each `from` must occur exactly once in the header (line ends as \n)
const mutants: [string, string, string][] = [
  ['const int ax = Mod(sx, W), az = Mod(sz, H);', 'const int ax = Mod(-sx, W), az = Mod(sz, H);', 'rotation: x direction reversed'],
  ['const int ax = Mod(sx, W), az = Mod(sz, H);', 'const int ax = Mod(sx, W), az = Mod(sz, W);', 'rotation: z wraps at the width'],
  ['b + ((size_t)(e.j0 + z) * w + e.i0) * esz, (size_t)W * esz);', 'b + ((size_t)(e.j0 + z) * w) * esz, (size_t)W * esz);', 'rotation: the copy starts at column 0, not at the rectangle'],
  ['* w + e.i0 + (x + ax) % W) * esz,', '* w + (x + ax) % W) * esz,', 'rotation: written at column 0, outside the rectangle'],
  ['(e.j0 + (z + az) % H) * w', '((z + az) % H) * w', 'rotation: written at row 0, outside the rectangle'],
  ['return Has(e, x, z) && !Has(e, x - dcx, z - dcz); }', 'return Has(e, x, z) && !Has(e, x + dcx, z + dcz); }', 'wrapped: the leaving side taken for the entered side'],
  ['return Has(e, x, z) && !Has(e, x - dcx, z - dcz); }', 'return !Has(e, x - dcx, z - dcz); }', 'wrapped: elements outside the rectangle count'],
  ['r.i0 < r.i1 && r.j0 < r.j1 && r.i1 <= cols && r.j1 <= rows; }', 'r.i0 < r.i1 && r.j0 < r.j1 && r.i1 <= cols && r.j1 <= rows + 1; }', 'rect: a row past the grid accepted'],
  ['return r.i0 >= 0 && r.j0 >= 0 && r.i0 < r.i1', 'return r.i0 < r.i1', 'rect: negative cells accepted'],
  ['if (Has(r, fi, fj)) continue;', 'if (fi >= 0 && fi < cols && fj >= 0 && fj < rows) continue;', 'strip plan: kept when the source is anywhere in the grid (another slot)'],
  ['const int wi = r.i0 + Mod(fi - r.i0, W), wj', 'const int wi = Mod(fi, cols) + 0 * W, wj', 'strip plan: the wrapped cell taken around the whole grid'],
  ['wj = r.j0 + Mod(fj - r.j0, H);', 'wj = r.j0 + Mod(fj - r.j0, H + 1);', 'strip plan: z wraps one row late'],
  ['e.sx = e.x - (shift[0] + dx);', 'e.sx = e.x - shift[0];', 'strip plan: the source of the frame before the step'],
  ['e.osx = 256 * wi - shift[0]; e.osz = 256 * wj - shift[1];', 'e.osx = 256 * wi - shift[0]; e.osz = 256 * wj;', 'strip plan: rollback source without the shift'],
  ['e.ox = 256 * wi + dx; e.oz = 256 * wj + dz;', 'e.ox = 256 * wi; e.oz = 256 * wj + dz;', 'strip plan: rollback place without the step'],
  ['if (n >= cap) return -1;', 'if (n > cap) return -1;', 'strip plan: one cell written past the cap'],
  ['if (!Valid(r, cols, rows) || dx % 256 || dz % 256) return -2;', 'if (!Valid(r, cols, rows)) return -2;', 'strip plan: a step of part of a cell planned'],
  ['if (!Valid(r, cols, rows) || dx % 256 || dz % 256) return -2;', 'if (!Valid(r, cols, rows + 8) || dx % 256 || dz % 256) return -2;', 'strip plan: a rectangle past the last row planned'],
  ['return Has(r, i, j) && !Has(r, i + dx / 256, j + dz / 256);', 'return Has(r, i, j) && !Has(r, i - dx / 256, j - dz / 256);', 'leaving strip: the entered side taken for the leaving side'],
  ['return Has(r, i, j) && !Has(r, i + dx / 256, j + dz / 256);', 'return !Has(r, i + dx / 256, j + dz / 256);', 'leaving strip: cells of other slots leave'],
  ['return i < cols && j < rows ? tab[2 * (j * cols + i) + axis] : 0;', 'return i < cols && j < rows ? tab[2 * (j * cols + i)] + 0 * axis : 0;', 'site H: the x extra given for z'],
  ['return i < cols && j < rows ? tab[2 * (j * cols + i) + axis] : 0;', 'return i < cols && j < rows + 1 ? tab[2 * (j * cols + i) + axis] : 0;', 'site H: a row past the grid read'],
  ['return i < cols && j < rows ? tab[2 * (j * cols + i) + axis] : 0;', 'return i < cols + 1 && j < rows ? tab[2 * (j * cols + i) + axis] : 0;', 'site H: a column past the grid read (the next row\'s first cell)'],
  ['const int i = x >> 8, j = z >> 8;\n  return i < cols', 'const int i = x >> 8, j = z >> 9;\n  return i < cols', 'site H: 512 m rows'],
  ['{ tab[2 * (j * cols + i)] += dx; tab[2 * (j * cols + i) + 1] += dz; }', '{ tab[2 * (j * cols + i)] = dx; tab[2 * (j * cols + i) + 1] += dz; }', 'slot extra: a second step replaces the first'],
  ['{ tab[2 * (j * cols + i)] += dx; tab[2 * (j * cols + i) + 1] += dz; }', '{ tab[2 * (j * cols + i)] += dx; tab[2 * (j * cols + i) + 1] += dx + 0 * dz; }', 'slot extra: the x step added to z'],
  ['if (tab[2 * (j * cols + i)] != *ex || tab[2 * (j * cols + i) + 1] != *ez) return false;', 'if (tab[2 * (j * cols + i)] != *ex) return false;', 'slot extra: a rectangle mixed on z passes as one slot'],
  ['*ez = tab[2 * (r.j0 * cols + r.i0) + 1];', '*ez = tab[2 * (r.j0 * cols + r.i0)];', 'slot extra: the x extra taken for z'],
  ['if (!IsFull(r, cols, rows)) return kPartial;', '', 'arm: part of the grid armed while the table passes are whole-world'],
  ['if (slot < 1) return kBadSlot;', 'if (slot < 0) return kBadSlot;', 'arm: slot 0 (no slot) armed'],
  ['if (cols <= 0 || rows <= 0) return kNoGrid;', 'if (cols <= 0) return kNoGrid;', 'arm: a grid without rows'],
  ['if (!Valid(r, cols, rows)) return kBadRect;', 'if (!Valid(r, cols + 1, rows)) return kBadRect;', 'arm: a rectangle one column past the grid'],
  ['if (!ShiftOf(tab, cols, r, &ex, &ez)) return kMixed;', 'if (!ShiftOf(tab, cols, r, &ex, &ez) && slot < 0) return kMixed;', 'arm: a rectangle over two slots armed as one'],
  ['if (!Valid(r, cols, rows) || ox != 0.0f || oz != 0.0f ||', 'if (ox != 0.0f || oz != 0.0f ||', 'slot window: a rectangle outside the grid gets a window'],
  ['ox != 0.0f || oz != 0.0f || w != 8 * cols', 'ox != 0.0f || oz > 0.0f || w != 8 * cols', 'slot window: a routing origin north of the cell grid accepted'],
  ['ox != 0.0f || oz != 0.0f || w != 8 * cols', 'ox < 0.0f || oz != 0.0f || w != 8 * cols', 'slot window: a routing origin east of the cell grid accepted'],
  ['w != 8 * cols || h != 8 * rows) return false;', 'w != 8 * cols || h < 8 * rows) return false;', 'slot window: a graph of more rows accepted'],
  ['w != 8 * cols || h != 8 * rows) return false;', 'w != 8 * cols || h != 8 * cols) return false;', 'slot window: the rows measured by the columns'],
  ['w != 8 * cols || h != 8 * rows) return false;', 'w % (8 * cols) || h != 8 * rows) return false;', 'slot window: 16 chunks a cell side accepted'],
  ['out[0] = 256.0f * r.i0; out[1] = 256.0f * r.i1;', 'out[0] = 256.0f * r.i0; out[1] = 256.0f * (r.i1 - r.i0);', 'slot window: the width given for the east edge'],
  ['out[2] = 256.0f * r.j0; out[3] = 256.0f * r.j1;', 'out[2] = 256.0f * r.i0; out[3] = 256.0f * r.j1;', 'slot window: the west edge given for the north edge'],
  ['for (int k = 0; k < 2 * cols * rows; k++) if (tab[k]) return true;', 'for (int k = 0; k < cols * rows; k++) if (tab[k]) return true;', 'moved slot: the south half of the grid not read'],
  ['for (int k = 0; k < 2 * cols * rows; k++) if (tab[k]) return true;', 'for (int k = 0; k < 2 * cols * rows; k += 2) if (tab[k]) return true;', 'moved slot: a z extra not seen'],
  ['for (int k = 0; k < 2 * cols * rows; k++) if (tab[k]) return true;', 'for (int k = 1; k < 2 * cols * rows; k += 2) if (tab[k]) return true;', 'moved slot: an x extra not seen'],
  ['for (int k = 0; k < 2 * cols * rows; k++) if (tab[k]) return true;', 'for (int k = 0; k < 2 * cols * rows; k++) if (tab[k] > 0) return true;', 'moved slot: an extra to the north or west not seen'],
  ['return !part && AnyExtra(tab, cols, rows) ? kSlotMoved : kGo; }', 'return (part || !part) && AnyExtra(tab, cols, rows) ? kSlotMoved : kGo; }', 'slide: a slot\'s own slide refused while a slot stands moved'],
  ['return !part && AnyExtra(tab, cols, rows) ? kSlotMoved : kGo; }', 'return !part && AnyExtra(tab, cols, rows) ? kGo : kGo; }', 'slide: the whole window slides over a moved slot'],
  ['return !part && AnyExtra(tab, cols, rows) ? kSlotMoved : kGo; }', 'return !part && tab && cols > 0 && rows > 0 ? kSlotMoved : kGo; }', 'slide: the whole window refused for ever once a slot has moved and come back'],
  ['return part && !r8 ? kNoTerrain : kGo; }', 'return (part || !part) && !r8 ? kNoTerrain : kGo; }', 'slide: the single window refused without R-8'],
  ['return part && !r8 ? kNoTerrain : kGo; }', 'return part && r8 ? kNoTerrain : kGo; }', 'slide: a slot alone refused with R-8 and let through without'],
  ['return part && !r8 ? kNoTerrain : kGo; }', 'return part && !r8 ? kGo : kGo; }', 'slide: a slot slides alone without R-8'],
  ["return a >= 0 ? a / b : -((b - 1 - a) / b); }", "return a >= 0 ? a / b : -((-a) / b); }", "tree geo: a negative offset rounded toward zero"],
  ["v[a] = -FloorDiv(-lo[a], 256); v[2 + a] = FloorDiv(hi[a], 256);", "v[a] = FloorDiv(lo[a], 256); v[2 + a] = FloorDiv(hi[a], 256);", "tree geo: the cell across the low edge counted as the slot's"],
  ["v[a] = -FloorDiv(-lo[a], 256); v[2 + a] = FloorDiv(hi[a], 256);", "v[a] = -FloorDiv(-lo[a], 256); v[2 + a] = -FloorDiv(-hi[a], 256);", "tree geo: the cell across the high edge counted as the slot's"],
  ["v[4 + a] = FloorDiv(lo[a], 256); v[6 + a] = -FloorDiv(-hi[a], 256);", "v[4 + a] = -FloorDiv(-lo[a], 256); v[6 + a] = -FloorDiv(-hi[a], 256);", "tree geo: the cell across the low edge not looked at"],
  ["v[k] = v[k] < 0 ? 0 : v[k] > n ? n : v[k];", "v[k] = v[k] < 0 ? 0 : v[k];", "tree geo: cells past the root"],
  ["g->sx = dx / 256; g->sz = dz / 256;", "g->sx = dx / 256; g->sz = dx / 256 + 0 * dz;", "tree geo: the x step taken for z"],
  ["if ((256 << d) != s0 || r.i0 < 0", "if ((256 << d) < s0 || r.i0 < 0", "tree geo: a root side that is no power of two accepted"],
  ["int d = 1; while (d < 20 && (256 << d) < s0) d++;", "int d = 0; while (d < 20 && (256 << d) < s0) d++;", "tree geo: a tree of one 256 m cell accepted (no parent level)"],
  ["r.j0 >= r.j1 || dx % 256 || dz % 256) return false;", "r.j0 >= r.j1 || dx % 256) return false;", "tree geo: a z step of part of a cell accepted"],
  ["return (((tj >> bit) & 1) << 1) | ((ti >> bit) & 1); }", "return (((ti >> bit) & 1) << 1) | ((tj >> bit) & 1); }", "tree: x and z swapped in the child index"],
  ["{ *st = kind == 0 ? 1 : 2; return 0; }", "{ *st = kind == 0 ? 2 : 1; return 0; }", "tree: a high leaf taken for an unknown node and the reverse"],
  ["if (kind != 1 || (vt && rd(node) != vt))", "if (kind != 1 || (!vt && rd(node) != vt))", "tree: the vtable of an internal node not tested"],
  ["node = rd(node + 0xC + 4 * TreeSlot(ti, tj, bit));", "node = rd(node + 0x8 + 4 * TreeSlot(ti, tj, bit));", "tree: children read one slot early (the parent link)"],
  ["else if (!Has(g.in, ti, tj)) s->edge++;", "else if (!Has(g.touch, ti, tj)) s->edge++;", "tree plan: a subtree across the slot's edge not seen"],
  ["else if (!Has(g.in, ti + g.sx, tj + g.sz)) s->leaving++;", "else if (!Has(g.in, ti - g.sx, tj - g.sz)) s->leaving++;", "tree plan: the entered side taken for the leaving side"],
  ["si = ti - g.sx, sj = tj - g.sz;", "si = ti + g.sx, sj = tj + g.sz;", "tree plan: the subtrees move against the step"],
  ["if (Has(g.in, ti, tj)) nw = Has(g.in, si, sj) ? child(si, sj) : 0;", "if (Has(g.in, ti, tj)) nw = child(si, sj);", "tree plan: a subtree of another slot pulled in"],
  ["if (Has(g.in, ti, tj)) nw = Has(g.in, si, sj) ? child(si, sj) : 0;", "if (Has(g.in, ti, tj) || ti >= 0) nw = Has(g.in, si, sj) ? child(si, sj) : 0;", "tree plan: cells of another slot rewritten"],
  ["if ((rd(nw + 4) & 3) != 1) continue;   // a leaf: no parent link", "if ((rd(nw + 4) & 3) == 7) continue;", "tree plan: a leaf's entry list taken for a parent link"],
  ["if (rd(nw + 8) != from) return kTreeShape;", "if (rd(nw + 8) != from && !from) return kTreeShape;", "tree plan: a parent link that is not the node above accepted"],
  ["if (from != p) emit(nw + 8, from, p);", "if (from == p) emit(nw + 8, from, p);", "tree plan: the parent link not rewritten under a new parent"],
  ["{ if (odd) return kTreeShape; missing = true; continue; }", "{ if (odd) return kTreeShape; continue; }", "tree plan: a subtree dropped where its new parent does not exist"],
  ["else if (changed && all0 && !nd) s->emptied++;", "else if (changed && all0 && !nd && !p) s->emptied++;", "tree dry plan: a parent left empty not seen"],
  ["else if (changed && all0 && !nd) s->emptied++;", "else if (changed && all0) s->emptied++;", "tree plan: an emptied parent still refuses with EA's maker"],
  ["if (nd->made[i].slot == slot) c = nd->made[i].node;", "if (nd->made[i].slot == slot + 1) c = nd->made[i].node;", "tree make: a missing node made once for each parent under it"],
  ["emit(slot, 0, c); emit(c + 8, 0, node);", "emit(slot, 0, c);", "tree make: the made node gets no parent link"],
  ["emit(slot, 0, c); emit(c + 8, 0, node);", "emit(c + 8, 0, node);", "tree make: the made node is not put into its slot"],
  ["|| rd(c + 8)) odd = true;", ") odd = true;", "tree make: a made node that already has a parent link accepted"],
  ["if (rd(c + 0xC + 4 * k)) odd = true;", "if (!c) odd = true;", "tree make: a made node that already holds a child accepted"],
  ["if (!nd || !root || s->high || s->edge || s->leaving) return 0;", "if (!nd || !root) return 0;", "tree make: a step refused anyway makes nodes"],
  ["if (nd->nMade >= nd->cap || !(c = mk())) return 0;", "if (!(c = mk())) return 0;", "tree make: a node listed past the list's end"],
  ["if (!had || has) break;", "if (has) break;", "tree collapse: an empty node the step did not touch is taken out"],
  ["if (!had || has) break;", "if (!had) break;", "tree collapse: a node that keeps a child is taken out"],
  ["has |= planned(node + 0xC + 4 * k) != 0;", "has |= rd(node + 0xC + 4 * k) != 0;", "tree collapse: the children as they are, not as the step leaves them"],
  ["emit(slot, node, 0); emit(node + 8, par, 0);", "emit(slot, node, 0);", "tree collapse: the emptied node keeps its parent link"],
  ["emit(slot, node, 0); emit(node + 8, par, 0);", "emit(node + 8, par, 0);", "tree collapse: the emptied node stays in its slot"],
  ["        node = par;", "        node = 0;", "tree collapse: the node above an emptied parent is not looked at"],
  ["if (!par || rd(slot) != node || rd(node + 8) != par) return kTreeShape;", "if (!par || rd(slot) != node) return kTreeShape;", "tree collapse: a parent link that is not the node above accepted"],
  ["nd->dead[nd->nDead].node = node; nd->dead[nd->nDead++].slot = slot;", "nd->dead[nd->nDead].node = node; nd->dead[nd->nDead++].slot = 0;", "tree collapse: the emptied node listed without its slot"],
  ["2 * qi < g.in.i1; qi++) {", "2 * qi < g.in.i1 - 2; qi++) {", "tree collapse: the last parent column not looked at"],
  ["return s->high ? kTreeHigh : s->edge ? kTreeEdge :", "return s->edge ? kTreeEdge : s->high ? kTreeHigh :", "tree plan: an occupied edge told before a high leaf"],
  [": full ? kTreeFull : kTreeGo;", ": full ? kTreeGo : kTreeGo;", "tree plan: a cut-off list given as the whole step"],
  ["pi <= (g.in.i1 - 1) >> 1; pi++) {", "pi < (g.in.i1 - 1) >> 1; pi++) {", "tree plan: the last parent column not planned"],
  ["pj <= (g.in.j1 - 1) >> 1; pj++) for", "pj < (g.in.j1 - 1) >> 1; pj++) for", "tree plan: the last parent row not planned"],
  ["return part && (dx > g || dx < -g", "return !part && (dx > g || dx < -g", "guard step: the whole window refused, a slot not"],
  ["(dx > g || dx < -g || dz > g || dz < -g)", "(dx < -g || dz > g || dz < -g)", "guard step: any step east"],
  ["(dx > g || dx < -g || dz > g || dz < -g)", "(dx > g || dz > g || dz < -g)", "guard step: any step west"],
  ["(dx > g || dx < -g || dz > g || dz < -g)", "(dx > g || dx < -g || dz < -g)", "guard step: any step south"],
  ["(dx > g || dx < -g || dz > g || dz < -g)", "(dx > g || dx < -g || dz > g)", "guard step: any step north"],
  ["(dx > g || dx < -g || dz > g || dz < -g)", "(dx >= g || dx < -g || dz > g || dz < -g)", "guard step: one guard's width refused"],
  ["const int g = 256 * kGuardCells;", "const int g = 512 * kGuardCells;", "guard step: the guard taken for two cells"],
  ["? e[axis != 0] : kNoExtra;", "? e[axis == 0] : kNoExtra;", "extra: the axes swapped"],
  ["return Valid(r, cols, rows) && ShiftOf(tab, cols, r, &e[0], &e[1]) ?", "return (ShiftOf(tab, cols, r, &e[0], &e[1]), Valid(r, cols, rows)) ?", "extra: a rectangle over two slots answers one extra"],
  ["return Valid(r, cols, rows) && ShiftOf(tab, cols, r, &e[0], &e[1]) ?", "return (!tab || Valid(r, cols, rows)) && ShiftOf(tab, cols, r, &e[0], &e[1]) ?", "extra: without a table a rectangle outside the grid is at home"],
  ["if ((rd(node + 4) >> 24) != 1) s->count++;", "if ((rd(node + 4) & 3) != 1) s->count++;", "census: the count read from the kind bits"],
  ["if (rd(node + 8) != up) s->link++;", "if (rd(node + 8) != up && !up) s->link++;", "census: only the root's parent link is looked at"],
  ["if (!any) s->bare++;", "", "census: a node without a child not counted"],
  ["if (vt && rd(node) != vt) { s->odd++; return; }", "if (vt && rd(node) != vt) { s->odd++; }", "census: a node of another vtable walked"],
  ["TreeCount(rd, c, node, vt, cap, depth + 1, s); }", "TreeCount(rd, c, up, vt, cap, depth + 1, s); }", "census: a child compared with the node two above"],
  ["{ s->cut = 1; return; }", "{ s->cut = 1; }", "census: the cap does not stop the walk"],
  ["rd(n + 4) != 0x01000001u || rd(n + 8)) return false;", "(rd(n + 4) & 0x00FFFFFF) != 1 || rd(n + 8)) return false;", "fresh: the count not looked at"],
  ["rd(n + 4) != 0x01000001u || rd(n + 8)) return false;", "(rd(n + 4) & 0xFF000003) != 0x01000001u || rd(n + 8)) return false;", "fresh: bits below the count not looked at"],
  ["rd(n + 4) != 0x01000001u || rd(n + 8)) return false;", "rd(n + 4) != 0x01000001u) return false;", "fresh: a parent link accepted"],
  ["for (int k = 0; k < 4; k++) if (rd(n + 0xC + 4 * k)) return false;", "for (int k = 0; k < 3; k++) if (rd(n + 0xC + 4 * k)) return false;", "fresh: the last child not looked at"],
  ["if (!n || (vt && rd(n) != vt) || rd(n + 4)", "if (!n || (vt && rd(n) == 0) || rd(n + 4)", "fresh: another vtable accepted"],
];

const out = join(dir, 'out');
mkdirSync(out, { recursive: true });
const src = readFileSync(join(ROOT, 'native', 'atlas', 'mwmaskcore.h'), 'utf8').replace(/\r\n/g, '\n');   // the working copy may be CRLF
let caught = 0;
for (const [i, [from, to, what]] of mutants.entries()) {
  if (src.split(from).length !== 2) throw new Error(`mutant ${i} (${what}): pattern not found exactly once in mwmaskcore.h`);
  const md = join(out, `m${i}`);
  mkdirSync(md, { recursive: true });
  writeFileSync(join(md, 'mwmaskcore.h'), src.replace(from, () => to));
  const r = run([md, `-m${i}`]);
  if (r.status === 3) throw new Error(`mutant ${i} (${what}) does not compile:\n${r.stdout}`);
  if (r.status !== 0) caught++; else console.log(`MUTANT SURVIVED ${i}: ${what}`);
}
console.log(`mwmask mutations: ${caught}/${mutants.length} caught`);
if (caught !== mutants.length) process.exit(1);
