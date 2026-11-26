// Far terrain stand-ins (docs/041 FT-1 + FT-2): bakes the terrain of a region the player is not in into one EA
// distant-terrain object (OBJD, OBJK with visibility 2, VPXY, MODL RCOL with one MLOD, diffuse + normal IMG) in a
// .package of its own. The game draws such an object with its DistantTerrain shader (docs/041 §1.1).
//
//   node tools/standin-bake.ts --self-check
//       synthetic round trips (always) + byte-exact round trips of EA's own distant-terrain model when the reference
//       copies exist (run extract-ref first; SKIP otherwise)
//   node tools/standin-bake.ts extract-ref [--game <Sims 3 folder>]
//       copies EA's MODL/VPXY 0x73E4AD and OBJK/OBJD 0x4C9 into <S3M>/game-copy/atlas-data/standin-ref/ (git-ignored;
//       never commit them: EA content)
//   node tools/standin-bake.ts bake <region>.world --out <file>.package --name <id> [--live-edge=-x|+x|-z|+z]
//       [--mirror-x] [--grid 32] [--strip 4] [--skirt 30] [--drop 0.3] [--tex 256] [--game <Sims 3 folder>]
//       FT-2 mesh from the region's height map: --grid m between rows, a --strip m row along the edge that faces the
//       live region (fan-stitched to the grid), a --skirt m skirt under every edge, the live-facing edge dropped --drop m
//       so live terrain wins the overlap. --mirror-x mirrors the region along x (look test: the stand-in placed east of
//       the same world meets it with equal edge heights). Model coordinates are anchor-local: anchor at the tile centre,
//       y = 0, so the object goes to (tileX + size/2, 0, tileZ + size/2). The OBJD is cloned at bake time from the
//       player's install (EA's 0x4C9), never stored in this repo.
//
// Claims (docs/041 §8): the container and chunk layouts are byte-checked against EA's model by the self-check
// [verified on Steam 1.67 data when the reference is present]; that the game draws a model we wrote is [inferred]
// until the G1 look job. Vertex layout copied from EA's distant-terrain model: short4 position divided by w, colour
// normal (B=z, G=y, R=x), short2 uv times UVScales[0], colour tangent, second uv = first [inferred from EA's data].
// The sims3-modernization checkout (tools/dbpf.ts, tools/cc-gen.ts) is found through S3M_ROOT, default ../sims-3-modernization.
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { pathToFileURL } from 'node:url';

const S3M = resolve(process.env.S3M_ROOT ?? join(import.meta.dirname, '..', '..', 'sims-3-modernization'));
const REF_DIR = join(S3M, 'game-copy', 'atlas-data', 'standin-ref');
const T = { OBJD: 0x319e4f1d, OBJK: 0x02dc343f, VPXY: 0x736884f1, MODL: 0x01661233, MLOD: 0x01d10f34, MATD: 0x01d0e75d,
  VRTF: 0x01d0e723, VBUF: 0x01d0e6fb, IBUF: 0x01d0e70f, IMG: 0x00b2d882 };
const EA_MODEL = 0x73e4adn, EA_OBJ = 0x4c9n;
const VIS_DISTANT_TERRAIN = 2; // OBJK visibility byte: 0 always, 1 tools only, 2 distant terrain (docs/041 §0, G-470)

// FNV-1 32 of the lower-cased name: MATD shader and field hashes, OBJK component ids (checked on EA's data by the self-check)
export function fnv32(s: string): number {
  let h = 0x811c9dc5;
  for (const c of Buffer.from(s.toLowerCase(), 'ascii')) h = (Math.imul(h, 0x01000193) ^ c) >>> 0;
  return h;
}
const COMP = { transform: fnv32('Transform'), lotObject: fnv32('LotObject'), physics: fnv32('Physics'), model: fnv32('Model') };

// ---------- little writer ----------
class W {
  parts: Buffer[] = []; n = 0;
  buf(b: Buffer) { this.parts.push(b); this.n += b.length; return this; }
  u8(v: number) { const b = Buffer.alloc(1); b[0] = v; return this.buf(b); }
  u32(v: number) { const b = Buffer.alloc(4); b.writeUInt32LE(v >>> 0); return this.buf(b); }
  i32(v: number) { const b = Buffer.alloc(4); b.writeInt32LE(v); return this.buf(b); }
  f32(v: number) { const b = Buffer.alloc(4); b.writeFloatLE(v); return this.buf(b); }
  u64(v: bigint) { const b = Buffer.alloc(8); b.writeBigUInt64LE(v); return this.buf(b); }
  tag(s: string) { return this.buf(Buffer.from(s, 'latin1')); }
  out() { return Buffer.concat(this.parts); }
}
const f6 = (b: Buffer, o: number) => [0, 1, 2, 3, 4, 5].map(k => b.readFloatLE(o + 4 * k));
const tag = (b: Buffer, o: number, t: string) => { if (b.toString('latin1', o, o + 4) !== t) throw new Error(`expected ${t} at ${o}`); };

// ---------- RCOL container ----------
export type Itg = { instance: bigint; type: number; group: number };
export type Rcol = { version: number; publicCount: number; unused: number; internal: Itg[]; external: Itg[]; chunks: Buffer[] };
export function rcolParse(b: Buffer): Rcol {
  const version = b.readUInt32LE(0), publicCount = b.readUInt32LE(4), unused = b.readUInt32LE(8), ext = b.readUInt32LE(12), inn = b.readUInt32LE(16);
  let o = 20; const itg = () => { const r = { instance: b.readBigUInt64LE(o), type: b.readUInt32LE(o + 8), group: b.readUInt32LE(o + 12) }; o += 16; return r; };
  const internal = Array.from({ length: inn }, itg), external = Array.from({ length: ext }, itg);
  const chunks = internal.map((_, k) => { const p = b.readUInt32LE(o + 8 * k), s = b.readUInt32LE(o + 8 * k + 4); return b.subarray(p, p + s); });
  return { version, publicCount, unused, internal, external, chunks };
}
export function rcolWrite(r: Rcol): Buffer {
  const w = new W().u32(r.version).u32(r.publicCount).u32(r.unused).u32(r.external.length).u32(r.internal.length);
  for (const e of [...r.internal, ...r.external]) w.u64(e.instance).u32(e.type).u32(e.group);
  let p = 20 + 16 * (r.internal.length + r.external.length) + 8 * r.internal.length;
  for (const c of r.chunks) { w.u32(p).u32(c.length); p += c.length; }
  for (const c of r.chunks) w.buf(c);
  return w.out();
}
// chunk reference: public = index + 1, private = 0x10000000 | (index among private + 1), external = 0x30000000 | (index + 1)
const PRIV = (k: number) => (0x10000000 | (k + 1)) >>> 0, EXT = (k: number) => (0x30000000 | (k + 1)) >>> 0;

// ---------- MODL ----------
export type Lod = { ref: number; flags: number; lodId: number; minZ: number; maxZ: number };
export type Modl = { version: number; bounds: number[]; extraBounds: Buffer; fadeType: number; customFade: number; lods: Lod[] };
export function modlParse(b: Buffer): Modl {
  tag(b, 0, 'MODL');
  const version = b.readUInt32LE(4), n = b.readUInt32LE(8), bounds = f6(b, 12), ne = b.readUInt32LE(36);
  if (version !== 0x102) throw new Error(`MODL version 0x${version.toString(16)} not handled`);
  let o = 40 + 24 * ne; const extraBounds = b.subarray(40, o);
  const fadeType = b.readUInt32LE(o), customFade = b.readFloatLE(o + 4); o += 8;
  const lods = Array.from({ length: n }, (_, k) => { const q = o + 20 * k; return { ref: b.readUInt32LE(q), flags: b.readUInt32LE(q + 4), lodId: b.readUInt32LE(q + 8), minZ: b.readFloatLE(q + 12), maxZ: b.readFloatLE(q + 16) }; });
  return { version, bounds, extraBounds, fadeType, customFade, lods };
}
export function modlWrite(m: Modl): Buffer {
  const w = new W().tag('MODL').u32(m.version).u32(m.lods.length);
  m.bounds.forEach(v => w.f32(v));
  w.u32(m.extraBounds.length / 24).buf(m.extraBounds).u32(m.fadeType).f32(m.customFade);
  for (const l of m.lods) w.u32(l.ref).u32(l.flags).u32(l.lodId).f32(l.minZ).f32(l.maxZ);
  return w.out();
}

// ---------- MLOD (version 0x203, 108-byte mesh records) ----------
export type Mesh = { name: number; material: number; vrtf: number; vbuf: number; ibuf: number; primFlags: number; streamOffset: number;
  startVertex: number; startIndex: number; minVertexIndex: number; vertexCount: number; primitiveCount: number; bounds: number[];
  skin: number; jointCount: number; scaleOffset: number; geoStates: number; parentName: number; mirror: number[] };
export type Mlod = { version: number; meshes: Mesh[] };
export function mlodParse(b: Buffer): Mlod {
  tag(b, 0, 'MLOD');
  const version = b.readUInt32LE(4), n = b.readUInt32LE(8); let o = 12;
  if (version !== 0x203) throw new Error(`MLOD version 0x${version.toString(16)} not handled`);
  const meshes = Array.from({ length: n }, () => {
    const size = b.readUInt32LE(o), q = o + 4, u = (k: number) => b.readUInt32LE(q + 4 * k), i = (k: number) => b.readInt32LE(q + 4 * k);
    if (size !== 108 || u(19) !== 0 || u(21) !== 0) throw new Error(`MLOD mesh of ${size} bytes (joints ${u(19)}, states ${u(21)}) not handled`);
    o += 4 + size;
    return { name: u(0), material: u(1), vrtf: u(2), vbuf: u(3), ibuf: u(4), primFlags: u(5), streamOffset: i(6), startVertex: i(7), startIndex: i(8),
      minVertexIndex: i(9), vertexCount: i(10), primitiveCount: i(11), bounds: f6(b, q + 48), skin: u(18), jointCount: u(19), scaleOffset: u(20),
      geoStates: u(21), parentName: u(22), mirror: [23, 24, 25, 26].map(k => b.readFloatLE(q + 4 * k)) };
  });
  return { version, meshes };
}
export function mlodWrite(m: Mlod): Buffer {
  const w = new W().tag('MLOD').u32(m.version).u32(m.meshes.length);
  for (const s of m.meshes) {
    w.u32(108).u32(s.name).u32(s.material).u32(s.vrtf).u32(s.vbuf).u32(s.ibuf).u32(s.primFlags);
    w.i32(s.streamOffset).i32(s.startVertex).i32(s.startIndex).i32(s.minVertexIndex).i32(s.vertexCount).i32(s.primitiveCount);
    s.bounds.forEach(v => w.f32(v));
    w.u32(s.skin).u32(s.jointCount).u32(s.scaleOffset).u32(s.geoStates).u32(s.parentName);
    s.mirror.forEach(v => w.f32(v));
  }
  return w.out();
}

// ---------- VRTF / VBUF / IBUF ----------
export type Elem = { usage: number; usageIndex: number; format: number; offset: number };
export type Vrtf = { version: number; stride: number; extended: number; elems: Elem[] };
export function vrtfParse(b: Buffer): Vrtf {
  tag(b, 0, 'VRTF');
  const extended = b.readUInt32LE(16); if (extended !== 0) throw new Error('extended VRTF not handled');
  return { version: b.readUInt32LE(4), stride: b.readUInt32LE(8), extended, elems: Array.from({ length: b.readUInt32LE(12) }, (_, k) => {
    const o = 20 + 4 * k; return { usage: b[o], usageIndex: b[o + 1], format: b[o + 2], offset: b[o + 3] }; }) };
}
export function vrtfWrite(v: Vrtf): Buffer {
  const w = new W().tag('VRTF').u32(v.version).u32(v.stride).u32(v.elems.length).u32(v.extended);
  for (const e of v.elems) w.u8(e.usage).u8(e.usageIndex).u8(e.format).u8(e.offset);
  return w.out();
}
// EA's distant-terrain layout: position Short4 (xyz / w), normal ColorUByte4, uv Short2, tangent ColorUByte4, uv1 Short2
const F = { short4: 7, color: 5, short2: 6 }, U = { position: 0, normal: 1, uv: 2, tangent: 5 };
export const STANDIN_VRTF: Vrtf = { version: 2, stride: 24, extended: 0, elems: [
  { usage: U.position, usageIndex: 0, format: F.short4, offset: 0 }, { usage: U.normal, usageIndex: 0, format: F.color, offset: 8 },
  { usage: U.uv, usageIndex: 0, format: F.short2, offset: 12 }, { usage: U.tangent, usageIndex: 0, format: F.color, offset: 16 },
  { usage: U.uv, usageIndex: 1, format: F.short2, offset: 20 }] };
export type Buf = { tag: 'VBUF' | 'IBUF'; version: number; a: number; b: number; data: Buffer };
export function bufParse(b: Buffer, t: 'VBUF' | 'IBUF'): Buf { tag(b, 0, t); return { tag: t, version: b.readUInt32LE(4), a: b.readUInt32LE(8), b: b.readUInt32LE(12), data: b.subarray(16) }; }
export function bufWrite(x: Buf): Buffer { return Buffer.concat([new W().tag(x.tag).u32(x.version).u32(x.a).u32(x.b).out(), x.data]); }
// IBUF flags bit 0: each u16 is the difference to the previous index [inferred, checked by decoding EA's buffer]
export function indicesDecode(x: Buf): number[] {
  const out: number[] = []; let acc = 0;
  for (let k = 0; k + 1 < x.data.length; k += 2) { acc = x.a & 1 ? (acc + x.data.readInt16LE(k)) & 0xffff : x.data.readUInt16LE(k); out.push(acc); }
  return out;
}
export function indicesEncode(idx: number[]): Buffer {
  const b = Buffer.alloc(idx.length * 2); let prev = 0;
  idx.forEach((v, k) => { b.writeInt16LE(((v - prev + 0x8000) & 0xffff) - 0x8000, 2 * k); prev = v; });
  return b;
}

// ---------- MATD (version 0x103) with its MTNF field table ----------
export type Field = { hash: number; type: number; count: number; data: Buffer }; // type 1 float, 2 int, 4 texture ref (count u32 slots)
export type Matd = { version: number; nameHash: number; shaderHash: number; video: number; painting: number; mtnfZero: number; fields: Field[] };
export function matdParse(b: Buffer): Matd {
  tag(b, 0, 'MATD'); tag(b, 28, 'MTNF');
  const m = 28, n = b.readUInt32LE(m + 12);
  const fields = Array.from({ length: n }, (_, k) => { const o = m + 16 + 16 * k, count = b.readUInt32LE(o + 8), at = m + b.readUInt32LE(o + 12);
    return { hash: b.readUInt32LE(o), type: b.readUInt32LE(o + 4), count, data: b.subarray(at, at + 4 * count) }; });
  return { version: b.readUInt32LE(4), nameHash: b.readUInt32LE(8), shaderHash: b.readUInt32LE(12), video: b.readUInt32LE(20), painting: b.readUInt32LE(24), mtnfZero: b.readUInt32LE(m + 4), fields };
}
export function matdWrite(x: Matd): Buffer {
  const dataLen = x.fields.reduce((s, f) => s + f.data.length, 0), head = 16 + 16 * x.fields.length;
  const w = new W().tag('MTNF').u32(x.mtnfZero).u32(dataLen).u32(x.fields.length);
  let at = head; for (const f of x.fields) { w.u32(f.hash).u32(f.type).u32(f.count).u32(at); at += f.data.length; }
  for (const f of x.fields) w.buf(f.data);
  const mtnf = w.out();
  return Buffer.concat([new W().tag('MATD').u32(x.version).u32(x.nameHash).u32(x.shaderHash).u32(mtnf.length).u32(x.video).u32(x.painting).out(), mtnf]);
}
const fl = (name: string, ...v: number[]): Field => { const d = Buffer.alloc(4 * v.length); v.forEach((x, k) => d.writeFloatLE(x, 4 * k)); return { hash: fnv32(name), type: 1, count: v.length, data: d }; };
const tex = (name: string, ref: number): Field => { const d = Buffer.alloc(16); d.writeUInt32LE(ref); return { hash: fnv32(name), type: 4, count: 4, data: d }; };

// ---------- VPXY (version 4) ----------
export type VpxyEntry = { kind: 0; id: number; refs: number[] } | { kind: 1; ref: number };
export type Vpxy = { version: number; entries: VpxyEntry[]; rcType: number; bounds: number[]; unused: number; modular: number; ftpt?: number; tgis: Tgi[] };
export type Tgi = { type: number; group: number; instance: bigint };
export function vpxyParse(b: Buffer): Vpxy {
  tag(b, 0, 'VPXY');
  const version = b.readUInt32LE(4), tgiStart = 12 + b.readUInt32LE(8), n = b[16]; let o = 17;
  const entries: VpxyEntry[] = Array.from({ length: n }, () => {
    const kind = b[o++];
    if (kind === 1) { const ref = b.readUInt32LE(o); o += 4; return { kind: 1 as const, ref }; }
    if (kind !== 0) throw new Error(`VPXY entry kind ${kind}`);
    const id = b[o], c = b[o + 1]; o += 2; const refs = Array.from({ length: c }, (_, k) => b.readUInt32LE(o + 4 * k)); o += 4 * c;
    return { kind: 0 as const, id, refs };
  });
  const rcType = b[o++], bounds = f6(b, o); o += 24; const unused = b.readUInt32LE(o); o += 4; const modular = b[o++];
  let ftpt: number | undefined; if (modular) { ftpt = b.readUInt32LE(o); o += 4; }
  if (o !== tgiStart) throw new Error(`VPXY TGI list expected at ${tgiStart}, parsed to ${o}`);
  const tgis = Array.from({ length: b.readUInt32LE(o) }, (_, k) => { const q = o + 4 + 16 * k; return { type: b.readUInt32LE(q), group: b.readUInt32LE(q + 4), instance: b.readBigUInt64LE(q + 8) }; });
  return { version, entries, rcType, bounds, unused, modular, ftpt, tgis };
}
export function vpxyWrite(v: Vpxy): Buffer {
  const body = new W().u8(v.entries.length);
  for (const e of v.entries) { if (e.kind === 1) body.u8(1).u32(e.ref); else { body.u8(0).u8(e.id).u8(e.refs.length); e.refs.forEach(r => body.u32(r)); } }
  body.u8(v.rcType); v.bounds.forEach(x => body.f32(x)); body.u32(v.unused).u8(v.modular); if (v.modular) body.u32(v.ftpt ?? 0);
  const tg = new W().u32(v.tgis.length); for (const t of v.tgis) tg.u32(t.type).u32(t.group).u64(t.instance);
  const mid = body.out(), tl = tg.out();
  return Buffer.concat([new W().tag('VPXY').u32(v.version).u32(16 + mid.length - 12).u32(tl.length).out(), mid, tl]);
}

// ---------- OBJK (version 7) ----------
export type Objk = { version: number; components: number[]; data: { name: string; type: number; value: number }[]; visibility: number; tgis: Tgi[] };
export function objkParse(b: Buffer): Objk {
  const version = b.readUInt32LE(0), tgiStart = 8 + b.readUInt32LE(4); let o = 12;
  const components = Array.from({ length: b[o++] }, () => { o += 4; return b.readUInt32LE(o - 4); });
  const data = Array.from({ length: b[o++] }, () => {
    const len = b.readUInt32LE(o), name = b.toString('latin1', o + 4, o + 4 + len), type = b[o + 4 + len];
    if (type !== 2) throw new Error(`OBJK data type ${type} not handled`);
    const value = b.readUInt32LE(o + 5 + len); o += 9 + len; return { name, type, value };
  });
  const visibility = b[o++];
  if (o !== tgiStart) throw new Error(`OBJK TGI list expected at ${tgiStart}, parsed to ${o}`);
  const tgis = Array.from({ length: b.readUInt32LE(o) }, (_, k) => { const q = o + 4 + 16 * k; return { type: b.readUInt32LE(q), group: b.readUInt32LE(q + 4), instance: b.readBigUInt64LE(q + 8) }; });
  return { version, components, data, visibility, tgis };
}
export function objkWrite(x: Objk): Buffer {
  const body = new W().u8(x.components.length); x.components.forEach(c => body.u32(c));
  body.u8(x.data.length); for (const d of x.data) body.u32(d.name.length).tag(d.name).u8(d.type).u32(d.value);
  body.u8(x.visibility);
  const tg = new W().u32(x.tgis.length); for (const t of x.tgis) tg.u32(t.type).u32(t.group).u64(t.instance);
  const mid = body.out(), tl = tg.out();
  return Buffer.concat([new W().u32(x.version).u32(4 + mid.length).u32(tl.length).out(), mid, tl]);
}

// OBJD: EA's catalog record is cloned, never stored here. Its TGI list (type, group, instance; offset after the field
// at 4, size at 8) names the OBJK; only that entry changes.
export function objdClone(ea: Buffer, objk: bigint): Buffer {
  const b = Buffer.from(ea), p = 8 + b.readUInt32LE(4), n = b.readUInt32LE(p); let hit = 0;
  for (let k = 0; k < n; k++) { const q = p + 4 + 16 * k; if (b.readUInt32LE(q) === T.OBJK) { b.writeBigUInt64LE(objk, q + 8); hit++; } }
  if (hit !== 1) throw new Error(`OBJD names ${hit} OBJK entries, expected 1`);
  return b;
}

// ---------- DDS: BC1 (DXT1) with mips, A8R8G8B8 ----------
function ddsHeader(w: number, h: number, mips: number, fourcc: string | null): Buffer {
  const b = Buffer.alloc(128); b.write('DDS ', 0, 'latin1'); b.writeUInt32LE(124, 4);
  b.writeUInt32LE(0x1 | 0x2 | 0x4 | 0x1000 | (mips > 1 ? 0x20000 : 0) | (fourcc ? 0x80000 : 0x8), 8);
  b.writeUInt32LE(h, 12); b.writeUInt32LE(w, 16); b.writeUInt32LE(fourcc ? Math.max(1, w / 4) * Math.max(1, h / 4) * 8 : w * 4, 20);
  b.writeUInt32LE(mips, 28); b.writeUInt32LE(32, 76);
  if (fourcc) { b.writeUInt32LE(0x4, 80); b.write(fourcc, 84, 'latin1'); }
  else { b.writeUInt32LE(0x41, 80); b.writeUInt32LE(32, 88); b.writeUInt32LE(0x00ff0000, 92); b.writeUInt32LE(0x0000ff00, 96); b.writeUInt32LE(0x000000ff, 100); b.writeUInt32LE(0xff000000, 104); }
  b.writeUInt32LE(0x1000 | (mips > 1 ? 0x400008 : 0), 108);
  return b;
}
const to565 = (r: number, g: number, b: number) => ((Math.round(r * 31 / 255) << 11) | (Math.round(g * 63 / 255) << 5) | Math.round(b * 31 / 255)) >>> 0;
const from565 = (c: number) => [((c >> 11) & 31) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31];
// shortcut: bounding-box endpoints, no PCA or refinement; fine for smooth terrain albedo, upgrade if G1 shows banding
export function bc1Encode(rgb: Uint8Array, w: number, h: number): Buffer {
  const out = Buffer.alloc(Math.max(1, w / 4) * Math.max(1, h / 4) * 8); let o = 0;
  for (let by = 0; by < Math.max(1, h / 4); by++) for (let bx = 0; bx < Math.max(1, w / 4); bx++) {
    const px: number[][] = [];
    for (let y = 0; y < 4; y++) for (let x = 0; x < 4; x++) { const q = 3 * (Math.min(h - 1, by * 4 + y) * w + Math.min(w - 1, bx * 4 + x)); px.push([rgb[q], rgb[q + 1], rgb[q + 2]]); }
    const lo = [0, 1, 2].map(c => Math.min(...px.map(p => p[c]))), hi = [0, 1, 2].map(c => Math.max(...px.map(p => p[c])));
    let c0 = to565(hi[0], hi[1], hi[2]), c1 = to565(lo[0], lo[1], lo[2]);
    if (c0 < c1) [c0, c1] = [c1, c0];
    let bits = 0;
    if (c0 !== c1) {
      const a = from565(c0), b = from565(c1), pal = [a, b, a.map((v, k) => (2 * v + b[k]) / 3), a.map((v, k) => (v + 2 * b[k]) / 3)];
      px.forEach((p, k) => { let best = 0, bd = Infinity; pal.forEach((q, j) => { const d = (p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 + (p[2] - q[2]) ** 2; if (d < bd) { bd = d; best = j; } }); bits |= best << (2 * k); });
    }
    out.writeUInt16LE(c0, o); out.writeUInt16LE(c1, o + 2); out.writeUInt32LE(bits >>> 0, o + 4); o += 8;
  }
  return out;
}
export function bc1Decode(b: Buffer, w: number, h: number): Uint8Array {
  const rgb = new Uint8Array(w * h * 3); let o = 0;
  for (let by = 0; by < h / 4; by++) for (let bx = 0; bx < w / 4; bx++) {
    const c0 = b.readUInt16LE(o), c1 = b.readUInt16LE(o + 2), bits = b.readUInt32LE(o + 4), a = from565(c0), c = from565(c1); o += 8;
    const pal = c0 > c1 ? [a, c, a.map((v, k) => (2 * v + c[k]) / 3), a.map((v, k) => (v + 2 * c[k]) / 3)] : [a, c, a.map((v, k) => (v + c[k]) / 2), [0, 0, 0]];
    for (let k = 0; k < 16; k++) { const q = 3 * ((by * 4 + (k >> 2)) * w + bx * 4 + (k & 3)), p = pal[(bits >>> (2 * k)) & 3]; rgb.set(p.map(Math.round), q); }
  }
  return rgb;
}
export function ddsBc1Mips(rgb: Uint8Array, size: number): Buffer {
  const levels: Buffer[] = []; let cur = rgb, s = size;
  for (;;) {
    levels.push(bc1Encode(cur, s, s));
    if (s === 1) break;
    const n = s >> 1, next = new Uint8Array(n * n * 3);
    for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) for (let c = 0; c < 3; c++)
      next[3 * (y * n + x) + c] = (cur[3 * (2 * y * s + 2 * x) + c] + cur[3 * (2 * y * s + 2 * x + 1) + c] + cur[3 * ((2 * y + 1) * s + 2 * x) + c] + cur[3 * ((2 * y + 1) * s + 2 * x + 1) + c] + 2) >> 2;
    cur = next; s = n;
  }
  return Buffer.concat([ddsHeader(size, size, levels.length, 'DXT1'), ...levels]);
}
// flat normal map, 4 x 4 A8R8G8B8: (128, 128, 255) reads flat as RGB and as an x-in-alpha / y-in-green normal [inferred]
export function ddsFlatNormal(): Buffer {
  const px = Buffer.alloc(64); for (let k = 0; k < 16; k++) px.writeUInt32LE(0x808080ff, 4 * k); // A R G B = 80 80 80 ff (B = 255)
  return Buffer.concat([ddsHeader(4, 4, 1, null), px]);
}

// ---------- FT-2: mesh from a height map ----------
export type Edge = '-x' | '+x' | '-z' | '+z';
export type BakeOpt = { grid: number; strip: number; skirt: number; drop: number; liveEdge: Edge };
export type MeshOut = { pos: number[][]; nrm: number[][]; tan: number[][]; uv: number[][]; idx: number[]; top: number };
// H(x, z): height in metres at integer metres 0..size, row = z
export function bakeMesh(H: (x: number, z: number) => number, size: number, o: BakeOpt): MeshOut {
  if (size % o.grid || o.grid % o.strip) throw new Error(`size ${size} must be a multiple of grid ${o.grid}, grid of strip ${o.strip}`);
  const hc = (x: number, z: number) => H(Math.max(0, Math.min(size, x)), Math.max(0, Math.min(size, z)));
  const pos: number[][] = [], nrm: number[][] = [], tan: number[][] = [], uv: number[][] = [], idx: number[] = [], half = size / 2;
  // live-edge frame: s runs along the edge, t into the tile (t = 0 on the live edge)
  const flip = o.liveEdge[0] === '+', alongX = o.liveEdge[1] === 'z';
  const xz = (s: number, t: number): [number, number] => { const tt = flip ? size - t : t; return alongX ? [s, tt] : [tt, s]; };
  const vert = (s: number, t: number, dy = 0) => {
    const [x, z] = xz(s, t), y = hc(x, z) - (t === 0 ? o.drop : 0) + dy;
    const dx = (hc(x + 1, z) - hc(x - 1, z)) / 2, dz = (hc(x, z + 1) - hc(x, z - 1)) / 2, l = Math.hypot(dx, 1, dz), lt = Math.hypot(1, dx);
    pos.push([x - half, y, z - half]); nrm.push([-dx / l, 1 / l, -dz / l]); tan.push([1 / lt, dx / lt, 0]); uv.push([x / size, z / size]);
    return pos.length - 1;
  };
  // triangle with the up-facing winding of EA's terrain models: (b - a) x (c - a) points to +y
  const tri = (a: number, b: number, c: number) => {
    const A = pos[a], B = pos[b], C = pos[c], cy = (B[2] - A[2]) * (C[0] - A[0]) - (B[0] - A[0]) * (C[2] - A[2]);
    if (cy >= 0) idx.push(a, b, c); else idx.push(a, c, b);
  };
  const n = size / o.grid, nf = size / o.strip, r = o.grid / o.strip;
  const fine = Array.from({ length: nf + 1 }, (_, k) => vert(k * o.strip, 0));
  const grid = Array.from({ length: n }, (_, j) => Array.from({ length: n + 1 }, (_, i) => vert(i * o.grid, (j + 1) * o.grid))); // rows t = grid .. size
  for (let k = 0; k < n; k++) { // fan from the fine live-edge row to the first coarse row
    const c0 = grid[0][k], c1 = grid[0][k + 1], f = (m: number) => fine[k * r + m];
    for (let m = 0; m < r / 2; m++) tri(c0, f(m), f(m + 1));
    tri(c0, f(r / 2), c1);
    for (let m = r / 2; m < r; m++) tri(c1, f(m), f(m + 1));
  }
  for (let j = 0; j + 1 < n; j++) for (let i = 0; i < n; i++) { tri(grid[j][i], grid[j + 1][i], grid[j][i + 1]); tri(grid[j + 1][i], grid[j + 1][i + 1], grid[j][i + 1]); }
  const top = idx.length / 3;
  // skirts: every boundary run goes straight down by o.skirt, wound to face out of the tile
  const ring: number[][] = [fine, grid[n - 1], [fine[0], ...grid.map(row => row[0])], [fine[nf], ...grid.map(row => row[n])]];
  for (const run of ring) {
    const low = run.map(v => { const p = pos[v]; pos.push([p[0], p[1] - o.skirt, p[2]]); nrm.push(nrm[v]); tan.push(tan[v]); uv.push(uv[v]); return pos.length - 1; });
    for (let k = 0; k + 1 < run.length; k++) {
      const a = run[k], b = run[k + 1], A = pos[a], B = pos[b], mx = (A[0] + B[0]) / 2, mz = (A[2] + B[2]) / 2;
      const side = (q: number[]) => { const u = [B[0] - A[0], B[1] - A[1], B[2] - A[2]], v = [q[0] - A[0], q[1] - A[1], q[2] - A[2]];
        return [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]; };
      const c = side(pos[low[k]]), out = c[0] * mx + c[2] * mz; // centre at (0, 0): outward means away from it
      if (out >= 0) idx.push(a, b, low[k], b, low[k + 1], low[k]); else idx.push(a, low[k], b, b, low[k], low[k + 1]);
    }
  }
  if (pos.length > 0xffff) throw new Error(`${pos.length} vertices: more than 16-bit indices hold`);
  return { pos, nrm, tan, uv, idx, top };
}
export function bounds(p: number[][]): number[] {
  const b = [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity];
  for (const v of p) for (let c = 0; c < 3; c++) { b[c] = Math.min(b[c], v[c]); b[c + 3] = Math.max(b[c + 3], v[c]); }
  return b;
}
const UV_SCALE = 1 / 32767;
const col = (v: number[]) => Buffer.from([0, 1, 2].map(c => Math.max(0, Math.min(255, Math.round((v[2 - c] + 1) * 127.5)))).concat([255])); // B=z G=y R=x A
export function vertexBuffer(m: MeshOut): { data: Buffer; w: number } {
  const maxAbs = m.pos.reduce((a, p) => Math.max(a, Math.abs(p[0]), Math.abs(p[1]), Math.abs(p[2])), 1), w = Math.max(1, Math.min(32767, Math.floor(32767 / maxAbs)));
  const d = Buffer.alloc(24 * m.pos.length);
  m.pos.forEach((p, k) => {
    const o = 24 * k; p.forEach((c, j) => d.writeInt16LE(Math.round(c * w), o + 2 * j)); d.writeInt16LE(w, o + 6);
    col(m.nrm[k]).copy(d, o + 8); col(m.tan[k]).copy(d, o + 16);
    const u = Math.round(m.uv[k][0] / UV_SCALE), v = Math.round(m.uv[k][1] / UV_SCALE);
    d.writeInt16LE(u, o + 12); d.writeInt16LE(v, o + 14); d.writeInt16LE(u, o + 20); d.writeInt16LE(v, o + 22);
  });
  return { data: d, w };
}
export function positionsDecode(vb: Buffer, vrtf: Vrtf, start: number, count: number, streamOffset = 0): number[][] {
  const pe = vrtf.elems.find(e => e.usage === U.position)!; if (pe.format !== F.short4) throw new Error(`position format ${pe.format}`);
  return Array.from({ length: count }, (_, v) => { const o = streamOffset + vrtf.stride * (start + v) + pe.offset, w = vb.readInt16LE(o + 6) || 0x7fff;
    return [0, 1, 2].map(c => vb.readInt16LE(o + 2 * c) / w); });
}

// ---------- the stand-in resources ----------
export type Standin = { objd: bigint; objk: bigint; model: bigint; diffuse: bigint; normal: bigint };
export function ids(name: string): Standin {
  const k = (p: string) => fnv64Lite(`atlas:standin:${name}:${p}`);
  return { objd: k('objd'), objk: k('objk'), model: k('model'), diffuse: k('diffuse'), normal: k('normal') };
}
export function modelRcol(m: MeshOut, id: Standin): { rcol: Buffer; box: number[]; w: number } {
  const box = bounds(m.pos), vb = vertexBuffer(m);
  const phong: Matd = { version: 0x103, nameHash: fnv32('atlas-standin'), shaderHash: fnv32('Phong'), video: 0, painting: 0, mtnfZero: 0, fields: [
    tex('normalMap', EXT(0)), fl('SpecStyle', 5), fl('Transparency', 1), fl('Specular', 0, 0, 0), fl('UVScales', UV_SCALE, 0, 0), fl('Diffuse', 1, 1, 1, 1),
    fl('AlphaMaskThreshold', 1), tex('DiffuseMap', EXT(1)), fl('NormalMapScale', 1), fl('DiffuseUVScale', 1, 1), fl('NormalUVScale', 1, 1), fl('Shininess', 0)] };
  const so: Matd = { version: 0x103, nameHash: 0, shaderHash: 0, video: 0, painting: 0, mtnfZero: 0, fields: [
    fl('uvOffset', 0, 0, 0, 0), fl('posScale', 1, 1, 1, 1), fl('posOffset', 0, 0, 0, 0), fl('uvScale', 1, 1, 1, 1)] };
  const mesh: Mesh = { name: fnv32('atlas-standin-terrain'), material: PRIV(0), vrtf: PRIV(1), vbuf: PRIV(2), ibuf: PRIV(3), primFlags: 0x4003,
    streamOffset: 0, startVertex: 0, startIndex: 0, minVertexIndex: 0, vertexCount: m.pos.length, primitiveCount: m.idx.length / 3, bounds: box,
    skin: 0, jointCount: 0, scaleOffset: PRIV(4), geoStates: 0, parentName: 0, mirror: [0, 0, 1, 0] };
  const chunks = [
    modlWrite({ version: 0x102, bounds: box, extraBounds: Buffer.alloc(0), fadeType: 0, customFade: 0, lods: [{ ref: 2, flags: 0, lodId: 0, minZ: 0, maxZ: 3.4028234663852886e38 }] }),
    mlodWrite({ version: 0x203, meshes: [mesh] }), matdWrite(phong), vrtfWrite(STANDIN_VRTF),
    bufWrite({ tag: 'VBUF', version: 0x101, a: 0, b: 0, data: vb.data }), bufWrite({ tag: 'IBUF', version: 2, a: 1, b: 0, data: indicesEncode(m.idx) }), matdWrite(so)];
  const rcol = rcolWrite({ version: 3, publicCount: 2, unused: 0, chunks, internal: [
    { instance: id.model, type: T.MODL, group: 0 }, { instance: id.model, type: T.MLOD, group: 0 }, { instance: fnv64Lite('atlas-standin-matd'), type: T.MATD, group: 0 },
    { instance: 0n, type: T.VRTF, group: 0 }, { instance: id.model, type: T.VBUF, group: 0 }, { instance: id.model, type: T.IBUF, group: 0 }, { instance: 0n, type: T.MATD, group: 0 }],
    external: [{ instance: id.normal, type: T.IMG, group: 0 }, { instance: id.diffuse, type: T.IMG, group: 0 }] });
  return { rcol, box, w: vb.w };
}
// FNV-1 64 of the lower-cased name, as tools/dbpf.ts fnv64 (instance ids)
function fnv64Lite(s: string): bigint { let h = 0xcbf29ce484222325n; for (const c of Buffer.from(s.toLowerCase(), 'ascii')) h = ((h * 0x100000001b3n) & 0xffffffffffffffffn) ^ BigInt(c); return h; }
export function vpxyRcol(id: Standin, box: number[]): Buffer {
  const v = vpxyWrite({ version: 4, entries: [{ kind: 1, ref: 0 }, { kind: 0, id: 0, refs: [1] }], rcType: 2, bounds: box, unused: 0, modular: 0,
    tgis: [{ type: T.MODL, group: 0, instance: id.model }, { type: T.MLOD, group: 0, instance: id.model }] });
  return rcolWrite({ version: 3, publicCount: 1, unused: 0, internal: [{ instance: id.model, type: T.VPXY, group: 0 }], external: [], chunks: [v] });
}
export function objkFor(id: Standin): Buffer {
  return objkWrite({ version: 7, components: [COMP.transform, COMP.lotObject, COMP.model], data: [{ name: 'modelKey', type: 2, value: 0 }],
    visibility: VIS_DISTANT_TERRAIN, tgis: [{ type: T.VPXY, group: 0, instance: id.model }] });
}
// placeholder albedo for G1: grass, dirt on slopes, rock on steep or high ground (real albedo is FT-3)
export function albedo(H: (x: number, z: number) => number, size: number, tex: number): Uint8Array {
  const rgb = new Uint8Array(tex * tex * 3), step = size / tex, hi = Math.max(...Array.from({ length: 64 }, (_, k) => H((k % 8) * size / 8, Math.floor(k / 8) * size / 8)));
  for (let y = 0; y < tex; y++) for (let x = 0; x < tex; x++) {
    const wx = Math.min(size, (x + 0.5) * step), wz = Math.min(size, (y + 0.5) * step), h = H(Math.round(wx), Math.round(wz));
    const s = Math.hypot(H(Math.min(size, Math.round(wx) + 2), Math.round(wz)) - H(Math.max(0, Math.round(wx) - 2), Math.round(wz)),
      H(Math.round(wx), Math.min(size, Math.round(wz) + 2)) - H(Math.round(wx), Math.max(0, Math.round(wz) - 2))) / 4;
    const c = s > 0.7 || h > 0.85 * hi && hi > 0 ? [118, 116, 112] : s > 0.3 ? [116, 98, 70] : [84, 108, 58];
    rgb.set(c, 3 * (y * tex + x));
  }
  return rgb;
}

// ---------- commands ----------
async function s3(f: string) { return import(pathToFileURL(join(S3M, 'tools', f)).href); }
const GAME_DEFAULT = 'C:/Program Files (x86)/Steam/steamapps/common/The Sims 3';
const BASE_PKGS = ['FullBuild0', 'DeltaBuild0'].map(p => `GameData/Shared/Packages/${p}.package`);
async function eaIndex(game: string) {
  const { Index, keyOf } = await s3('cc-gen.ts'), ix = new Index();
  for (const p of BASE_PKGS) ix.add(join(game, p));
  const get = (t: number, i: bigint) => { const e = ix.byKey.get(keyOf(t, 0, i)) ?? [...(ix.byInst.get(i) ?? [])].find((x: { type: number }) => x.type === t); return e ? ix.body(e) as Buffer : undefined; };
  return { get, close: () => ix.close() };
}
async function extractRef(game: string) {
  const ix = await eaIndex(game); mkdirSync(REF_DIR, { recursive: true });
  for (const [t, i, f] of [[T.MODL, EA_MODEL, 'modl'], [T.VPXY, EA_MODEL, 'vpxy'], [T.OBJK, EA_OBJ, 'objk'], [T.OBJD, EA_OBJ, 'objd']] as const) {
    const b = ix.get(t, i); if (!b) throw new Error(`EA resource ${t.toString(16)}:${i.toString(16)} not found under ${game}`);
    writeFileSync(join(REF_DIR, `${f}.bin`), b); console.log(`extract-ref: ${f}.bin ${b.length} bytes`);
  }
  ix.close();
}

function eaChecks(ok: (c: boolean, m: string) => void) {
  const f = (n: string) => join(REF_DIR, `${n}.bin`);
  if (!['modl', 'vpxy', 'objk', 'objd'].every(n => existsSync(f(n)))) { console.log(`standin-bake: EA reference SKIP (no ${REF_DIR}; run extract-ref)`); return; }
  const modl = readFileSync(f('modl')), vpxy = readFileSync(f('vpxy')), objk = readFileSync(f('objk')), objd = readFileSync(f('objd'));
  const rc = rcolParse(modl);
  ok(rcolWrite(rc).equals(modl), 'EA MODL RCOL container round trip byte-exact');
  ok(modlWrite(modlParse(rc.chunks[0])).equals(rc.chunks[0]), 'EA MODL chunk round trip');
  const ml = mlodParse(rc.chunks[1]);
  ok(mlodWrite(ml).equals(rc.chunks[1]), `EA MLOD round trip (${ml.meshes.length} meshes)`);
  const chunk = (ref: number) => rc.chunks[(ref >>> 28) === 1 ? rc.publicCount + (ref & 0xfffffff) - 1 : (ref & 0xfffffff) - 1];
  let matds = 0, vrtfs = 0, inBox = 0, verts = 0, idxOk = true;
  rc.internal.forEach((e, k) => {
    if (e.type === T.MATD) { ok(matdWrite(matdParse(rc.chunks[k])).equals(rc.chunks[k]), `EA MATD ${k} round trip`); matds++; }
    if (e.type === T.VRTF) { ok(vrtfWrite(vrtfParse(rc.chunks[k])).equals(rc.chunks[k]), `EA VRTF ${k} round trip`); vrtfs++; }
    if (e.type === T.VBUF || e.type === T.IBUF) { const t = e.type === T.VBUF ? 'VBUF' : 'IBUF'; ok(bufWrite(bufParse(rc.chunks[k], t)).equals(rc.chunks[k]), `EA ${t} round trip`); }
  });
  for (const m of ml.meshes) { // decode EA's vertices and indices with our readers: positions inside the mesh bounds, indices in range
    const vf = vrtfParse(chunk(m.vrtf)), vb = bufParse(chunk(m.vbuf), 'VBUF').data, ib = bufParse(chunk(m.ibuf), 'IBUF');
    const P = positionsDecode(vb, vf, m.startVertex, m.vertexCount, m.streamOffset), b = m.bounds, I = indicesDecode(ib).slice(m.startIndex, m.startIndex + 3 * m.primitiveCount);
    for (const p of P) { verts++; if (p.every((c, j) => c >= b[j] - 0.1 && c <= b[j + 3] + 0.1)) inBox++; }
    if (!I.every(i => i - m.minVertexIndex >= 0 && i - m.minVertexIndex < m.vertexCount)) idxOk = false;
  }
  ok(inBox === verts, `EA positions decode inside their mesh bounds (${inBox}/${verts}): short4 / w`);
  ok(idxOk, 'EA differenced indices decode in range');
  ok(vrtfWrite(vrtfParse(chunk(ml.meshes[0].vrtf))).equals(vrtfWrite(STANDIN_VRTF)), 'our vertex layout equals EA mesh 0 layout');
  const ph = matdParse(chunk(ml.meshes[0].material)), so = matdParse(chunk(ml.meshes[0].scaleOffset));
  ok(ph.shaderHash === fnv32('Phong'), 'FNV-32 of "phong" is the shader hash of EA mesh 0');
  ok(['normalMap', 'DiffuseMap', 'UVScales', 'Diffuse'].every(n => ph.fields.some(x => x.hash === fnv32(n))) && ['uvOffset', 'posScale'].every(n => so.fields.some(x => x.hash === fnv32(n))), 'our MATD field hashes appear in EA materials');
  ok(matds >= 2 && vrtfs >= 1, `EA model has ${matds} MATD, ${vrtfs} VRTF`);
  const vr = rcolParse(vpxy), vp = vpxyParse(vr.chunks[0]);
  ok(rcolWrite(vr).equals(vpxy) && vpxyWrite(vp).equals(vr.chunks[0]), 'EA VPXY round trip byte-exact');
  ok(vp.tgis.some(t => t.type === T.MODL && t.instance === EA_MODEL), 'EA VPXY names the MODL');
  const ok7 = objkParse(objk);
  ok(objkWrite(ok7).equals(objk), 'EA OBJK round trip byte-exact');
  ok(ok7.visibility === VIS_DISTANT_TERRAIN && ok7.components.includes(COMP.physics) && ok7.components.includes(COMP.model), 'EA OBJK: visibility 2, Physics and Model components');
  const cl = objdClone(objd, 0x1234n);
  ok(cl.length === objd.length && cl.subarray(0, 8 + objd.readUInt32LE(4)).equals(objd.subarray(0, 8 + objd.readUInt32LE(4))), 'OBJD clone changes only the TGI block');
}

function selfCheck(): number {
  let fails = 0, n = 0;
  const ok = (c: boolean, m: string) => { n++; if (!c) { fails++; console.log(`FAIL ${m}`); } };
  // synthetic terrain: a slope plus a bump
  const S = 256, H = (x: number, z: number) => 10 + 0.05 * x + 8 * Math.exp(-((x - 128) ** 2 + (z - 96) ** 2) / 800);
  for (const edge of ['-x', '+x', '-z', '+z'] as Edge[]) {
    const m = bakeMesh(H, S, { grid: 32, strip: 4, skirt: 30, drop: 0.3, liveEdge: edge });
    const tris = m.idx.length / 3, nv = m.pos.length;
    ok(m.idx.every(i => i >= 0 && i < nv), `${edge}: indices in range`);
    let up = 0; for (let t = 0; t < m.top; t++) { const [A, B, C] = [0, 1, 2].map(j => m.pos[m.idx[3 * t + j]]); if ((B[2] - A[2]) * (C[0] - A[0]) - (B[0] - A[0]) * (C[2] - A[2]) > 0) up++; }
    ok(up === m.top, `${edge}: ${up}/${m.top} terrain triangles face up`);
    const area = (() => { let a = 0; for (let t = 0; t < m.top; t++) { const [A, B, C] = [0, 1, 2].map(j => m.pos[m.idx[3 * t + j]]); a += Math.abs((B[0] - A[0]) * (C[2] - A[2]) - (B[2] - A[2]) * (C[0] - A[0])) / 2; } return a; })();
    ok(Math.abs(area - S * S) < 1e-6, `${edge}: terrain triangles cover the tile once (${area} m2)`);
    const n4 = S / 4 + 1, live = m.pos.slice(0, n4);
    ok(live.every(p => { const x = p[0] + S / 2, z = p[2] + S / 2; return Math.abs(p[1] - (H(x, z) - 0.3)) < 1e-9; }), `${edge}: live edge at 4 m, exact height minus the drop`);
    const lx = { '-x': 0, '+x': S, '-z': 0, '+z': S }[edge];
    ok(live.every(p => (edge[1] === 'x' ? p[0] : p[2]) + S / 2 === lx), `${edge}: strip lies on the live edge`);
    ok(m.pos.slice(nv - (tris - m.top) / 2 - 4).every(p => p[1] < H(p[0] + S / 2, p[2] + S / 2) - 29.9), `${edge}: skirt vertices hang ${30} m below the edge`);
    const vb = vertexBuffer(m), P = positionsDecode(vb.data, STANDIN_VRTF, 0, nv);
    ok(P.every((p, k) => p.every((c, j) => Math.abs(c - m.pos[k][j]) <= 0.5 / vb.w + 1e-9)), `${edge}: positions survive short4 / w (w=${vb.w})`);
    ok(m.nrm.every(v => Math.abs(Math.hypot(...v) - 1) < 1e-9) && m.nrm.slice(0, m.pos.length).every(v => v[1] > 0), `${edge}: unit normals pointing up`);
  }
  const idx = [0, 5, 3, 65535, 2, 7]; ok(indicesDecode({ tag: 'IBUF', version: 2, a: 1, b: 0, data: indicesEncode(idx) }).join() === idx.join(), 'differenced index round trip');
  // container and chunk codecs on our own model
  const id = ids('selftest'), m = bakeMesh(H, S, { grid: 32, strip: 4, skirt: 30, drop: 0.3, liveEdge: '-x' });
  const { rcol, box } = modelRcol(m, id), rc = rcolParse(rcol);
  ok(rcolWrite(rc).equals(rcol), 'our RCOL round trip');
  ok(modlWrite(modlParse(rc.chunks[0])).equals(rc.chunks[0]) && mlodWrite(mlodParse(rc.chunks[1])).equals(rc.chunks[1]), 'our MODL and MLOD round trip');
  ok(matdWrite(matdParse(rc.chunks[2])).equals(rc.chunks[2]) && matdWrite(matdParse(rc.chunks[6])).equals(rc.chunks[6]), 'our MATDs round trip');
  ok(rc.chunks[0].length === 68 && mlodParse(rc.chunks[1]).meshes[0].vertexCount === m.pos.length, 'MODL 68 bytes, mesh vertex count');
  ok(vpxyWrite(vpxyParse(rcolParse(vpxyRcol(id, box)).chunks[0])).equals(rcolParse(vpxyRcol(id, box)).chunks[0]), 'our VPXY round trip');
  const k = objkParse(objkFor(id));
  ok(k.visibility === 2 && !k.components.includes(COMP.physics) && k.tgis[0].instance === id.model, 'our OBJK: visibility 2, no Physics, names our VPXY');
  // textures
  const g = new Uint8Array(64 * 64 * 3); for (let y = 0; y < 64; y++) for (let x = 0; x < 64; x++) g.set([x * 4, 100 + y, 60], 3 * (y * 64 + x));
  const dec = bc1Decode(bc1Encode(g, 64, 64), 64, 64); let err = 0; for (let q = 0; q < g.length; q++) err += Math.abs(dec[q] - g[q]);
  ok(err / g.length < 4, `BC1 mean error ${(err / g.length).toFixed(2)} < 4 on a gradient`);
  const dds = ddsBc1Mips(g, 64); ok(dds.length === 128 + [64, 32, 16, 8, 4, 2, 1].reduce((s, v) => s + Math.max(1, v / 4) ** 2 * 8, 0) && dds.readUInt32LE(28) === 7, 'DXT1 DDS with 7 mips');
  ok(ddsFlatNormal().length === 192, 'flat normal DDS 4 x 4');
  ok(fnv32('Phong') === 0xb9105a6d && fnv32('uvOffset') === 0x57582869, 'FNV-32 vectors');
  eaChecks(ok);
  console.log(`standin-bake self-check ${fails ? 'FAIL' : 'PASS'} (${n} checks, ${fails} failed)`);
  return fails;
}

async function bake(file: string, v: Record<string, string | boolean | undefined>) {
  const { loadWorld } = await import(pathToFileURL(join(import.meta.dirname, 'world-stitch.ts')).href);
  const { writePackage } = await s3('dbpf.ts');
  const wd = loadWorld(file), S: number = wd.size, h: Float32Array = wd.h, mir = !!v['mirror-x'];
  const H = (x: number, z: number) => h[z * (S + 1) + (mir ? S - x : x)];
  const o: BakeOpt = { grid: +(v.grid ?? 32), strip: +(v.strip ?? 4), skirt: +(v.skirt ?? 30), drop: +(v.drop ?? 0.3), liveEdge: (v['live-edge'] ?? '-x') as Edge };
  const name = String(v.name ?? 'g1'), id = ids(name), m = bakeMesh(H, S, o), { rcol, box, w } = modelRcol(m, id);
  const ix = await eaIndex(String(v.game ?? process.env.TS3_GAME ?? GAME_DEFAULT)), eaObjd = ix.get(T.OBJD, EA_OBJ); ix.close();
  if (!eaObjd) throw new Error('EA OBJD 0x4C9 not found in the install');
  const tex = +(v.tex ?? 256);
  const pkg = writePackage([
    { type: T.OBJD, group: 0, instance: id.objd, data: objdClone(eaObjd, id.objk) }, { type: T.OBJK, group: 0, instance: id.objk, data: objkFor(id) },
    { type: T.VPXY, group: 0, instance: id.model, data: vpxyRcol(id, box) }, { type: T.MODL, group: 0, instance: id.model, data: rcol },
    { type: T.IMG, group: 0, instance: id.diffuse, data: ddsBc1Mips(albedo(H, S, tex), tex) }, { type: T.IMG, group: 0, instance: id.normal, data: ddsFlatNormal() }]);
  writeFileSync(String(v.out), pkg);
  const hex = (b: bigint) => '0x' + b.toString(16).toUpperCase().padStart(16, '0');
  console.log(`standin-bake: ${wd.name} ${S} m${mir ? ' mirrored x' : ''}, live edge ${o.liveEdge}: ${m.pos.length} vertices, ${m.idx.length / 3} triangles (${m.top} terrain), position step ${(1 / w).toFixed(3)} m`);
  console.log(`standin-bake: wrote ${v.out} (${pkg.length} bytes); OBJD ${hex(id.objd)}; anchor = tile origin + (${S / 2}, 0, ${S / 2}); bounds ${box.map(x => x.toFixed(1)).join(' ')}`);
}

if (import.meta.main) {
  const { values: v, positionals: [cmd, file] } = parseArgs({ allowPositionals: true, options: { 'self-check': { type: 'boolean' }, game: { type: 'string' },
    out: { type: 'string' }, name: { type: 'string' }, 'live-edge': { type: 'string' }, 'mirror-x': { type: 'boolean' }, grid: { type: 'string' },
    strip: { type: 'string' }, skirt: { type: 'string' }, drop: { type: 'string' }, tex: { type: 'string' } } });
  if (v['self-check']) process.exitCode = selfCheck() ? 1 : 0;
  else if (cmd === 'extract-ref') await extractRef(v.game ?? process.env.TS3_GAME ?? GAME_DEFAULT);
  else if (cmd === 'bake' && file && v.out) await bake(file, v);
  else { console.error('usage: node tools/standin-bake.ts --self-check | extract-ref [--game dir] | bake <region>.world --out <pkg> --name <id> [options]'); process.exitCode = 2; }
}
