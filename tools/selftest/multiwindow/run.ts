// Offline self-check of multi-window MW-1 (slot packer, mods/atlas/src/MwSlotsCore.cs) and MW-3 (location tracker,
// mods/atlas/src/MwTrackCore.cs), docs/049 §2-§6, docs/069: Q from world extents, packings for 1-8 locations, guard bands,
// the merge-else-world-switch policy, a fuzz, the small-scale test-mode fit numbers, clustering with hysteresis, pockets,
// tiers and dwell, the TestTier gate.
//   node tools/selftest/multiwindow/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'multiwindow-test.exe');
const src = join(ROOT, 'mods', 'atlas', 'src');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'MwTest.cs'), join(src, 'MwSlotsCore.cs'), join(src, 'MwTrackCore.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
