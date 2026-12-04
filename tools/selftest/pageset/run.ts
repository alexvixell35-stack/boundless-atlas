// Offline self-check of the P1 page set (mods/atlas/src/PageSetCore.cs): the rule (paged, kept inventory, kept slotted,
// riding, household/unknown) and a model round trip (out, drop, in: contents reattached, census equal, no duplicates, no
// orphans, nested inventory, household inventory untouched). The in-game queue proves it on a real lot.
//   node tools/selftest/pageset/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'pageset-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'PageSetTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'PageSetCore.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
