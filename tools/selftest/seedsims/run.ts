// Offline self-check of seed-only far Sims P1-P4 (mods/atlas/src/SeedCore.cs, SeedRules.cs, sims-3-modernization docs/361):
// the mix, G's golden vectors and determinism, the closed form in time, the sidecar round trip, version / pg bumps, repair
// decisions; P2-P4: looks pool keys and index, the evict test, far test, shadow pick, save gate, relationship audit,
// virtual lookup.
// The exe runs twice: two processes must print the same result (no state, no clock, no random source in G).
//   node tools/selftest/seedsims/run.ts [--print]
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'seedsims-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'SeedTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'SeedCore.cs'),
  join(ROOT, 'mods', 'atlas', 'src', 'SeedRules.cs')], { stdio: 'inherit' });
const args = process.argv.includes('--print') ? ['--print'] : [];
const a = spawnSync(exe, args, { encoding: 'utf8' }), b = spawnSync(exe, args, { encoding: 'utf8' });
process.stdout.write(a.stdout);
if (a.stdout !== b.stdout || a.status !== b.status) { console.error('seedsims selftest: FAIL (two runs differ)'); process.exit(1); }
if (a.status !== 0) process.exit(a.status ?? 1);

// mutation runs: each mutant of a rule must compile and fail the check (file, from, to, what)
const mutants: [string, string, string, string][] = [
  ['SeedRules.cs', 'if (float.IsNaN(x) || float.IsNaN(z)) return true;', 'if (float.IsNaN(x)) return true;', 'NaN z passes the save gate'],
  ['SeedRules.cs', 'if (!boundsOk || !(x1 > x0) || !(z1 > z0)) return false;', 'if (!boundsOk) return false;', 'empty box judged'],
  ['SeedRules.cs', 'return x < x0 - kOutsideSlackM || z < z0 - kOutsideSlackM ||', 'return x < -kOutsideSlackM || z < -kOutsideSlackM ||', 'origin assumed 0'],
  ['SeedRules.cs', 'x > x1 + kOutsideSlackM || z > z1 + kOutsideSlackM;', 'x > 8193f || z > 8193f;', 'fixed 8193 m box back'],
  ['SeedRules.cs', 'return recorded == open ? kLooksSame : kLooksSwapped;', 'return kLooksSame;', 'swapped looks pool accepted'],
  ['SeedRules.cs', 'return recorded != 0 ? recorded : open; }', 'return open != 0 ? open : recorded; }', 'a swapped pool overwrites the recorded hash'],
  ['SeedCore.cs', 'state.Pg = hit.Pg; state.Looks = hit.Looks; }\n            else {', 'state.Pg = hit.Pg; }\n            else {', 'a stale file forgets the recorded pool'],
  ['SeedCore.cs', 'Hex(Field(l, "lk"), out w.Looks);', 'Hex(Field(l, "h"), out w.Looks);', 'looks hash read from another field'],
  ['SeedCore.cs', 'kFileVersion = 2, kFileMin = 1;', 'kFileVersion = 2, kFileMin = 2;', 'version-1 readers locked out'],
  ['SeedRules.cs', 'return (id & 1UL) != 0 && madeThisSession; }', 'return (id & 1UL) != 0; }', 'any odd id is stripped'],
  ['SeedRules.cs', 'return (id & 1UL) != 0 && madeThisSession; }', 'return madeThisSession; }', 'an even id is stripped'],
  ['SeedCore.cs', 'return !eaHousehold || shell; }', 'return !eaHousehold; }', 'a shell with an EA household is no slot (SeedShell does nothing)'],
  ['SeedCore.cs', 'return !eaHousehold || shell; }', 'return true; }', 'an ordinary lot with an EA household is a slot'],
  ['SeedRules.cs', '+ " " + career + ":" + SeedCore.N(level);', '+ " " + career;', 'the career level is not in the durable line'],
  ['SeedRules.cs', '(int)((id >> 1) % (ulong)count); }', '(int)(id % (ulong)count); }', 'the branch reads bit 0, set on every generated id'],
  ['SeedRules.cs', 'return count <= 1 ? 0 : (int)', 'return (int)', 'an empty level list divides by zero'],
  ['SeedCore.cs', 'if (!SlotOpen(eaHousehold, shell)) return kSkipEa;', 'if (!SlotOpen(eaHousehold, false)) return kSkipEa;', 'the slot rule ignores the shell'],
];
const srcDir = join(ROOT, 'mods', 'atlas', 'src');
let caught = 0;
for (const [i, [file, from, to, what]] of mutants.entries()) {
  const text = readFileSync(join(srcDir, file), 'utf8').replace(/\r\n/g, '\n');  // patterns use \n; the working copy may be CRLF
  if (text.split(from).length !== 2) throw new Error(`mutant ${i} (${what}): pattern not found exactly once`);
  const f = join(out, `seed-m${i}-${file}`), e = join(out, `seedsims-m${i}.exe`);
  writeFileSync(f, text.replace(from, to));
  execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${e}`, join(import.meta.dirname, 'SeedTest.cs'),
    ...['SeedCore.cs', 'SeedRules.cs'].map(n => n === file ? f : join(srcDir, n))], { stdio: 'inherit' });
  if (spawnSync(e, [], { encoding: 'utf8' }).status !== 0) caught++; else console.log(`MUTANT SURVIVED ${i}: ${what}`);
}
console.log(`seedsims mutations: ${caught}/${mutants.length} caught`);
process.exit(caught === mutants.length ? 0 : 1);
