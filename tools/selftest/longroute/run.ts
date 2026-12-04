// Offline self-check of the long-route leg rule (mods/atlas/src/LongRouteCore.cs, docs/046 §4.10): direct, leg, edge,
// wait and none on a strip of tiles with a sliding window, then mutation runs: each mutant of LongRouteCore.cs must
// compile and fail the check.
//   node tools/selftest/longroute/run.ts
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';
const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
mkdirSync(out, { recursive: true });
const core = join(ROOT, 'mods', 'atlas', 'src', 'LongRouteCore.cs'), test = join(import.meta.dirname, 'LongRouteTest.cs');
const build = (exe: string, src: string) =>
  execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`, test, src], { stdio: 'inherit' });

const exe = join(out, 'longroute-test.exe');
build(exe, core);
const a = spawnSync(exe, [], { encoding: 'utf8' });
process.stdout.write(a.stdout);
if (a.status !== 0) process.exit(a.status ?? 1);

const mutants: [string, string, string][] = [
  ['{ r.Kind = kDirect; r.X = goalX - ox; r.Z = goalZ - oz; return r; }', '{ }', 'a goal in the window gets a leg'],
  ['r.Kind = kDirect; r.X = goalX - ox;', 'r.Kind = kDirect; r.X = goalX;', 'direct goal left in the world frame'],
  ['if (!In(x, z, ox, oz, w, h, 0f)) break;', 'if (!In(x, z, ox, oz, w, h, 0f)) continue;', 're-entry after an exit used'],
  ['if (In(x, z, ox, oz, w, h, m)) leg = i;', 'leg = i;', 'margin ignored'],
  ['float m = kMarginChunks * kChunkM;', 'float m = kChunkM;', 'margin of one chunk'],
  ['if (dx * dx + dz * dz <= kReachedM * kReachedM) first = i + 1;', 'if (dx * dx + dz * dz < 0f) first = i + 1;', 'a reached hop is planned again'],
  ['if (dx * dx + dz * dz <= kReachedM * kReachedM) first = i + 1;', 'if (dx * dx + dz * dz <= kReachedM * kReachedM && first == 0) first = i + 1;', 'only the first reached hop counts'],
  ['else r.Kind = first > 0 ? kWait : kNone;', 'else r.Kind = kWait;', 'wait away from the window edge'],
  ['r.X = hops[2 * r.Hop] - ox; r.Z = hops[2 * r.Hop + 1] - oz;', 'r.X = hops[2 * r.Hop]; r.Z = hops[2 * r.Hop + 1];', 'leg handed over in the world frame'],
  ['for (int i = 0; i < 2 * count; i++) if (Bad(hops[i])) return r;', '', 'a damaged answer used'],
  ['hops.Length < 2 * count ||', '', 'count past the array read'],
  ['count > kMaxHops ||', '', 'more hops than one answer taken'],
  ['|| !(w > 2f * m) || !(h > 2f * m)) return r;', ') return r;', 'a window smaller than its margins used'],
  ['x <= ox + w - m && z <= oz + h - m;', 'x <= ox + w - m;', 'north edge not tested'],
  ['Bad(w) || Bad(h) || !(w > 0f) || !(h > 0f)) return r;', 'Bad(w) || Bad(h)) return r;', 'empty window used'],
  ['if (legQueued) return Make(kIdle, 0f, 0f, false, null);   // EA is routing', '', 'a leg in flight is replaced'],
  ['if (!there) return Make(kEnd, 0f, 0f, false, "leg-ended-short");', '', 'a cancelled leg is pushed again'],
  ['there ? "arrived" : "final-ended-short"', '"arrived"', 'a final plan that ended short counts as arrived'],
  ['if (t.Legs >= kMaxLegs) return Make(kEnd, 0f, 0f, false, "too-many-legs");', '', 'no leg cap'],
  ['if (nowMs - t.WaitSince > kWaitMs) return Make(kEnd, 0f, 0f, false, "slide-timeout");', '', 'waits for ever'],
  ['t.LegX = leg.X + ox; t.LegZ = leg.Z + oz;', 't.LegX = leg.X; t.LegZ = leg.Z;', 'arrival tested in the window frame'],
  ['LongRouteCore.Pick(ok ? hops : null, ok ? count : 0,', 'LongRouteCore.Pick(hops, count,', 'hops of a refused call used'],
  ['|| t.WaitOx != ox || t.WaitOz != oz) {', ') {', 'a slide does not restart the wait'],
  ['t.WaitSince = -1; t.InFlight = true; t.Final = true;', 't.WaitSince = -1; t.InFlight = true; t.Final = false;', 'the final plan is taken for a leg'],
  ['if (!household) return kNpc;', '', 'auto: an NPC gets a trip'],
  ['return px < 0f || pz < 0f || px > w || pz > h;', 'return px < 0f || px > w || pz > h;', 'auto: south edge not tested'],
  ['return px < 0f || pz < 0f || px > w || pz > h;', 'return px < 0f || pz < 0f || px >= w || pz >= h;', 'auto: the edge line is far (Pick calls it direct)'],
  ['Bad(w) || Bad(h) || !(w > 0f) || !(h > 0f)) return false;', 'Bad(w) || Bad(h)) return false;', 'auto: an empty window makes every goal far'],
  ['if (Bad(px) || Bad(pz) || Bad(w)', 'if (Bad(w)', 'auto: a NaN point is far'],
  ['if (!far || !walker || Bad(gx) || Bad(gz)) return kPass;', 'if (!far || Bad(gx) || Bad(gz)) return kPass;', 'auto: a car or boat gets a trip'],
  ['if (!far || !walker || Bad(gx) || Bad(gz)) return kPass;', 'if (!walker || Bad(gx) || Bad(gz)) return kPass;', 'auto: a goal in the window opens a trip'],
  ['if (!far || !walker || Bad(gx) || Bad(gz)) return kPass;', 'if (!far || !walker) return kPass;', 'auto: an unreadable goal opens a trip'],
  ['if (dx * dx + dz * dz <= LongRouteCore.kReachedM * LongRouteCore.kReachedM) return kSame;', '', 'auto: the same request restarts the trip'],
  ['if (hasTrip)', 'if (true)', 'auto: trip fields read without a trip'],
];
const src = readFileSync(core, 'utf8').replace(/\r\n/g, '\n');  // patterns use \n; the working copy may be CRLF
let caught = 0;
for (const [i, [from, to, what]] of mutants.entries()) {
  if (src.split(from).length !== 2) throw new Error(`mutant ${i} (${what}): pattern not found exactly once`);
  const f = join(out, `LongRouteCore.m${i}.cs`), e = join(out, `longroute-m${i}.exe`);
  writeFileSync(f, src.replace(from, to));
  build(e, f);
  let failed = false;
  try { execFileSync(e, [], { stdio: 'pipe' }); } catch { failed = true; }  // a mutant may also throw: that counts as caught
  if (failed) caught++; else console.log(`MUTANT SURVIVED ${i}: ${what}`);
}
console.log(`longroute mutations: ${caught}/${mutants.length} caught`);
if (caught !== mutants.length) process.exit(1);
