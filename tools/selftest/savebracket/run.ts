// Offline self-check of mods/atlas/src/SaveBracket.cs (v2 gates, handler order, travel saves, Status) against stub
// game types (SaveBracketTest.cs); no game DLLs needed.
//   node tools/selftest/savebracket/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync, readdirSync, readFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');

// Order scan: no two gates and no two handlers of mods/atlas/src may share an order (equal orders run in boot order).
// A gate and a handler may share one (born 35 / 35): they are two lists.
const REG = /SaveBracket\.(RegisterGate|Register)\(\s*"([^"]+)"\s*,\s*(\d+)\s*,/g;
function dupOrders(sources: Record<string, string>): string[] {
  const seen = new Map<string, string>(), bad: string[] = [];
  for (const file of Object.keys(sources).sort())
    for (const m of sources[file].matchAll(REG)) {
      const key = `${m[1] === 'RegisterGate' ? 'gate' : 'handler'} order ${m[3]}`, who = `${m[2]} (${file})`;
      const first = seen.get(key);
      if (first && !first.startsWith(`${m[2]} (`)) bad.push(`${key}: ${first} and ${who}`);
      else seen.set(key, who);
    }
  return bad;
}
const cases: [string, Record<string, string>, number][] = [
  ['two gates, one order', { 'A.cs': 'SaveBracket.RegisterGate("seed", 40, x);', 'B.cs': 'SaveBracket.RegisterGate("fd", 40, y);' }, 1],
  ['two handlers, one order', { 'A.cs': 'SaveBracket.Register("a", 10, p, q); SaveBracket.Register( "b" , 10 , p, q);' }, 1],
  ['gate and handler share an order', { 'A.cs': 'SaveBracket.RegisterGate("born", 35, Gate); SaveBracket.Register("born", 35, Pre, Post);' }, 0],
  ['different orders', { 'A.cs': 'SaveBracket.RegisterGate("seed", 40, x); SaveBracket.RegisterGate("fd", 47, y);' }, 0],
  ['same name twice is one entry', { 'A.cs': 'SaveBracket.RegisterGate("a", 5, x); SaveBracket.RegisterGate("a", 5, x);' }, 0],
  ['other calls do not match', { 'A.cs': 'Bracket.RegisterGate("a", 5, x); SaveBracket.Status(); SaveBracket.RegisterGate(name, 5, x);' }, 0],
];
for (const [name, src, want] of cases)
  if (dupOrders(src).length !== want) { console.error(`savebracket order scan: case FAIL ${name}`); process.exit(1); }
const srcDir = join(ROOT, 'mods', 'atlas', 'src'), sources: Record<string, string> = {};
for (const f of readdirSync(srcDir).filter(f => f.endsWith('.cs') && f !== 'SaveBracket.cs')) sources[f] = readFileSync(join(srcDir, f), 'utf8');
const regs = Object.values(sources).reduce((n, s) => n + [...s.matchAll(REG)].length, 0);
const dups = dupOrders(sources);
if (regs < 10 || dups.length) { console.error(`savebracket order scan: FAIL (${regs} registrations)\n  ${dups.join('\n  ')}`); process.exit(1); }
console.log(`savebracket order scan: PASS (${regs} registrations, ${cases.length} cases, no duplicate order)`);

const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const exe = join(out, 'savebracket-test.exe');
execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`,
  join(import.meta.dirname, 'SaveBracketTest.cs'), join(ROOT, 'mods', 'atlas', 'src', 'SaveBracket.cs')], { stdio: 'inherit' });
execFileSync(exe, [], { stdio: 'inherit' });
