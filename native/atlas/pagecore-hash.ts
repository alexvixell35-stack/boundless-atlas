// Prints the page-core hash both builds compile in (ATLAS_PAGECORE_HASH, docs/025 §3.3): FNV-1a 32 over pagecore.h
// with CRLF read as LF, so a checkout's line-end setting does not change it. Usage: node pagecore-hash.ts [file]
// Self-check: node pagecore-hash.ts --self-test
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

export function fnv1a(bytes: Uint8Array): number {
  let h = 0x811c9dc5;
  for (const b of bytes) h = Math.imul(h ^ b, 0x01000193) >>> 0;
  return h >>> 0;
}
const hex = (n: number) => '0x' + n.toString(16).toUpperCase().padStart(8, '0');

if (process.argv[2] === '--self-test') {
  const enc = new TextEncoder();
  const ok = fnv1a(enc.encode('a')) === 0xe40c292c && fnv1a(enc.encode('')) === 0x811c9dc5;
  console.log(ok ? 'pagecore-hash self-test: PASS' : 'pagecore-hash self-test: FAIL');
  process.exit(ok ? 0 : 1);
}
const file = process.argv[2] ?? join(dirname(fileURLToPath(import.meta.url)), 'pagecore.h');
const text = readFileSync(file, 'utf8').replace(/\r\n/g, '\n');
console.log(hex(fnv1a(new TextEncoder().encode(text))));
