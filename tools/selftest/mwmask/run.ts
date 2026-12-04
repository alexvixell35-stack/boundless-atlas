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
