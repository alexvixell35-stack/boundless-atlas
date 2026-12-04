// docs/071 claim 1 against docs/070: every position-holder kind of docs/data/holder-kinds.json has one row in
// docs/data/tile-pageout-layers.json that says which page-out layer takes it (sims, lots, tile:<kind>), why none does,
// or that it is a gap. A holder kind added to docs/070 later fails here until it is classified.
//   node tools/tile-layers-check.ts              exit 1 on an unclassified, unknown or malformed row; gaps are listed
//   node tools/tile-layers-check.ts --strict     gaps fail too (the state layer 3 needs before its first actuator runs)
//   node tools/tile-layers-check.ts --self-check the rules on synthetic rows
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
type Row = { id: string; layers?: string[]; none?: string; gap?: string; proposed?: string };

// the layer 3 kind names, read from the core so the two cannot drift
export function coreKinds(src: string): string[] {
  const m = /kKindNames\s*=\s*\{([^}]*)\}/.exec(src);
  if (!m) throw new Error('kKindNames not found in TilePageCore.cs');
  return [...m[1].matchAll(/"([^"]+)"/g)].map((x) => x[1]);
}

export function check(holderIds: string[], rows: Row[], kinds: string[]): { errors: string[]; gaps: string[]; unused: string[] } {
  const errors: string[] = [], gaps: string[] = [], used = new Set<string>(), seen = new Set<string>();
  for (const r of rows) {
    if (seen.has(r.id)) errors.push(`${r.id}: listed twice`);
    seen.add(r.id);
    if (!holderIds.includes(r.id)) errors.push(`${r.id}: not a holder kind of docs/070`);
    const has = [r.layers?.length ? 1 : 0, r.none ? 1 : 0].reduce((a, b) => a + b, 0);
    if (has > 1) errors.push(`${r.id}: both layers and none`);
    if (has === 0 && !r.gap) errors.push(`${r.id}: no layer, no reason and no gap`);
    for (const l of r.layers ?? []) {
      if (l === 'sims' || l === 'lots') continue;
      if (!l.startsWith('tile:') || !kinds.includes(l.slice(5))) errors.push(`${r.id}: unknown layer '${l}'`);
      else used.add(l.slice(5));
    }
    if (r.gap) gaps.push(`${r.id}: ${r.gap}${r.proposed ? ` (proposed: ${r.proposed})` : ''}`);
  }
  for (const id of holderIds) if (!seen.has(id)) errors.push(`${id}: holder kind without a row`);
  return { errors, gaps, unused: kinds.filter((k) => !used.has(k)) };
}

function selfCheck(): void {
  const kinds = coreKinds('public static readonly string[] kKindNames = { "fog", "terrain" };');
  let n = 0, fail = 0;
  const chk = (c: boolean, what: string) => { n++; if (!c) { fail++; console.log('FAIL ' + what); } };
  chk(kinds.join() === 'fog,terrain', 'kind names parsed');
  const ok = check(['a', 'b', 'c'], [{ id: 'a', layers: ['sims', 'tile:fog'] }, { id: 'b', none: 'log only' }, { id: 'c', gap: 'world-level' }], kinds);
  chk(ok.errors.length === 0 && ok.gaps.length === 1 && ok.unused.join() === 'terrain', 'a clean table: no error, one gap, terrain unused');
  chk(check(['a', 'b'], [{ id: 'a', layers: ['lots'] }], kinds).errors.join().includes('b: holder kind without a row'), 'a new holder kind fails until classified');
  chk(check(['a'], [{ id: 'a', layers: ['lots'] }, { id: 'x', none: 'y' }], kinds).errors.join().includes('x: not a holder kind'), 'a stray row fails');
  chk(check(['a'], [{ id: 'a', layers: ['tile:roads'] }], kinds).errors.join().includes("unknown layer 'tile:roads'"), 'a layer 3 kind the core does not have fails');
  chk(check(['a'], [{ id: 'a', layers: ['street'] }], kinds).errors.length === 1, 'an unknown layer word fails');
  chk(check(['a'], [{ id: 'a' }], kinds).errors.join().includes('no layer, no reason and no gap'), 'an empty row fails');
  chk(check(['a'], [{ id: 'a', layers: ['lots'], none: 'x' }], kinds).errors.join().includes('both layers and none'), 'layers and none together fail');
  chk(check(['a'], [{ id: 'a', layers: ['lots'] }, { id: 'a', layers: ['lots'] }], kinds).errors.join().includes('listed twice'), 'a duplicate row fails');
  chk(check(['a'], [{ id: 'a', layers: ['lots'], gap: 'part' }], kinds).gaps.length === 1, 'a partly covered kind is still a gap');
  console.log(`tile-layers-check self-check: ${fail === 0 ? 'PASS' : 'FAIL'} (${n} checks, ${fail} failed)`);
  process.exit(fail === 0 ? 0 : 1);
}

if (process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1]) {
  if (process.argv.includes('--self-check')) selfCheck();
  const holders: { id: string }[] = JSON.parse(readFileSync(join(ROOT, 'docs', 'data', 'holder-kinds.json'), 'utf8')).kinds;
  const rows: Row[] = JSON.parse(readFileSync(join(ROOT, 'docs', 'data', 'tile-pageout-layers.json'), 'utf8')).rows;
  const r = check(holders.map((h) => h.id), rows, coreKinds(readFileSync(join(ROOT, 'mods', 'atlas', 'src', 'TilePageCore.cs'), 'utf8')));
  for (const e of r.errors) console.log('FAIL ' + e);
  for (const g of r.gaps) console.log('gap  ' + g);
  if (r.unused.length) console.log('layer 3 kinds no holder kind maps to: ' + r.unused.join(', '));
  const strict = process.argv.includes('--strict');
  const bad = r.errors.length + (strict ? r.gaps.length : 0);
  console.log(`tile-layers-check: ${bad === 0 ? 'PASS' : 'FAIL'} (${rows.length} rows, ${r.errors.length} errors, ${r.gaps.length} gaps${strict ? ', strict' : ''})`);
  process.exit(bad === 0 ? 0 : 1);
}
