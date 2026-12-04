// Offline self-check of multi-window MW-1 (slot packer, mods/atlas/src/MwSlotsCore.cs) and MW-3 (location tracker,
// mods/atlas/src/MwTrackCore.cs), docs/049 §2-§6, docs/069: Q from world extents, packings for 1-8 locations, guard bands,
// the merge-else-world-switch policy, a fuzz, the small-scale test-mode fit numbers, clustering with hysteresis, pockets,
// tiers and dwell, the TestTier gate. MW-4 (content pager per 64 m square, MwPageCore.cs; MwPageTest.cs).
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
const tests = ['MwTest.cs', 'MwPageTest.cs'].map(f => join(import.meta.dirname, f));
const cores = ['MwSlotsCore.cs', 'MwTrackCore.cs', 'MwPageCore.cs'];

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
