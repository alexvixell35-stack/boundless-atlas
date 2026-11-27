// Patched COPY of Create-a-World that accepts a 4096 m world (docs/005 §6 route B, docs/caw-4096-howto.md). Never writes into the install.
//   node tools/caw-patch.ts [--from <CAW install>] [--to <folder>]   copy, patch size list, check Large Address Aware, write manifest
//   node tools/caw-patch.ts --check [--to <folder>]                   verify the copy against its manifest
//   node tools/caw-patch.ts --undo [--to <folder>]                    delete the copy (only a folder that holds our manifest)
//   node tools/caw-patch.ts --self-check                              synthetic buffer tests, no CAW files needed
import { execFileSync } from 'node:child_process';
import { cpSync, existsSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { join, resolve } from 'node:path';
import { STOCK_SIZES, SIZE_LIST_OFFSET, patchSizeList, readSizeList, sha256, unpatchSizeList } from './caw/caw-setup.ts';

const MANIFEST = 'caw-4096.manifest.json';
const SIZE = 4096, REPLACE = 1792;

// Large Address Aware = bit 0x20 of the COFF Characteristics (PE offset +22). Returns a copy with the bit set; throws on a non-PE or non-32-bit file.
export function setLaa(exe: Buffer): { buf: Buffer; was: boolean } {
  const pe = exe.length > 0x40 && exe.readUInt16LE(0) === 0x5a4d ? exe.readUInt32LE(0x3c) : -1;
  if (pe < 0 || pe + 26 > exe.length || exe.readUInt32LE(pe) !== 0x4550) throw new Error('not a PE file');
  if (exe.readUInt16LE(pe + 4) !== 0x14c) throw new Error('not a 32-bit (x86) exe: LAA does not apply');
  const ch = exe.readUInt16LE(pe + 22);
  if (ch & 0x20) return { buf: exe, was: true };
  const buf = Buffer.from(exe);
  buf.writeUInt16LE(ch | 0x20, pe + 22);
  return { buf, was: false };
}
export const hasLaa = (exe: Buffer) => { const pe = exe.readUInt32LE(0x3c); return (exe.readUInt16LE(pe + 22) & 0x20) !== 0; };

function installDir(): string {
  const cands: string[] = [];
  try {
    const o = execFileSync('reg', ['query', 'HKLM\\SOFTWARE\\WOW6432Node\\Sims\\The Sims 3 Create a World', '/v', 'Install Dir'], { timeout: 15000, encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] });
    const m = /Install Dir\s+REG_SZ\s+(.+)/.exec(o); if (m) cands.push(m[1].trim());
  } catch { /* not registered */ }
  for (const p of ['C:\\Program Files (x86)', 'C:\\Program Files', 'D:\\Program Files']) cands.push(join(p, 'Electronic Arts', 'The Sims 3 Create a World Tool'));
  const hit = cands.find(c => existsSync(join(c, 'CAW.exe')));
  if (!hit) throw new Error('CAW install not found: pass --from "<folder with CAW.exe>"');
  return hit;
}

const defaultTo = () => join(homedir(), 'Documents', 'Boundless Atlas', 'CAW-4096');
const fileList = (d: string) => readdirSync(d, { recursive: true, withFileTypes: true }).filter(e => e.isFile()).map(e => join(e.parentPath, e.name).slice(d.length + 1));

// Same file set and sizes (CAW.exe is compared by hash separately): cheap for 300 MB, no full hash of the resources.
function sameTree(src: string, dst: string): boolean {
  const a = fileList(src).sort(), b = fileList(dst).filter(f => f !== MANIFEST).sort();
  if (a.join('|') !== b.join('|')) return false;
  return a.every(f => f === 'CAW.exe' || statSync(join(src, f)).size === statSync(join(dst, f)).size);
}

type Man = { source: string; sourceSha256: string; patchedSha256: string; sizes: number[]; laa: boolean };

function verify(to: string): string {
  const exe = join(to, 'CAW.exe'), mp = join(to, MANIFEST);
  if (!existsSync(exe) || !existsSync(mp)) return `no patched copy at ${to}`;
  const m = JSON.parse(readFileSync(mp, 'utf8')) as Man, buf = readFileSync(exe);
  if (sha256(buf) !== m.patchedSha256) return 'CAW.exe differs from the manifest (patched hash)';
  const s = readSizeList(buf);
  if (s.state !== 'patched' || !s.sizes.includes(SIZE) || !s.sizes.includes(2048)) return `size list ${s.state} (${s.sizes.join(',')})`;
  if (!hasLaa(buf)) return 'Large Address Aware flag missing';
  if (sha256(unpatchSizeList(buf)) !== m.sourceSha256) return 'stock form of CAW.exe differs from the recorded source hash';
  return '';
}

function selfCheck(): void {
  let fails = 0;
  const t = (n: string, ok: boolean) => { if (!ok) { fails++; console.log(`FAIL ${n}`); } };
  const mk = (laa: boolean) => {
    const b = Buffer.alloc(SIZE_LIST_OFFSET + 64, 0xab);
    b.writeUInt16LE(0x5a4d, 0); b.writeUInt32LE(0x80, 0x3c); b.writeUInt32LE(0x4550, 0x80); b.writeUInt16LE(0x14c, 0x84); b.writeUInt16LE(laa ? 0x122 : 0x102, 0x96);
    STOCK_SIZES.forEach((s, i) => b.writeUInt32LE(s, SIZE_LIST_OFFSET + i * 4));
    return b;
  };
  const off = mk(false), r = setLaa(off);
  t('laa flips', !r.was && hasLaa(r.buf) && !hasLaa(off) && [...r.buf].filter((x, i) => x !== off[i]).length === 1);
  t('laa idempotent', setLaa(r.buf).was && setLaa(r.buf).buf === r.buf);
  t('laa already set', setLaa(mk(true)).was);
  const throws = (f: () => unknown) => { try { f(); return false; } catch { return true; } };
  const x64 = mk(false); x64.writeUInt16LE(0x8664, 0x84);
  t('laa refuses x64 and non-PE', throws(() => setLaa(x64)) && throws(() => setLaa(Buffer.alloc(200))));
  const p = patchSizeList(off, SIZE, REPLACE);
  t('patch 4096 keeps 2048', readSizeList(p).sizes.includes(4096) && readSizeList(p).sizes.includes(2048));
  const other = Buffer.from(off); other.writeUInt32LE(5, SIZE_LIST_OFFSET + 8);
  t('other build refused', throws(() => patchSizeList(other, SIZE, REPLACE)));
  t('undo gives stock', unpatchSizeList(p).equals(off));
  console.log(fails ? `self-check: ${fails} FAILED` : 'self-check: ok (caw-patch)');
  process.exit(fails ? 1 : 0);
}

function main(): void {
  const a = process.argv.slice(2), opt = (n: string) => { const i = a.indexOf(`--${n}`); return i >= 0 ? a[i + 1] : undefined; };
  const to = resolve(opt('to') ?? defaultTo());
  if (a.includes('--self-check')) return selfCheck();
  if (a.includes('--check')) { const w = verify(to); console.log(w ? `CAW-4096: ${w}` : `CAW-4096: ok (${to})`); process.exit(w ? 1 : 0); }
  if (a.includes('--undo')) {
    if (!existsSync(join(to, MANIFEST))) throw new Error(`${to} has no ${MANIFEST}: not our copy, nothing deleted`);
    rmSync(to, { recursive: true, force: true }); console.log(`deleted ${to}`); return;
  }
  const from = resolve(opt('from') ?? installDir());
  if (from.toLowerCase() === to.toLowerCase() || to.toLowerCase().startsWith(from.toLowerCase() + '\\')) throw new Error('target must be outside the install');
  const src = readFileSync(join(from, 'CAW.exe'));
  const srcSize = readSizeList(src);
  if (srcSize.state !== 'stock') throw new Error(`install CAW.exe size list is ${srcSize.state} (${srcSize.sizes.join(',')}): not the known build, refusing`);
  const dstExe = join(to, 'CAW.exe');
  const have = existsSync(dstExe) && existsSync(join(to, MANIFEST)) && sameTree(from, to) && sha256(unpatchSizeList(readFileSync(dstExe))) === sha256(src);
  if (!have) { rmSync(to, { recursive: true, force: true }); cpSync(from, to, { recursive: true }); console.log(`copied ${from} -> ${to}`); }
  else console.log('copy already present, matches the install');
  const { buf, was } = setLaa(patchSizeList(src, SIZE, REPLACE));
  writeFileSync(dstExe, buf);
  const man: Man = { source: from, sourceSha256: sha256(src), patchedSha256: sha256(buf), sizes: readSizeList(buf).sizes, laa: true };
  writeFileSync(join(to, MANIFEST), JSON.stringify(man, null, 2) + '\n');
  const w = verify(to); if (w) throw new Error(w);
  console.log(`sizes ${man.sizes.join(',')}; LAA ${was ? 'was set' : 'set now'}; source ${man.sourceSha256}; patched ${man.patchedSha256}\nstart: ${dstExe}`);
}

if (process.argv[1] && resolve(process.argv[1]) === import.meta.filename) main();
