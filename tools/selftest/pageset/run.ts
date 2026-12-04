// Offline self-check of the P1 page set (mods/atlas/src/PageSetCore.cs): the rule (paged, kept inventory, kept slotted,
// riding, household/unknown) and a model round trip (out, drop, in: contents reattached, census equal, no duplicates, no
// orphans, nested inventory, household inventory untouched), and the save gate of a dropped lot with its mutation runs
// (each mutant of PageSetCore.cs must compile and fail the check). The in-game queue proves it on a real lot.
//   node tools/selftest/pageset/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const core = join(ROOT, 'mods', 'atlas', 'src', 'PageSetCore.cs');
const build = (exe: string, coreFile: string) => execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'PageSetTest.cs'), coreFile], { stdio: 'inherit' });
const exe = join(out, 'pageset-test.exe');
build(exe, core);
execFileSync(exe, [], { stdio: 'inherit' });

// [from, to, what]: each `from` must occur exactly once in PageSetCore.cs
const mutants: [string, string, string][] = [
  ['(stage == kStageDropped && !loaderInFlight); }', '(stage == kStageDropped && loaderInFlight); }', 'save gate: dropped lot saved empty'],
  ['(stage == kStageDropped && !loaderInFlight); }', '(stage == kStageDropped); }', 'save gate: loader A in flight refused'],
  ['(stage == kStageDropped && !loaderInFlight); }', '(stage >= kStageDropped && !loaderInFlight); }', 'save gate: a paged-in lot refuses'],
  ['return parked != 0 || (stage', 'return (stage', 'save gate: parked lots saved empty'],
  ['return parked != 0 || (stage', 'return parked != 0 && (stage', 'save gate: parked lots only refuse with a dropped one'],
  ['public const int kStageDropped = 2;', 'public const int kStageDropped = 1;', 'save gate: written page (lot intact) refuses, dropped passes'],
];
const src = readFileSync(core, 'utf8').replace(/\r\n/g, '\n');  // patterns use \n; the working copy may be CRLF
let caught = 0;
for (const [i, [from, to, what]] of mutants.entries()) {
  if (src.split(from).length !== 2) throw new Error(`mutant ${i} (${what}): pattern not found exactly once`);
  const f = join(out, `PageSetCore.m${i}.cs`), e = join(out, `pageset-m${i}.exe`);
  writeFileSync(f, src.replace(from, to));
  build(e, f);
  let failed = false;
  try { execFileSync(e, [], { stdio: 'pipe' }); } catch { failed = true; }
  if (failed) caught++; else console.log(`MUTANT SURVIVED ${i}: ${what}`);
}
console.log(`pageset mutations: ${caught}/${mutants.length} caught`);
if (caught !== mutants.length) process.exit(1);
