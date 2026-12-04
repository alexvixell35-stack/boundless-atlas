// Offline self-check of the route-aware paging (mods/atlas/src/RouteAwareCore.cs): route classification, the page-out
// decision (household included), mark set round trip (mark, restore, quit leaves none, bounded) and the deferral retry.
// The in-game queue (sims-3-modernization atlas-p1-routeaware-1204) proves it on Sunset Valley.
//   node tools/selftest/routeaware/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'routeaware-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'RouteAwareTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'RouteAwareCore.cs'), join(ROOT, 'mods', 'atlas', 'src', 'LotFootprint.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
