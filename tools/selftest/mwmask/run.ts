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
