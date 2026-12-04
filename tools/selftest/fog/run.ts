// Offline self-check of the progressive fog, crossing gate and prefetch core (mods/atlas/src/FogCore.cs, docs/022 §8.8.29 item 5):
// stage per tile and lot, gate decisions (household, unknown scope, NPC), prefetch order and hits, cost line.
//   node tools/selftest/fog/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'fog-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'FogTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'FogCore.cs'), join(ROOT, 'mods', 'atlas', 'src', 'LotFootprint.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
