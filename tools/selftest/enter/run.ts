// Mutation runs of the entered-lots core (native/atlas/entercore.h, docs/036 §13, G-695): the self-check
// native/atlas/test-enter must pass on the core as it is and fail on every mutant (a mutant that survives fails the run).
//   node tools/selftest/enter/run.ts
// Windows-only by nature: it builds with the x86 C++ tools, as native\atlas\test-enter\build.cmd does.
import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..', '..');
const dir = join(ROOT, 'native', 'atlas'), build = join(dir, 'test-enter', 'build.cmd');
const run = (core?: string, quiet = false) => execFileSync('cmd.exe', ['/c', build], { stdio: quiet ? 'pipe' : 'inherit', env: { ...process.env, ENTER_CORE: core ?? '' } });

// [from, to, what]; each `from` must occur exactly once in the core (line ends as \n)
const mutants: [string, string, string][] = [
  ['d[0] = rx * regionM + shift[0];', 'd[0] = rx * regionM - shift[0];', 'shift: the window shift subtracted on x'],
  ['d[1] = rz * regionM + shift[1];', 'd[1] = rx * regionM + shift[1];', 'shift: z takes the x region'],
  ['rec[0] = -rx * regionM;', 'rec[0] = rx * regionM;', 'page record: sign'],
  ['? q - 1 : q;', '? q : q;', 'floor division rounds toward zero'],
  ['x1 = EnFloorDiv(-shift[0] + windowM - 1, regionM);', 'x1 = EnFloorDiv(-shift[0] + windowM, regionM);', 'regions: a region the window only touches is listed'],
  ['if (x < 0 || z < 0) continue;', '', 'regions: below the set origin listed'],
  ['if (!x && !z) continue;', '', 'regions: the loaded world listed'],
  ['if (n < cap) { out[n].rx = x; out[n].rz = z; }', '{ out[n].rx = x; out[n].rz = z; }', 'regions: writes past the cap'],
  ['if (c > 512) return -2;', '', 'record: any string length'],
  ['at += 4 + (size_t)c * 2;', 'at += 4 + (size_t)c;', 'record: strings counted in bytes'],
  ['if (at + 24 > n) return -1;', '', 'record: read past the end'],
  ['o->sz < 1 || o->sz > 64', 'o->sz < 1', 'record: size z over 64'],
  ['return v == v && fabsf(v) < 1.0e9f;', 'return v == v;', 'record: infinity taken'],
  ['return o->ver == 0x45 ? 0 : -4;', 'return o->ver <= 0x45 ? 0 : -4;', 'record: old versions get a shell'],
  ['z = Z - u * s + v * c;', 'z = Z + u * s + v * c;', 'box: rotation sense'],
  ['Z = l->z + (float)d[1];', 'Z = l->z + (float)d[0];', 'box: z shifted by x'],
  ['if (a->live) return kEnLive;', '', 'why: a live lot made again'],
  ['if (box[0] < 0.0f || box[2] < 0.0f) return kEnOutside;', 'if (box[0] < 0.0f) return kEnOutside;', 'why: a lot over the low z edge'],
  ['if (box[1] > (float)windowM || box[3] > (float)windowM) return kEnOutside;', 'if (box[1] > (float)windowM) return kEnOutside;', 'why: a lot over the high z edge'],
  ['if (a->hasRouting && !a->takeRouting) return kEnRouting;', '', 'why: lot routing of another frame taken'],
  ['if (!a->listed) return kEnUnlisted;', '', 'why: an unlisted lot made'],
  ['if (a->hasPoints) return kEnPoints;', '', 'why: a point list of another frame taken'],
  ['if (a->made >= a->cap) return kEnCap;', 'if (a->made > a->cap) return kEnCap;', 'why: one shell over the cap'],
  ['f[0] == kEnLotRecord && f[1] == 0 &&', 'f[0] == kEnLotRecord &&', 'index: a record of another group'],
  ['(en_u64)off + fsz <= fileSize) {', '(en_u64)off <= fileSize) {', 'index: a record that ends past the file'],
  ['fsz = q[1] & 0x7FFFFFFF,', 'fsz = q[1],', 'index: the size keeps its top bit'],
  ['if (out[i].id == id) out[i].routing = true;', 'if (out[i].id != id) out[i].routing = true;', 'index: routing marks the other lots'],
  ['f[0] == kEnLotPoints && msz > 8)', 'f[0] == kEnLotPoints)', 'index: an empty point list marks its lot'],
  ['if (out[i].id == id) out[i].points = true;', 'if (out[i].id != id) out[i].points = true;', 'index: points mark the other lots'],
];

run();
const src = readFileSync(join(dir, 'entercore.h'), 'utf8').replace(/\r\n/g, '\n');   // the working copy may be CRLF
const out = join(dir, 'test-enter', 'out');
let caught = 0;
for (const [i, [from, to, what]] of mutants.entries()) {
  if (src.split(from).length !== 2) throw new Error(`mutant ${i} (${what}): pattern not found exactly once in entercore.h`);
  const m = join(out, `m${i}`);
  mkdirSync(m, { recursive: true });
  writeFileSync(join(m, 'entercore.h'), src.replace(from, () => to));
  let failed = false;   // caught = the self-check failed, or the mutant does not build under /W4 /WX; any other failure is the runner's
  try { run(m, true); } catch (e) {
    const o = String((e as { stdout?: Buffer }).stdout ?? '');
    if (!/^FAIL |error C\d+/m.test(o)) throw new Error(`mutant ${i} (${what}): the build or run failed for another reason: ${o}`);
    failed = true;
  }
  if (failed) caught++; else console.log(`MUTANT SURVIVED ${i}: ${what}`);
}
run();   // leave out\enter.exe as the build of the real core
console.log(`enter mutations: ${caught}/${mutants.length} caught`);
if (caught !== mutants.length) process.exit(1);
