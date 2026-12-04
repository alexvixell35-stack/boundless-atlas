// Road geometry CAW accepts (docs/032 §2.1): the pieces the host's road op lays, CAW's own refusal test for one piece, and a
// fairing pass that makes a path pass it. Pure; used by tools/seam-roads.ts (planner) and tools/caw/caw-run.ts (job check).
//   node tools/caw/road-geom.ts --self-check
// CAW refuses a piece (WorldTerrain.CreateRoadSpline returns null) when the spline's own surface quads overlap each other:
// Sims3Common.dll CreateRoadSpline 0x10146BB0 builds the spline, then calls its vtable +0x5C (0x1013E810), which tests every
// pair of the spline's quads (list +0x194, 64 bytes each, built by 0x1013F120 from the centre samples at +0x184, half width
// 6.0 m for a road [0x10BB838C], 1.0 m for a footpath [0x10BB8390]), each pulled 0.05 m in along its edges [verified,
// disassembly of the CAW 1.0.5004 copy]. So a piece whose curve turns tighter than its half width (the inner edge folds)
// or doubles back is refused. The knots are read as a cubic Bezier (start, two handles, end) [inferred: matches the one
// refused piece of slide-4096-roads-20261204-101917 (min radius 4.0 m, refused) and its four accepted pieces (74 m and up)].
import assert from 'node:assert/strict';

export type V2 = [number, number];
export const HALF = { road: 6, footpath: 1 } as const;
// A junction's four ports (docs/032 §1.2): HALF m from its centre (6 m road, 1 m footpath), at the junction's rotation rot
// (radians; heading (sin rot, cos rot) in x, z) + 90, 0, -90, 180 degrees for slots 0..3; a port's normal points outward and
// a snapped road leaves along it [verified, counted: 633 road and 148 footpath junction links of the CAW-saved
// slide-4096-roads-20261204-103803 world end 6.00 / 1.00 m out at those angles, +-0.1 degree]. CAW snaps a road end to an
// empty port within SNAP_M of it (Sims3Common.dll 0x10142170, under WorldTerrainWrap_CanSnapRoadObjectToAnyEmptyPort
// 0x10996240, passes 1.0 as the search radius for every road kind) [verified, disassembly]; a road ended at the centre is
// 6 m from every port and never snaps (the AtlasSlide4096 gate, 2026-12-04).
export const SNAP_M = 1;
export const portsOf = (x: number, z: number, rot: number, footpath = false): { p: V2; n: V2 }[] => [Math.PI / 2, 0, -Math.PI / 2, Math.PI].map(t => {
  const n: V2 = [Math.sin(rot + t), Math.cos(rot + t)], r = footpath ? HALF.footpath : HALF.road;
  return { p: [x + r * n[0], z + r * n[1]], n };
});
// Point spacing of a laid road. The host puts a piece's handles at 40 % of the previous piece and 60 % of this one, so a
// bend is spread over about 0.4 x STEP: 4 m points made 5.8 m kinks out of 20-degree turns (CAW refuses under 6 m).
export const STEP = 12;
const MARGIN = 1.1; // our samples are not CAW's; test 10 % wider than CAW does
const lerp = (a: V2, b: V2, t: number): V2 => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t];
const dist = (a: V2, b: V2) => Math.hypot(b[0] - a[0], b[1] - a[1]);

// The pieces AtlasCawHost.cs Road() makes from a path: legs longer than seg split evenly; piece 1 = start, 40 %, 60 %, end;
// a later piece starts at the previous end with the previous 60 % knot mirrored (the New Road tool's rule). Keep in step with it.
export function hostPieces(path: V2[], seg = 32): V2[][] {
  const p2: V2[] = [path[0]];
  for (let i = 1; i < path.length; i++) {
    const n = Math.max(1, Math.ceil(dist(path[i - 1], path[i]) / seg));
    for (let k = 1; k <= n; k++) p2.push(lerp(path[i - 1], path[i], k / n));
  }
  const out: V2[][] = [];
  for (let i = 1; i < p2.length; i++) {
    const prev = out[out.length - 1], k0 = prev ? prev[3] : p2[0], k1: V2 = prev ? [2 * k0[0] - prev[2][0], 2 * k0[1] - prev[2][1]] : lerp(k0, p2[i], 0.4);
    out.push([k0, k1, lerp(k0, p2[i], 0.6), p2[i]]);
  }
  return out;
}

export const bez = (K: V2[], t: number): V2 => { const u = 1 - t; return [0, 1].map(c => u * u * u * K[0][c] + 3 * u * u * t * K[1][c] + 3 * u * t * t * K[2][c] + t * t * t * K[3][c]) as V2; };
const bezD = (K: V2[], t: number): V2 => { const u = 1 - t; return [0, 1].map(c => 3 * u * u * (K[1][c] - K[0][c]) + 6 * u * t * (K[2][c] - K[1][c]) + 3 * t * t * (K[3][c] - K[2][c])) as V2; };

// CAW's test, our way: quads every <= 1 m along the piece at half width x MARGIN, pulled 0.05 m in, any two overlapping = refused.
export function folds(K: V2[], half: number): boolean {
  const n = Math.max(8, Math.ceil((dist(K[0], K[1]) + dist(K[1], K[2]) + dist(K[2], K[3])) / 1)), h = half * MARGIN, L: V2[] = [], R: V2[] = [];
  for (let s = 0; s <= n; s++) {
    const p = bez(K, s / n); let d = bezD(K, s / n), l = Math.hypot(d[0], d[1]);
    if (l < 1e-6) { d = [K[3][0] - K[0][0], K[3][1] - K[0][1]]; l = Math.hypot(d[0], d[1]) || 1; }
    L.push([p[0] - h * d[1] / l, p[1] + h * d[0] / l]); R.push([p[0] + h * d[1] / l, p[1] - h * d[0] / l]);
  }
  const Q: V2[][] = [];
  for (let s = 0; s < n; s++) {
    const q: V2[] = [L[s], R[s], R[s + 1], L[s + 1]], c: V2 = [(q[0][0] + q[1][0] + q[2][0] + q[3][0]) / 4, (q[0][1] + q[1][1] + q[2][1] + q[3][1]) / 4];
    Q.push(q.map(p => { const m = dist(p, c) || 1; return lerp(p, c, 0.05 / m); }));
  }
  const cr = (o: V2, a: V2, b: V2) => (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
  const cross = (a: V2, b: V2, c: V2, d: V2) => cr(a, b, c) * cr(a, b, d) < 0 && cr(c, d, a) * cr(c, d, b) < 0;
  const inside = (p: V2, q: V2[]) => { let w = false; for (let i = 0, j = 3; i < 4; j = i++) if ((q[i][1] > p[1]) !== (q[j][1] > p[1]) && p[0] < (q[j][0] - q[i][0]) * (p[1] - q[i][1]) / (q[j][1] - q[i][1]) + q[i][0]) w = !w; return w; };
  for (let i = 0; i < Q.length; i++) for (let j = i + 1; j < Q.length; j++) {
    const a = Q[i], b = Q[j];
    for (let x = 0; x < 4; x++) for (let y = 0; y < 4; y++) if (cross(a[x], a[(x + 1) % 4], b[y], b[(y + 1) % 4])) return true;
    if (inside(b[0], a) || inside(a[0], b)) return true;
  }
  return false;
}

// First host piece (1-based, as the host log counts) CAW would refuse, or 0.
export function firstFold(path: V2[], half: number, seg = 32): number {
  const P = hostPieces(path, seg);
  for (let i = 0; i < P.length; i++) if (folds(P[i], half)) return i + 1;
  return 0;
}

// Points every `step` metres along a polyline, both ends kept; a last leg under half a step is merged into the one before.
export function resample(p: V2[], step = 4): V2[] {
  const out: V2[] = [p[0]]; let carry = 0;
  for (let k = 1; k < p.length; k++) {
    const l = dist(p[k - 1], p[k]); let u = step - carry;
    while (u <= l) { out.push(lerp(p[k - 1], p[k], u / l)); u += step; }
    carry = l - (u - step);
  }
  const end = p[p.length - 1];
  if (out.length > 1 && dist(out[out.length - 1], end) < step / 2) out.pop();
  if (dist(out[out.length - 1], end) > 1e-6) out.push(end);
  return out;
}

// A path every piece of which CAW accepts: resampled every STEP m, then the points around the first refused piece smoothed
// ((prev + 2 p + next) / 4, both ends fixed), window growing while the same piece stays refused, until none is. A tight
// bend becomes a wider one and a hairpin is cut back. Each point stays a mean of its neighbours, so a path on one side of a
// line (a seam gate) stays on that side. Throws when 400 rounds do not do it.
export function fair(path: V2[], half: number, step = STEP): { pts: V2[]; rounds: number } {
  let p = resample(path, step), last = -1, w = 1;
  for (let r = 0; r < 400; r++) {
    const bad = firstFold(p, half);
    if (!bad) return { pts: p, rounds: r };
    w = bad === last ? Math.min(w + 1, 40) : 1; last = bad;
    const at = bad - 1, lo = Math.max(1, at - w), hi = Math.min(p.length - 2, at + w), q = p.slice();
    for (let k = lo; k <= hi; k++) q[k] = [(p[k - 1][0] + 2 * p[k][0] + p[k + 1][0]) / 4, (p[k - 1][1] + 2 * p[k][1] + p[k + 1][1]) / 4];
    p = resample(q, step);
  }
  throw new Error(`road from ${path[0].map(v => v.toFixed(1))} to ${path[path.length - 1].map(v => v.toFixed(1))}: piece ${firstFold(p, half)} still refused after 400 fairing rounds`);
}

// A source piece (start, handle, handle, end) CAW refuses as it stands (EA's worlds and CAW's own end snap leave handles
// that overshoot): handles turned onto the chord when they point back, and cut to a third of the chord.
export function tame(K: V2[], half: number): V2[] {
  if (!folds(K, half)) return K;
  const ch = dist(K[0], K[3]), u: V2 = ch > 1e-6 ? [(K[3][0] - K[0][0]) / ch, (K[3][1] - K[0][1]) / ch] : [1, 0];
  const handle = (o: V2, h: V2, sgn: number): V2 => {
    let d: V2 = [h[0] - o[0], h[1] - o[1]], l = Math.hypot(d[0], d[1]);
    if (l < 1e-6 || (d[0] * u[0] + d[1] * u[1]) * sgn <= 0) { d = [u[0] * sgn, u[1] * sgn]; l = 1; }
    const m = Math.min(l, ch / 3); return [o[0] + d[0] / l * m, o[1] + d[1] / l * m];
  };
  return [K[0], handle(K[0], K[1], 1), handle(K[3], K[2], -1), K[3]];
}

// A chain of source pieces (knots in laying order) as points along the curve, about every metre.
export function curvePts(pieces: V2[][], half: number): V2[] {
  const out: V2[] = [];
  for (const K0 of pieces) {
    const K = tame(K0, half), n = Math.max(2, Math.ceil(dist(K[0], K[1]) + dist(K[1], K[2]) + dist(K[2], K[3])));
    for (let s = out.length ? 1 : 0; s <= n; s++) out.push(bez(K, s / n));
  }
  return out;
}

// Every road step of a CAW job the host would lay to the end: "run r step s (road): piece i refused ..." per failing step.
export function roadProblems(runs: { steps: Record<string, unknown>[] }[]): string[] {
  const e: string[] = [];
  runs.forEach((run, ri) => (run.steps ?? []).forEach((s, si) => {
    if (s.op !== 'road' || typeof s.path !== 'string') return;
    const p = s.path.split(';').map(q => q.split(',').map(Number) as V2);
    if (p.some(q => q.length !== 2 || q.some(v => !Number.isFinite(v)))) return; // the path format check reports it
    const bad = firstFold(p, s.sidewalk === '1' ? HALF.footpath : HALF.road, Number(s.seg ?? 32));
    if (bad) e.push(`run ${ri + 1} step ${si + 1} (road): piece ${bad} would be refused by CAW (its surface overlaps itself; tools/caw/road-geom.ts)`);
  }));
  return e;
}

export function selfCheck() {
  // the refused piece and an accepted one of slide-4096-roads-20261204-101917 (step 337), as the host built them
  const path: V2[] = [[3272.88, 1696.08], [3261.74, 1703.88], [3255.79, 1708.16], [3244.65, 1715.96], [3236.87, 1721.40], [3232.59, 1735.36], [3238.91, 1744.39]];
  assert.equal(firstFold(path, HALF.road), 5, 'the piece CAW refused (piece 5) is the first one flagged');
  assert.equal(firstFold(path.slice(0, 5), HALF.road), 0, 'pieces 1-4 were accepted');
  assert.ok(!folds([[0, 0], [10, 0], [20, 0], [30, 0]], HALF.road) && folds([[0, 0], [1, 0], [-7, 0], [8, 0]], HALF.footpath), 'straight piece / doubling back');
  assert.ok(!folds(tame([[0, 0], [1, 0], [-7, 0], [8, 0]], HALF.road), HALF.road), 'tame un-doubles a snapped piece');
  // a hairpin (north 60 m, back south 60 m, 10 m apart) and a right angle: faired, ends kept, every piece accepted
  const hair: V2[] = [[0, 0], [0, 60], [10, 60], [10, 0]], f = fair(hair, HALF.road);
  assert.equal(firstFold(hair, HALF.road) > 0, true, 'the raw hairpin is refused');
  assert.equal(firstFold(f.pts, HALF.road), 0);
  assert.deepEqual([f.pts[0], f.pts[f.pts.length - 1]], [hair[0], hair[3]]);
  const corner = fair([[0, 0], [0, 40], [40, 40]], HALF.road);
  assert.equal(firstFold(corner.pts, HALF.road), 0);
  // one side of a line stays on that side (gate halves end on the seam x = 100)
  const side = fair([[0, 0], [90, 0], [60, 30], [100, 30]], HALF.road).pts;
  assert.ok(side.every(q => q[0] <= 100 + 1e-9), 'a faired gate half crossed its seam');
  assert.equal(resample([[0, 0], [9, 0]]).length, 3); // 0, 4, 9 (8 merged)
  assert.deepEqual(roadProblems([{ steps: [{ op: 'road', path: path.map(q => q.join(',')).join(';') }, { op: 'road', path: '0,0;0,40;40,40' }] }]).map(s => s.slice(0, 24)), ['run 1 step 1 (road): pie', 'run 1 step 2 (road): pie']);
  // ports: slot 1 ahead, slot 0 to the right (+x at rot 0), slot 3 behind; footpath ports 1 m out
  const P0 = portsOf(0, 0, 0).map(q => q.p.map(v => +v.toFixed(6) + 0));
  assert.deepEqual(P0, [[6, 0], [0, 6], [-6, 0], [0, -6]]);
  assert.deepEqual(portsOf(10, 10, Math.PI / 2, true)[1].p.map(v => +v.toFixed(6)), [11, 10]);
  console.log(`road-geom self-check: PASS (refused piece 5 found, hairpin faired in ${f.rounds} rounds, corner in ${corner.rounds})`);
}

if (import.meta.main && process.argv.includes('--self-check')) selfCheck();
