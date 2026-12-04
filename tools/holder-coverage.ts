// Position-holder coverage of an s3 game queue (docs/070): for every job that runs a slide ([Rebase] Enable=1 in its
// extraAsi ini) or paging (a [PagedLots] switch on), every in-scope holder kind of docs/data/holder-kinds.json needs
//   1. its proof line in the pinned build: the literal in <build>/log-formats.json when that file exists, else in the
//      binary (native: atlas.asi bytes; script: the mod set's .package, UTF-16 or UTF-8), and
//   2. the queue to require it: a job logRequire / extraAsi.logRequire regex that matches the kind's sample line,
//   or an explicit waiver with a reason: holderWaive { "<id>": "<reason>" } on the job or the queue.
// Gap rows have no proof line: they FAIL until waived. Rows with onlyIfSave apply only to jobs that save.
//   node tools/holder-coverage.ts <queue.json> [--build <dir with atlas.asi>] [--json]   exit 1 on any FAIL
//   node tools/holder-coverage.ts --self-check
// The build dir defaults to the folder of each job's extraAsi.asi (resolved from the queue's repo root).
import { existsSync, mkdtempSync, readFileSync, readdirSync, writeFileSync, mkdirSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { tmpdir } from 'node:os';
import { fileURLToPath } from 'node:url';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
type Kind = { id: string; kind: string; half?: string; literal?: string; sample?: string; regex?: string; status: string; runs: string[]; gap?: string; onlyIfSave?: boolean; reason?: string };
type Row = { job: string; id: string; result: 'OK' | 'WAIVED' | 'FAIL'; why: string };

export function loadKinds(file = join(ROOT, 'docs', 'data', 'holder-kinds.json')): Kind[] {
  return JSON.parse(readFileSync(file, 'utf8')).kinds;
}

function on(v: unknown) { return v === 1 || v === '1' || v === true; }
export function jobRuns(job: any): string[] {
  const ini = job?.extraAsi?.ini ?? {};
  const r: string[] = [];
  if (on(ini['Rebase.Enable'])) r.push('slide');
  if (on(ini['Rebase.Enable']) && on(ini['Rebase.RdLazy'])) r.push('lazy');   // RdLazy rows apply only to jobs that turn it on (docs/022 §8.8.49)
  if (Object.keys(ini).some((k) => k.startsWith('PagedLots.') && on(ini[k]))) r.push('paging');
  return r;
}
function jobSaves(job: any) { return /save/i.test(JSON.stringify(job?.run ?? {})); }

function allStrings(v: unknown, out: string[] = []): string[] {
  if (typeof v === 'string') out.push(v);
  else if (Array.isArray(v)) v.forEach((x) => allStrings(x, out));
  else if (v && typeof v === 'object') Object.values(v).forEach((x) => allStrings(x, out));
  return out;
}

export type Build = { formats?: string[]; asi?: Buffer; pkgs: Buffer[]; where: string };
export function loadBuild(dir: string, modSetDir?: string): Build {
  const lf = join(dir, 'log-formats.json');
  const pkgs: Buffer[] = [];
  for (const d of [dir, modSetDir]) if (d && existsSync(d)) for (const f of readdirSync(d)) if (f.endsWith('.package')) pkgs.push(readFileSync(join(d, f)));
  const b: Build = { pkgs, where: dir };
  if (existsSync(lf)) b.formats = allStrings(JSON.parse(readFileSync(lf, 'utf8')));
  if (existsSync(join(dir, 'atlas.asi'))) b.asi = readFileSync(join(dir, 'atlas.asi'));
  return b;
}
export function inBuild(k: Kind, b: Build): boolean {
  const lit = k.literal!;
  if (b.formats) return b.formats.some((s) => s.includes(lit));
  if (k.half === 'script') return b.pkgs.some((p) => p.includes(Buffer.from(lit, 'utf16le')) || p.includes(Buffer.from(lit, 'utf8')));
  return !!b.asi && b.asi.includes(Buffer.from(lit, 'latin1'));
}

function requires(job: any, sample: string): boolean {
  const keys = [...Object.keys(job?.logRequire ?? {}), ...Object.keys(job?.extraAsi?.logRequire ?? {})];
  return keys.some((k) => { try { return new RegExp(k).test(sample); } catch { return false; } });
}

export function check(queue: any, kinds: Kind[], buildFor: (job: any) => Build | null): Row[] {
  const rows: Row[] = [];
  for (const job of queue.jobs ?? []) {
    const runs = jobRuns(job);
    if (!runs.length) continue;
    const id = job.id ?? '?';
    const b = buildFor(job);
    for (const k of kinds) {
      if (k.status === 'not-in-scope' || !k.runs.some((r) => runs.includes(r))) continue;
      if (k.onlyIfSave && !jobSaves(job)) continue;
      const waive = job.holderWaive?.[k.id] ?? queue.holderWaive?.[k.id];
      if (typeof waive === 'string' && waive.trim()) { rows.push({ job: id, id: k.id, result: 'WAIVED', why: waive }); continue; }
      if (k.status === 'gap') { rows.push({ job: id, id: k.id, result: 'FAIL', why: `gap ${k.gap}: no proof line; waive with a reason` }); continue; }
      if (!b) { rows.push({ job: id, id: k.id, result: 'FAIL', why: 'no pinned build found' }); continue; }
      if (!inBuild(k, b)) { rows.push({ job: id, id: k.id, result: 'FAIL', why: `proof line not in the build (${k.half}): "${k.literal}"` }); continue; }
      if (!requires(job, k.sample!)) { rows.push({ job: id, id: k.id, result: 'FAIL', why: `queue does not require it: ${k.regex}` }); continue; }
      rows.push({ job: id, id: k.id, result: 'OK', why: '' });
    }
  }
  return rows;
}

// queue root: <root>/tools/harness/queues/<q>.json
function queueRoot(q: string) { return resolve(dirname(q), '..', '..', '..'); }

function main(argv: string[]) {
  if (argv.includes('--self-check')) return selfCheck();
  const q = argv.find((a) => !a.startsWith('--'));
  if (!q) { console.error('usage: node tools/holder-coverage.ts <queue.json> [--build <dir>] [--json] | --self-check'); return 2; }
  const bi = argv.indexOf('--build'); const buildArg = bi >= 0 ? argv[bi + 1] : undefined;
  const queue = JSON.parse(readFileSync(q, 'utf8')); const root = queueRoot(resolve(q));
  const cache = new Map<string, Build>();
  const rows = check(queue, loadKinds(), (job) => {
    const asi = job?.extraAsi?.asi; const dir = buildArg ?? (asi ? dirname(resolve(root, asi)) : null);
    if (!dir || !existsSync(dir)) return null;
    const ms = job?.modSet ? resolve(root, job.modSet) : undefined; const key = dir + '|' + ms;
    if (!cache.has(key)) cache.set(key, loadBuild(dir, ms));
    return cache.get(key)!;
  });
  if (argv.includes('--json')) console.log(JSON.stringify(rows, null, 1));
  else {
    for (const r of rows.filter((x) => x.result !== 'OK')) console.log(`${r.result} ${r.job} ${r.id}: ${r.why}`);
    const n = (s: string) => rows.filter((r) => r.result === s).length;
    console.log(`holder coverage: ${n('OK')} OK, ${n('WAIVED')} waived, ${n('FAIL')} FAIL over ${new Set(rows.map((r) => r.job)).size} slide/paging jobs`);
  }
  return rows.some((r) => r.result === 'FAIL') ? 1 : 0;
}

function selfCheck() {
  let checks = 0, fails = 0;
  const ok = (c: boolean, what: string) => { checks++; if (!c) { fails++; console.log('FAIL ' + what); } };
  const kinds = loadKinds();
  const ids = new Set<string>();
  for (const k of kinds) {
    ok(!ids.has(k.id), `unique id ${k.id}`); ids.add(k.id);
    ok(['covered', 'gap', 'not-in-scope'].includes(k.status), `${k.id}: status`);
    if (k.status === 'covered') {
      ok(!!k.literal && !!k.sample && !!k.regex, `${k.id}: literal, sample, regex`);
      ok(new RegExp(k.regex!).test(k.sample!), `${k.id}: regex matches its sample`);
      const lit = k.literal!.split(/%[-0-9.]*(?:I64|l)?[sdxXgfu]/)[0];
      ok(k.sample!.includes(lit), `${k.id}: the literal's fixed head is in the sample`);
    }
    if (k.status === 'gap') ok(/^G-\d+$/.test(k.gap ?? ''), `${k.id}: gap id`);
    if (k.status === 'not-in-scope') ok(!!k.reason, `${k.id}: reason`);
  }
  // every covered literal is in the Atlas sources as written (native/atlas, mods/atlas/src)
  const src: string[] = [];
  for (const d of [join(ROOT, 'native', 'atlas'), join(ROOT, 'mods', 'atlas', 'src')]) if (existsSync(d))
    for (const f of readdirSync(d)) if (/\.(cpp|inl|h|cs)$/.test(f)) src.push(readFileSync(join(d, f), 'utf8'));
  const all = src.join('\n');
  if (src.length) for (const k of kinds) if (k.literal) ok(all.includes(k.literal), `${k.id}: literal in the sources: ${k.literal}`);
  // synthetic build and queue
  const tmp = mkdtempSync(join(tmpdir(), 'holdcov-')); const b = join(tmp, 'b'); mkdirSync(b);
  const cov = kinds.filter((k) => k.status === 'covered');
  writeFileSync(join(b, 'atlas.asi'), Buffer.from(cov.filter((k) => k.half !== 'script').map((k) => k.literal).join('\0'), 'latin1'));
  writeFileSync(join(b, 'atlas.package'), Buffer.from(cov.filter((k) => k.half === 'script').map((k) => k.literal).join('\0'), 'utf16le'));
  const req: Record<string, number> = {}; cov.forEach((k) => { req[k.regex!] = 1; });
  const waiveAll: Record<string, string> = {}; kinds.filter((k) => k.status === 'gap').forEach((k) => { waiveAll[k.id] = 'self-check'; });
  const job = { id: 'j', run: { repro: 'x' }, extraAsi: { ini: { 'Rebase.Enable': 1 }, logRequire: req }, holderWaive: waiveAll };
  const build = loadBuild(b);
  let rows = check({ jobs: [job] }, kinds, () => build);
  ok(rows.length > 0 && rows.every((r) => r.result !== 'FAIL'), 'full queue + full build: no FAIL');
  ok(!rows.some((r) => r.id.startsWith('rd-lazy')), 'RdLazy rows skipped for a job without RdLazy=1');
  rows = check({ jobs: [{ ...job, extraAsi: { ...job.extraAsi, ini: { 'Rebase.Enable': 1, 'Rebase.RdLazy': 1 } } }] }, kinds, () => build);
  ok(rows.some((r) => r.id === 'rd-lazy-task-gate' && r.result === 'OK') && rows.some((r) => r.id === 'rd-lazy-gate-script' && r.result === 'OK'), 'RdLazy job: both gate rows OK with the lines required');
  ok(!rows.some((r) => r.id === 'sidecar'), 'onlyIfSave rows skipped for a job without a save');
  // any open slide gap row; once every slide gap is closed, a synthetic one keeps the waiver rule tested
  const open = kinds.find((k) => k.status === 'gap' && k.runs?.includes('slide') && !k.onlyIfSave);
  const gk = open ? kinds : [...kinds, { id: 'selftest-gap', kind: 'self-check gap', half: 'script', status: 'gap', gap: 'G-0', runs: ['slide'] } as (typeof kinds)[number]];
  const gap = open?.id ?? 'selftest-gap';
  rows = check({ jobs: [{ ...job, holderWaive: {} }] }, gk, () => build);
  ok(rows.some((r) => r.result === 'FAIL' && r.id === gap), 'gap without a waiver FAILs');
  rows = check({ jobs: [{ ...job, holderWaive: { ...waiveAll, [gap]: '  ' } }] }, gk, () => build);
  ok(rows.some((r) => r.result === 'FAIL' && r.id === gap), 'blank waiver reason does not count');
  const { [cov[0].regex!]: _drop, ...less } = req;
  rows = check({ jobs: [{ ...job, extraAsi: { ...job.extraAsi, logRequire: less } }] }, kinds, () => build);
  ok(rows.some((r) => r.result === 'FAIL' && /does not require/.test(r.why)), 'a dropped requirement FAILs');
  const noStatics = { ...build, pkgs: [] };
  rows = check({ jobs: [job] }, kinds, () => noStatics);
  ok(rows.some((r) => r.id === 'script-statics' && /not in the build/.test(r.why)), 'a script literal missing from the package FAILs');
  writeFileSync(join(b, 'log-formats.json'), JSON.stringify({ formats: [{ fmt: 'nothing here' }] }));
  rows = check({ jobs: [job] }, kinds, () => loadBuild(b));
  ok(rows.some((r) => r.id === 'obj-transform' && /not in the build/.test(r.why)), 'log-formats.json wins over the binary');
  rows = check({ jobs: [{ id: 'nr', extraAsi: { ini: { 'Rebase.Enable': 0 } } }] }, kinds, () => build);
  ok(rows.length === 0, 'a job without slides or paging is not checked');
  console.log(`holder-coverage self-check: ${fails ? 'FAIL' : 'PASS'} (${checks} checks, ${fails} failed)`);
  return fails ? 1 : 0;
}

process.exitCode = main(process.argv.slice(2));
