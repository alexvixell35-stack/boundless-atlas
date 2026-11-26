// Counts routing graph R references (docs/038 §7.2, s3 docs/99 §1.3) that cross a region seam: a waypoint in one
// region whose packed neighbour reference (chunk delta -3..+3) lands in another region. Read-only; game copies only.
//   node tools/rt-seams.ts <file.world> [--region-chunks 64] [--json]   region = 64 chunks of 32 m = 2048 m
//   node tools/rt-seams.ts --self-check                                  synthetic graph, no game data
// A rebase slide drops one column of regions; a crossing reference from the kept column into it is what the seam
// rewrite (docs/038 §7.2) must turn into a self-reference. Zero crossings means I-022-39 holds for that world.
import assert from 'node:assert/strict';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const rt = await import(pathToFileURL(join(S3M, 'tools', 'rtdata-decode.ts')).href);

type Wp = { type: number; refs: number[]; edgeByte: number[] };
type Graph = { w: number; h: number; chunks: Wp[][] };

// chunk index -> (x, z); docs/99 §1.2: the search uses c mod w / c div w
export function seams(d: Graph, rc = 64) {
  const out = { refs: 0, crossX: 0, crossZ: 0, crossBoth: 0, outOfMap: 0, intoEmpty: 0, maxDepth: 0, waypoints: new Set<string>(),
    byPair: new Map<string, number>(), perSeam: new Map<string, number>() };
  d.chunks.forEach((ch, c) => ch.forEach((wp, i) => wp.refs.forEach((ref, k) => {
    out.refs++;
    const t = rt.decodeRef(ref, c, d.w), cx = c % d.w, cz = Math.floor(c / d.w), tx = cx + t.dx, tz = cz + t.dz;
    if (tx < 0 || tz < 0 || tx >= d.w || tz >= d.h) { out.outOfMap++; return; } // would alias a wrong chunk in the game
    const ax = Math.floor(cx / rc) !== Math.floor(tx / rc), az = Math.floor(cz / rc) !== Math.floor(tz / rc);
    if (!ax && !az) return;
    if (ax && az) out.crossBoth++; else if (ax) out.crossX++; else out.crossZ++;
    const q = d.chunks[tz * d.w + tx]?.[t.wp];
    if (!q) out.intoEmpty++;
    out.waypoints.add(`${c}:${i}`);
    // how far the source sits from the seam it crosses, in chunks (1 = border chunk)
    const depth = Math.max(ax ? (t.dx > 0 ? rc - (cx % rc) : (cx % rc) + 1) : 0, az ? (t.dz > 0 ? rc - (cz % rc) : (cz % rc) + 1) : 0);
    out.maxDepth = Math.max(out.maxDepth, depth);
    const pk = `${wp.edgeByte[k]}:${wp.type.toString(16)}-${q ? q.type.toString(16) : '?'}`;
    out.byPair.set(pk, (out.byPair.get(pk) ?? 0) + 1);
    const sk = ax ? `x=${Math.max(Math.floor(cx / rc), Math.floor(tx / rc)) * rc}` : `z=${Math.max(Math.floor(cz / rc), Math.floor(tz / rc)) * rc}`;
    out.perSeam.set(sk, (out.perSeam.get(sk) ?? 0) + 1);
  })));
  return { ...out, waypoints: out.waypoints.size, byPair: Object.fromEntries(out.byPair), perSeam: Object.fromEntries(out.perSeam) };
}

function selfCheck() {
  // 4 x 1 chunks, regions of 2 chunks: seam between chunk 1 and chunk 2
  const ref = (wp: number, dx: number, dz: number) => wp | ((dx + 3) << 10) | ((dz + 3) << 13);
  const g: Graph = { w: 4, h: 1, chunks: [
    [{ type: 0x10, refs: [ref(0, 1, 0)], edgeByte: [7] }],
    [{ type: 0x10, refs: [ref(0, -1, 0), ref(0, 1, 0), ref(0, 3, 0)], edgeByte: [7, 7, 7] }], // the last one leaves the map
    [{ type: 0x10, refs: [ref(0, -1, 0), ref(5, 1, 0)], edgeByte: [7, 7] }],                 // wp 5 does not exist
    [{ type: 0x0d, refs: [], edgeByte: [] }],
  ] };
  const s = seams(g, 2);
  assert.equal(s.refs, 6); assert.equal(s.crossX, 2); assert.equal(s.crossZ, 0); assert.equal(s.outOfMap, 1);
  assert.equal(s.intoEmpty, 0); assert.equal(s.waypoints, 2); assert.equal(s.maxDepth, 1); assert.deepEqual(s.perSeam, { 'x=2': 2 });
  assert.equal(seams(g, 4).crossX, 0);
  console.log('rt-seams self-check OK');
}

const args = process.argv.slice(2);
if (args[0] === '--self-check' || !args.length) selfCheck();
else {
  const i = args.indexOf('--region-chunks'), rc = i >= 0 ? Number(args[i + 1]) : 64;
  const d = rt.parse(rt.loadFromPackage(args[0]));
  const s = seams(d, rc);
  if (args.includes('--json')) console.log(JSON.stringify({ file: args[0], w: d.w, h: d.h, version: d.version, regionChunks: rc, ...s }));
  else console.log(`${args[0]}: R v${d.version} ${d.w}x${d.h} chunks, region ${rc} chunks; refs ${s.refs}, cross x ${s.crossX}, z ${s.crossZ}, both ${s.crossBoth}, ` +
    `source waypoints ${s.waypoints}, max depth ${s.maxDepth} chunks, out of map ${s.outOfMap}, into missing ${s.intoEmpty}\n  per seam ${JSON.stringify(s.perSeam)}\n  edge:types ${JSON.stringify(s.byPair)}`);
}
