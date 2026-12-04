// Log-format manifest: every atlas.log line format found in source, so a reworded line breaks at build time, not in a game run.
//   node tools/log-formats.ts [--root <atlas dir>] [--ref <git ref>] [--out <file>]     extract (default out <root>/log-formats.json)
//   node tools/log-formats.ts diff <old> <new> [--s3 <dir>] [--days 7] [--queue <name part>] [--unmatched] [--strict] [--all]
//        <old>/<new>: a manifest file, ref:<git ref> (extracted from git on the fly) or root:<dir>. Lists added / removed / changed
//        formats, then scans the s3 queues (main + worktrees touched in the last --days) for required extraAsi log rules that matched
//        an old format and match no new one. Prints; exits 1 only with --strict and a broken rule.
//   node tools/log-formats.ts --self-check
// Sources: native/atlas/*.cpp *.inl *.h (calls of the log wrappers in WRAPPERS), mods/atlas/src/*.cs (Say(...) calls and every
// "atlas:"-led string expression). Output { version, commit, built, counts, switches, formats: [{ id, file, line, kind, prefix, format, regex, partial?, gate? }] }
// (gate: conditions a native call needs, switches: globals read from the ini; see "gates" below).
// shortcut: a token-level scan, no C preprocessor or C# semantics; a new variadic log wrapper fails the build until WRAPPERS names it.
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, readdirSync, statSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import assert from 'node:assert';

// ---------- lexer (C, C++ and C# 5) ----------
type Tok = { t: 'id' | 'str' | 'chr' | 'num' | 'p'; v: string; line: number };

function unescape(s: string, i: number, out: string[]): number {   // s[i] is the char after the backslash; returns the next index
  const c = s[i];
  const simple: Record<string, string> = { n: '\n', r: '\r', t: '\t', '0': '\0', a: '\x07', b: '\b', f: '\f', v: '\v', '\\': '\\', '"': '"', "'": "'", '?': '?' };
  if (c === 'x') { let j = i + 1, h = ''; while (j < s.length && h.length < 2 && /[0-9a-fA-F]/.test(s[j])) h += s[j++]; out.push(String.fromCharCode(parseInt(h || '0', 16))); return j; }
  if (c === 'u' && /^[0-9a-fA-F]{4}$/.test(s.slice(i + 1, i + 5))) { out.push(String.fromCharCode(parseInt(s.slice(i + 1, i + 5), 16))); return i + 5; }
  out.push(c in simple ? simple[c] : c);
  return i + 1;
}

export function lex(src: string): Tok[] {
  const toks: Tok[] = [];
  let i = 0, line = 1;
  const n = src.length;
  while (i < n) {
    const c = src[i];
    if (c === '\n') { line++; i++; continue; }
    if (c === ' ' || c === '\t' || c === '\r') { i++; continue; }
    if (c === '/' && src[i + 1] === '/') { while (i < n && src[i] !== '\n') i++; continue; }
    if (c === '/' && src[i + 1] === '*') { i += 2; while (i < n && !(src[i] === '*' && src[i + 1] === '/')) { if (src[i] === '\n') line++; i++; } i += 2; continue; }
    if (c === '@' && src[i + 1] === '"') {   // C# verbatim string
      const start = line; let j = i + 2; const buf: string[] = [];
      while (j < n) { if (src[j] === '"') { if (src[j + 1] === '"') { buf.push('"'); j += 2; continue; } break; } if (src[j] === '\n') line++; buf.push(src[j++]); }
      toks.push({ t: 'str', v: buf.join(''), line: start }); i = j + 1; continue;
    }
    if (c === '"') {
      const start = line; let j = i + 1; const buf: string[] = [];
      while (j < n && src[j] !== '"' && src[j] !== '\n') { if (src[j] === '\\') j = unescape(src, j + 1, buf); else buf.push(src[j++]); }
      toks.push({ t: 'str', v: buf.join(''), line: start }); i = j + 1; continue;
    }
    if (c === "'") {
      let j = i + 1; const buf: string[] = [];
      while (j < n && src[j] !== "'" && src[j] !== '\n') { if (src[j] === '\\') j = unescape(src, j + 1, buf); else buf.push(src[j++]); }
      toks.push({ t: 'chr', v: buf.join(''), line }); i = j + 1; continue;
    }
    if (/[A-Za-z_]/.test(c)) {
      let j = i + 1; while (j < n && /\w/.test(src[j])) j++;
      const w = src.slice(i, j);
      if ((w === 'L' || w === 'u8' || w === 'u' || w === 'U') && src[j] === '"') { i = j; continue; }   // wide / prefixed literal
      toks.push({ t: 'id', v: w, line }); i = j; continue;
    }
    if (/[0-9]/.test(c)) { let j = i + 1; while (j < n && /[\w.]/.test(src[j])) j++; toks.push({ t: 'num', v: src.slice(i, j), line }); i = j; continue; }
    toks.push({ t: 'p', v: c, line }); i++;
  }
  return toks;
}

const OPEN = '([{', CLOSE = ')]}';
function matching(toks: Tok[], open: number): number {   // index of the closer of toks[open], or -1
  let d = 0;
  for (let i = open; i < toks.length; i++) {
    const t = toks[i]; if (t.t !== 'p') continue;
    if (OPEN.includes(t.v)) d++; else if (CLOSE.includes(t.v)) { d--; if (d === 0) return i; }
  }
  return -1;
}
function splitTop(toks: Tok[], sep: string): Tok[][] {
  const out: Tok[][] = [[]]; let d = 0;
  for (const t of toks) {
    if (t.t === 'p') { if (OPEN.includes(t.v)) d++; else if (CLOSE.includes(t.v)) d--; else if (d === 0 && t.v === sep) { out.push([]); continue; } }
    out[out.length - 1].push(t);
  }
  return out;
}
function topIndex(toks: Tok[], ch: string): number {
  let d = 0;
  for (let i = 0; i < toks.length; i++) { const t = toks[i]; if (t.t !== 'p') continue; if (OPEN.includes(t.v)) d++; else if (CLOSE.includes(t.v)) d--; else if (d === 0 && t.v === ch) return i; }
  return -1;
}
const NOT_A_TYPE = new Set(['return', 'else', 'new', 'case', 'throw', 'do', 'in', 'await', 'yield', 'goto', 'sizeof']);

type Call = { name: string; nameTok: Tok; args: Tok[][]; i: number; close: number; def: boolean };
// every `name(...)` for the given names; def = a definition or declaration (type before it, or a body after it)
export function findCalls(toks: Tok[], names: (n: string) => boolean): Call[] {
  const calls: Call[] = [];
  for (let i = 0; i + 1 < toks.length; i++) {
    const t = toks[i];
    if (t.t !== 'id' || !names(t.v) || toks[i + 1].v !== '(' || toks[i + 1].t !== 'p') continue;
    const close = matching(toks, i + 1);
    if (close < 0) continue;
    const prev = toks[i - 1], next = toks[close + 1];
    const def = (prev && prev.t === 'id' && !NOT_A_TYPE.has(prev.v)) || (next && next.t === 'p' && next.v === '{') || (next && next.v === '=' && toks[close + 2]?.v === '>');
    const inner = toks.slice(i + 2, close);
    calls.push({ name: t.v, nameTok: t, args: inner.length ? splitTop(inner, ',') : [], i, close, def: !!def });
  }
  return calls;
}

// ---------- segments: one line format as literal text and typed holes ----------
type Seg = { k: 'lit'; v: string } | { k: 'wild' | 'int' | 'uint' | 'hex' | 'float' | 'chr' | 'str'; v?: string } | { k: 'alt'; opts: string[] };

const reEsc = (s: string) => s.replace(/[.*+?^${}()|[\]\\\/]/g, '\\$&');
const HOLE_RE: Record<string, string> = { wild: '.*?', str: '.*?', int: '-?\\d+', uint: '\\d+', hex: '[0-9A-Fa-f]+', chr: '.', float: '-?(?:[\\d.]+(?:[eE][-+]?\\d+)?|1\\.#\\w+|nan(?:\\(\\w+\\))?|inf)' };
export function segRegex(segs: Seg[]): string {
  return '^' + segs.map(s => s.k === 'lit' ? reEsc(s.v) : s.k === 'alt' ? '(?:' + s.opts.map(reEsc).join('|') + ')' : HOLE_RE[s.k]).join('') + '$';
}
function segFormat(segs: Seg[], cfmt?: string): string {
  if (cfmt !== undefined) return cfmt;
  return segs.map(s => s.k === 'lit' ? s.v : s.k === 'alt' ? '{' + s.opts.join('|') + '}' : s.k === 'hex' ? '{' + (s.v ?? 'hex') + ':X}' : '{' + (s.v ?? s.k) + '}').join('');
}
export function segPrefix(segs: Seg[]): string { let p = ''; for (const s of segs) { if (s.k !== 'lit') break; p += s.v; } return p; }
const SAMPLE: Record<string, string[]> = { wild: ['x', '1', 'a b'], str: ['x', '1', 'a b'], int: ['0', '1', '123'], uint: ['0', '1', '123'], hex: ['0', '1F', '00FF00FF'], float: ['0', '1.5', '12.25'], chr: ['x', '1', 'a'] };
export function sampleLine(segs: Seg[], variant: number): string {
  return segs.map(s => s.k === 'lit' ? s.v : s.k === 'alt' ? s.opts[variant % s.opts.length] : SAMPLE[s.k][variant % 3]).join('');
}
const litText = (segs: Seg[]) => segs.map(s => s.k === 'lit' ? s.v : s.k === 'alt' ? s.opts[0] : '\0').join('');
function merge(segs: Seg[]): Seg[] { const o: Seg[] = []; for (const s of segs) { const l = o[o.length - 1]; if (s.k === 'lit' && l && l.k === 'lit') l.v += s.v; else o.push(s.k === 'lit' ? { k: 'lit', v: s.v } : s); } return o.filter(s => s.k !== 'lit' || s.v !== ''); }

// printf format text (\u0001 marks a hole the source did not give as a literal) to segments
export function parsePrintf(fmt: string): Seg[] {
  const segs: Seg[] = []; let i = 0;
  while (i < fmt.length) {
    const c = fmt[i];
    if (c === '\u0001') { segs.push({ k: 'wild', v: 'expr' }); i++; continue; }
    if (c !== '%') { segs.push({ k: 'lit', v: c }); i++; continue; }
    const m = /^%[-+ #0]*(?:\*|\d+)?(?:\.(?:\*|\d+))?(hh|h|ll|l|I64|I32|I|z|j|t|L|w)?([diuoxXfFeEgGaAcCsSpn%])/.exec(fmt.slice(i));
    if (!m) { segs.push({ k: 'lit', v: c }); i++; continue; }
    const t = m[2];
    if (t === '%') segs.push({ k: 'lit', v: '%' });
    else if (t === 'd' || t === 'i') segs.push({ k: 'int' });
    else if (t === 'u' || t === 'o') segs.push({ k: 'uint' });
    else if (t === 'x' || t === 'X' || t === 'p') segs.push({ k: 'hex' });
    else if ('fFeEgGaA'.includes(t)) segs.push({ k: 'float' });
    else if (t === 'c' || t === 'C') segs.push({ k: 'chr' });
    else if (t === 'n') { /* writes a count, prints nothing */ }
    else segs.push({ k: 'str' });
    i += m[0].length;
  }
  return merge(segs);
}

// ---------- extraction ----------
export type Entry = { id: string; file: string; line: number; kind: 'native' | 'managed'; prefix: string; format: string; regex: string; partial?: true; lines?: number[]; gate?: string[]; fn?: string[] };
export type Manifest = { version: 1; commit: string; built: string; counts: { native: number; managed: number; partial: number }; switches?: Record<string, Switch>; formats: Entry[] };

// native log wrappers: name -> { fmtArg: index of the format argument, pre: format text the wrapper puts before it }.
// Every file lists the wrappers it defines; an .inl takes the wrappers of the .cpp that includes it plus its own.
type W = { fmtArg: number; pre: string };
const W0: W = { fmtArg: 0, pre: '' };
const WRAPPERS: Record<string, Record<string, W>> = {
  'atlas.cpp': { Log: W0 }, 'fardesc.cpp': { FdLog: W0 }, 'freeze.cpp': { FzLog: W0 }, 'houseboat.cpp': { HbLog: W0 }, 'multiwindow.cpp': { MwLog: W0 },
  'seedsims.cpp': { SdLog: W0 }, 'pagedlots.cpp': { Log: W0 }, 'rings.cpp': { Log: W0 }, 'world8192.cpp': { Log: W0 },
  'heightpager.cpp': { LogRaw: W0, Log: { fmtArg: 0, pre: 'atlas:heights ' }, LogG: { fmtArg: 0, pre: 'atlas:hshape ' }, LOGKEY: { fmtArg: 1, pre: 'atlas:heights ' } },
  'longroute.cpp': { LogRaw: W0, Log: { fmtArg: 0, pre: 'atlas:longroute ' }, LOGKEY: { fmtArg: 1, pre: 'atlas:longroute ' } },
  'paintpager.cpp': { LogRaw: W0, Log: { fmtArg: 0, pre: 'atlas:paint ' }, LOGKEY: { fmtArg: 1, pre: 'atlas:paint ' } },
  'terrainpager.cpp': { LogRaw: W0, Log: { fmtArg: 0, pre: 'atlas:tiles ' }, LogKey: { fmtArg: 1, pre: 'atlas:tiles ' } },
  'oop.cpp': { Log: { fmtArg: 0, pre: 'atlas:oop ' }, LogKey: { fmtArg: 1, pre: 'atlas:oop ' }, StandDown: { fmtArg: 1, pre: '[Atlas] stood down: D%d: ' } },
  'physrebuild.cpp': { Line: W0, Log: { fmtArg: 0, pre: 'physics rebuild: ' } },
  'rebase.cpp': { Log: { fmtArg: 0, pre: 'atlas:rebase ' } },
  'selfscope.h': { AtlasLogVf: W0 },
  'predict.inl': { PsLog: { fmtArg: 0, pre: 'atlas:stream ' } },
  'loadera.inl': { LaLog: { fmtArg: 1, pre: 'atlas:loadA %s lot=0x%016I64X ' } },
};
const SNPRINTF: Record<string, number> = { _snprintf: 2, snprintf: 2, sprintf: 1, sprintf_s: 2, _snprintf_s: 3 };
const ALL_WRAPPER_NAMES = new Set(Object.values(WRAPPERS).flatMap(t => Object.keys(t)).concat(['AtlasLogV', 'LogV', 'LogP']));

export type Src = { list(dir: string, exts: string[]): string[]; read(rel: string): string; commit(): string };
export function fsSrc(root: string): Src {
  return {
    list: (dir, exts) => { const d = join(root, dir); return existsSync(d) ? readdirSync(d, { withFileTypes: true }).filter(e => e.isFile() && exts.some(x => e.name.endsWith(x))).map(e => `${dir}/${e.name}`).sort() : []; },
    read: rel => readFileSync(join(root, rel), 'utf8'),
    commit: () => {
      try {
        const h = execFileSync('git', ['-C', root, 'rev-parse', '--short', 'HEAD'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim();
        const dirty = execFileSync('git', ['-C', root, 'status', '--porcelain', '--untracked-files=no'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim();
        return h + (dirty ? '-dirty' : '');
      } catch { return 'unknown'; }
    },
  };
}
export function gitSrc(root: string, ref: string): Src {
  const git = (...a: string[]) => execFileSync('git', ['-C', root, ...a], { encoding: 'utf8', maxBuffer: 64 << 20, stdio: ['ignore', 'pipe', 'pipe'] });
  return {
    list: (dir, exts) => git('ls-tree', '--name-only', ref, dir + '/').split('\n').filter(f => f && exts.some(x => f.endsWith(x))).sort(),
    read: rel => git('show', `${ref}:${rel}`),
    commit: () => git('rev-parse', '--short', ref).trim(),
  };
}
export function memSrc(files: Record<string, string>, commit = 'test'): Src {
  return {
    list: (dir, exts) => Object.keys(files).filter(f => f.startsWith(dir + '/') && !f.slice(dir.length + 1).includes('/') && exts.some(x => f.endsWith(x))).sort(),
    read: rel => files[rel], commit: () => commit,
  };
}

const text = (toks: Tok[]) => toks.map((t, i) => (i && /\w$/.test(toks[i - 1].v) && /^\w/.test(t.v) ? ' ' : '') + (t.t === 'str' ? JSON.stringify(t.v) : t.v)).join('');
const short = (s: string) => (s.length > 40 ? s.slice(0, 37) + '...' : s);

// alternatives of an expression: a top-level `c ? a : b` is two lines
function branches(toks: Tok[]): Tok[][] {
  const q = topIndex(toks, '?');
  if (q < 0) return [toks];
  const rest = toks.slice(q + 1), c = topIndex(rest, ':');
  if (c < 0) return [toks];
  return [...branches(rest.slice(0, c)), ...branches(rest.slice(c + 1))];
}

// ---------- gates: what must hold for a native log call to run ----------
// gate = the conjuncts (text) of every enclosing `if (...)` / `while (...)` up to the function body, plus X for each early
// `if (!X || ...) return` in the blocks before the call. switches = globals assigned from GetPrivateProfileIntW. preflight
// (s3 tools/harness/preflight.ts) fails a required rule whose every matching format is gated off by the job's ini.
// shortcut: token-level, one function deep (a caller's gate is not seen), braceless nesting beyond one `if (c) Log(...)` missed.
function openBack(toks: Tok[], close: number): number {   // index of the opener of toks[close], or -1
  let d = 0;
  for (let i = close; i >= 0; i--) { const t = toks[i]; if (t.t !== 'p') continue; if (CLOSE.includes(t.v)) d++; else if (OPEN.includes(t.v)) { d--; if (d === 0) return i; } }
  return -1;
}
function splitOp(toks: Tok[], ch: string): Tok[][] {   // split at a top-level doubled op (&& or ||)
  const out: Tok[][] = [[]]; let d = 0;
  for (let i = 0; i < toks.length; i++) {
    const t = toks[i];
    if (t.t === 'p') { if (OPEN.includes(t.v)) d++; else if (CLOSE.includes(t.v)) d--; else if (d === 0 && t.v === ch && toks[i + 1]?.v === ch) { out.push([]); i++; continue; } }
    out[out.length - 1].push(t);
  }
  return out.filter(x => x.length);
}
const KEYWORDS = new Set(['if', 'while', 'for', 'switch', 'return', 'sizeof', 'catch', '__except', 'defined']);
const COND_KW = new Set(['if', 'while']), BLOCK_KW = new Set(['for', 'switch', 'catch', '__except', 'foreach', 'using', 'lock', 'fixed']);
export function gateOf(toks: Tok[], i: number): string[] {
  const out: string[] = [];
  const cond = (close: number): Tok[] | null => { const o = openBack(toks, close); return o > 0 && COND_KW.has(toks[o - 1].v) ? toks.slice(o + 1, close) : null; };
  if (toks[i - 1]?.v === ')') { const c = cond(i - 1); if (c) out.push(...splitOp(c, '&').map(text)); }   // if (c) Log(...)
  for (let k = i - 1, d = 0, labeled = false; k >= 0; k--) {   // labeled: a case / default label sits between: earlier returns may be jumped over
    const t = toks[k];
    if (t.t === 'p' && CLOSE.includes(t.v)) { d++; continue; }
    if (t.t === 'p' && OPEN.includes(t.v)) {
      if (d > 0) { d--; continue; }
      if (t.v !== '{') continue;                       // the call sits in an argument list: walk out
      labeled = false;
      const p = toks[k - 1];
      if (p?.v === ']') break;                         // lambda body
      if (p?.v !== ')') continue;                      // else, do, __try, plain block
      const o = openBack(toks, k - 1), kw = toks[o - 1];
      if (o <= 0 || !kw) break;
      if (COND_KW.has(kw.v)) out.push(...splitOp(toks.slice(o + 1, k - 1), '&').map(text));
      else if (!BLOCK_KW.has(kw.v)) break;             // function body: stop
      k = o; continue;
    }
    if (d === 0 && (t.v === 'case' || t.v === 'default')) labeled = true;
    if (d === 0 && !labeled && t.v === 'return' && toks[k - 1]?.v === ')') {   // if (!X || ...) return ...;  -> X (X a plain name)
      const c = cond(k - 1);
      if (c) for (const dj of splitOp(c, '|')) if (dj[0].v === '!' && /^[\w.]+$/.test(text(dj.slice(1)))) out.push(text(dj.slice(1)));
    }
  }
  return [...new Set(out)];
}
// selfCalls: functions a self-check calls right after setting the switch non-zero; a line logged in one of them can show up at
// boot whatever the ini says (s3 preflight: unknown, not off)
export type Switch = { section: string; key: string; def: number; ini: 'atlas' | 'ts3native'; cmp?: string; selfCalls?: string[] };
// name of the function around toks[i] ('' at file level; a lambda counts as its enclosing function)
export const fnOf = (toks: Tok[], i: number): string => fnAt(toks, i).name;
export function fnAt(toks: Tok[], i: number): { name: string; open: number } {
  for (let k = i - 1, d = 0; k >= 0; k--) {
    const t = toks[k];
    if (t.t !== 'p') continue;
    if (CLOSE.includes(t.v)) { d++; continue; }
    if (!OPEN.includes(t.v)) continue;
    if (d > 0) { d--; continue; }
    if (t.v !== '{' || toks[k - 1]?.v !== ')') continue;
    const o = openBack(toks, k - 1), kw = toks[o - 1];
    if (kw?.t === 'id' && !COND_KW.has(kw.v) && !BLOCK_KW.has(kw.v)) return { name: kw.v, open: k };
    if (o > 0) k = o;
  }
  return { name: '', open: -1 };
}
// g_x = ... GetPrivateProfileIntW(L"Sec", L"Key", def, ini) [== n | != n | > n | >= n] ...;  a second ini source or a set to a
// value other than 0 / false / a plain local (a restore) makes the switch unknown (left out). Sets inside self-check code
// (a *check* file or a function named *Check* / *Test*) are scaffolding and do not count.
export function switchesOf(toksOf: Map<string, Tok[]>): Record<string, Switch> {
  const sw: Record<string, Switch | null> = {}, self: Record<string, Set<string>> = {};
  for (const [file, toks] of toksOf) for (let i = 1; i + 1 < toks.length; i++) {
    const t = toks[i];
    if (t.t !== 'id' || !/^g_\w+$/.test(t.v) || toks[i + 1].v !== '=' || toks[i + 2]?.v === '=' || '=!<>&|+-*/.'.includes(toks[i - 1].v)) continue;
    let j = i + 2, d = 0; for (; j < toks.length; j++) { const x = toks[j]; if (x.t !== 'p') continue; if (OPEN.includes(x.v)) d++; else if (CLOSE.includes(x.v)) { if (d === 0) break; d--; } else if (d === 0 && (x.v === ';' || x.v === ',')) break; }
    const rhs = toks.slice(i + 2, j), call = findCalls(rhs, n => n === 'GetPrivateProfileIntW')[0];
    const fa = !call ? fnAt(toks, i) : null;
    if (fa && (/check/i.test(file) || /check|test/i.test(fa.name))) {
      if (!(rhs.length === 1 && /^(0|false|NULL)$/.test(rhs[0].v)) && fa.open >= 0) {   // a self-check that sets g_quiet = 1 writes no lines but its own "self-check" ones
        const body = toks.slice(fa.open, matching(toks, fa.open));
        if (!body.some((x, n) => x.v === 'g_quiet' && body[n + 1]?.v === '=' && body[n + 2]?.v === '1')) for (const c of findCalls(body, n => !KEYWORDS.has(n))) if (!c.def) (self[t.v] ??= new Set()).add(c.name);
      }
      continue;
    }
    if (!call) { if (!(rhs.length === 1 && (/^(0|false|NULL)$/.test(rhs[0].v) || (rhs[0].t === 'id' && !/^g_/.test(rhs[0].v) && !/^(1|true)$/.test(rhs[0].v))))) sw[t.v] = null; continue; }
    const [s, k, df, ini] = call.args;
    if (s?.length !== 1 || s[0].t !== 'str' || k?.length !== 1 || k[0].t !== 'str') { sw[t.v] = null; continue; }
    const before = text(rhs.slice(0, call.i)).replace(/^\(\w+\)$/, ''), after = text(rhs.slice(call.close + 1));
    const def = Number(text(df ?? []));
    const cmp = before !== '' ? null : /^(==|!=|>=|<=|>|<)-?\d+$/.test(after) ? after : after === '' ? '' : null;
    const cur: Switch | null = cmp === null || !Number.isFinite(def) ? null : { section: s[0].v, key: k[0].v, def, ini: /s3ini/i.test(text(ini ?? [])) ? 'ts3native' : 'atlas', ...(cmp ? { cmp } : {}) };
    const old = sw[t.v];
    sw[t.v] = old === undefined ? cur : old && cur && JSON.stringify(old) === JSON.stringify(cur) ? old : null;
  }
  const out: Record<string, Switch> = {};
  for (const [k, v] of Object.entries(sw).sort(([a], [b]) => a.localeCompare(b))) if (v) out[k] = self[k] ? { ...v, selfCalls: [...self[k]].sort() } : v;
  return out;
}

function nativeSegs(fmtToks: Tok[], pre: string): { segs: Seg[]; cfmt: string; partial: boolean } | null {
  if (!fmtToks.some(t => t.t === 'str')) return null;
  let s = pre, partial = false, hole = false;
  for (const t of fmtToks) { if (t.t === 'str') { s += t.v; hole = false; } else if (!hole) { s += '\u0001'; partial = true; hole = true; } }
  return { segs: parsePrintf(s), cfmt: s.replace(/\u0001/g, '%s'), partial };
}

// C# expression to segments
function csPieces(toks: Tok[]): { segs: Seg[]; partial: boolean } {
  const segs: Seg[] = []; let partial = false;
  const wild = (ts: Tok[]) => { segs.push({ k: 'wild', v: short(text(ts)) }); partial = true; };
  for (const op of splitTop(toks, '+')) {
    if (!op.length) continue;
    if (op.length === 1 && (op[0].t === 'str' || op[0].t === 'chr' || op[0].t === 'num')) { segs.push({ k: 'lit', v: op[0].v }); continue; }
    if (op[0].v === '(' && matching(op, 0) === op.length - 1) {
      const inner = op.slice(1, -1), br = branches(inner);
      if (br.length > 1 && br.every(b => b.length === 1 && b[0].t === 'str')) { segs.push({ k: 'alt', opts: br.map(b => b[0].v) }); continue; }
      if (br.length === 1 && topIndex(inner, '+') >= 0) { const r = csPieces(inner); segs.push(...r.segs); partial = partial || r.partial; continue; }
    }
    const fi = op.findIndex((t, i) => t.v === 'Format' && op[i - 1]?.v === '.' && /^(string|String)$/.test(op[i - 2]?.v ?? ''));
    if (fi >= 2 && op[fi + 1]?.v === '(' && matching(op, fi + 1) === op.length - 1) {
      const args = splitTop(op.slice(fi + 2, -1), ',');
      if (args[0].length === 1 && args[0][0].t === 'str') {
        const re = /\{(\d+)(?:,-?\d+)?(?::([^}]*))?\}/g; const f = args[0][0].v; let last = 0, m: RegExpExecArray | null;
        while ((m = re.exec(f))) {
          if (m.index > last) segs.push({ k: 'lit', v: f.slice(last, m.index) });
          const a = args[1 + Number(m[1])] ?? [];
          segs.push(/^[Xx]\d*$/.test(m[2] ?? '') ? { k: 'hex', v: short(text(a)) } : { k: 'wild', v: short(text(a)) }); last = m.index + m[0].length;
        }
        if (last < f.length) segs.push({ k: 'lit', v: f.slice(last) });
        continue;
      }
    }
    const n = op.length;
    if (n >= 6 && op[n - 1].v === ')' && op[n - 2].t === 'str' && op[n - 3].v === '(' && op[n - 4].v === 'ToString' && op[n - 5].v === '.') {
      const f = op[n - 2].v;
      if (/^[Xx]\d*$/.test(f)) { segs.push({ k: 'hex', v: short(text(op.slice(0, n - 5))) }); partial = true; continue; }
      if (/^[FfNnDdGg]\d*$/.test(f)) { segs.push({ k: 'float', v: short(text(op.slice(0, n - 5))) }); partial = true; continue; }
    }
    wild(op);
  }
  return { segs: merge(segs), partial };
}

function mkEntry(file: string, line: number, kind: 'native' | 'managed', segs: Seg[], cfmt: string | undefined, partial: boolean): Entry {
  const format = segFormat(segs, cfmt);
  const e: Entry = { id: `${file}#${createHash('sha1').update(format).digest('hex').slice(0, 8)}`, file, line, kind, prefix: segPrefix(segs), format, regex: segRegex(segs) };
  if (partial) e.partial = true;
  return e;
}

export function extract(src: Src): Manifest {
  const raw: Entry[] = [];
  const nativeFiles = src.list('native/atlas', ['.cpp', '.inl', '.h']);
  const toksOf = new Map<string, Tok[]>();
  for (const f of nativeFiles) toksOf.set(f, lex(src.read(f)));
  // includer of each .inl / .h
  const includer = new Map<string, string>();
  for (const f of nativeFiles) {
    const t = toksOf.get(f)!;
    for (let i = 0; i + 2 < t.length; i++) if (t[i].v === '#' && t[i + 1].v === 'include' && t[i + 2].t === 'str' && !includer.has(t[i + 2].v)) includer.set(t[i + 2].v, f.split('/').pop()!);
  }
  const tableFor = (f: string): Record<string, W> => {
    const base = f.split('/').pop()!; const own = WRAPPERS[base] ?? {};
    let inc = includer.get(base), up: Record<string, W> = {}; const seen = new Set<string>();
    while (inc && !seen.has(inc)) { seen.add(inc); up = { ...(WRAPPERS[inc] ?? {}), ...up }; inc = includer.get(inc); }
    return { ...up, ...own };
  };
  for (const f of nativeFiles) {
    const toks = toksOf.get(f)!, table = tableFor(f), base = f.split('/').pop()!;
    // guard: a variadic function that writes to the log but is not in WRAPPERS
    for (const c of findCalls(toks, () => true)) {
      if (!c.def || toks[c.close + 1]?.v !== '{' || table[c.name]) continue;
      const last = c.args[c.args.length - 1];
      if (!last || last.length !== 3 || last.some(t => t.v !== '.')) continue;
      const end = matching(toks, c.close + 1);
      if (toks.slice(c.close + 1, end).some(t => t.t === 'id' && ALL_WRAPPER_NAMES.has(t.v))) throw new Error(`${f}:${c.nameTok.line}: ${c.name}(...) is a variadic log wrapper that WRAPPERS in tools/log-formats.ts does not list: add it with its prefix`);
    }
    for (const c of findCalls(toks, n => n in table || n in SNPRINTF)) {
      if (c.def) continue;
      const w = table[c.name];
      let fmtArg: Tok[] | undefined, pre = '';
      if (w) { fmtArg = c.args[w.fmtArg]; pre = w.pre; }
      else { fmtArg = c.args[SNPRINTF[c.name]]; if (!fmtArg || fmtArg.length !== 1 || fmtArg[0].t !== 'str' || !fmtArg[0].v.startsWith('atlas:')) continue; }
      if (!fmtArg || !fmtArg.length) continue;
      if (base === 'loadera.inl' && c.name === 'LaLog' && c.args[0]?.length === 1 && c.args[0][0].t === 'str') pre = pre.replace('%s', c.args[0][0].v);
      const gate = gateOf(toks, c.i);
      for (const b of branches(fmtArg)) {
        const r = nativeSegs(b, pre);
        if (!r) continue;
        if (!w && /^atlas:%s$/.test(r.cfmt)) continue;
        if (r.cfmt === '%s' || r.cfmt === '') continue;                        // a bare pass-through carries no format
        const partial = r.partial || (!!w && r.cfmt === pre + '%s' && !!pre);   // prefix plus a pre-built line: only the prefix is known
        const e = mkEntry(f, c.nameTok.line, 'native', r.segs, r.cfmt, partial); e.gate = gate; if (gate.length) e.fn = [fnOf(toks, c.i)]; raw.push(e);
      }
    }
  }
  const csFiles = src.list('mods/atlas/src', ['.cs']);
  for (const f of csFiles) {
    const toks = lex(src.read(f)), covered: [number, number][] = [];
    const add = (line: number, ex: Tok[]) => {
      for (const b of branches(ex)) {
        if (!b.some(t => t.t === 'str')) continue;
        const r = csPieces(b);
        raw.push(mkEntry(f, line, 'managed', r.segs, undefined, r.partial));
      }
    };
    for (const c of findCalls(toks, n => n === 'Say')) {
      if (c.def) continue;
      covered.push([c.i, c.close]);
      if (f.endsWith('/ReaderGame.cs') && c.args.length === 3) {   // Say(code, lot, text): "atlas:reader <code> lot=0x<hex> <text>"
        const code = csPieces(c.args[0]), body = csPieces(c.args[2]);
        const segs = merge([{ k: 'lit', v: 'atlas:reader ' }, ...code.segs, { k: 'lit', v: ' lot=0x' }, { k: 'hex', v: 'lot' }, { k: 'lit', v: ' ' }, ...body.segs] as Seg[]);
        raw.push(mkEntry(f, c.nameTok.line, 'managed', segs, undefined, true));
        continue;
      }
      if (c.args.length !== 1) continue;
      add(c.nameTok.line, c.args[0]);
    }
    // "atlas:" lines built outside a Say call (a line variable, a returned result): the literal starts the expression
    for (let i = 0; i < toks.length; i++) {
      const t = toks[i];
      if (t.t !== 'str' || !t.v.startsWith('atlas:') || covered.some(([a, b]) => i > a && i < b)) continue;
      const p = toks[i - 1], pp = toks[i - 2];
      if (!p || !((p.v === '=' && !(pp && '=!<>'.includes(pp.v))) || p.v === 'return' || p.v === '?' || (p.v === ':' && pp?.v !== ':'))) continue;
      let j = i, d = 0; const ex: Tok[] = [];
      for (; j < toks.length; j++) {
        const x = toks[j];
        if (x.t === 'p') {
          if (OPEN.includes(x.v)) d++;
          else if (CLOSE.includes(x.v)) { if (d === 0) break; d--; }
          else if (d === 0 && (x.v === ';' || x.v === ',' || x.v === '?' || x.v === ':')) break;
        }
        ex.push(x);
      }
      add(t.line, ex);
    }
  }
  // dedupe: same file and format = one entry, every line kept
  const byId = new Map<string, Entry>();
  for (const e of raw) { const o = byId.get(e.id); if (!o) byId.set(e.id, e); else { (o.lines ??= [o.line]).push(e.line); if (!e.partial) delete o.partial; o.gate = (o.gate ?? []).filter(x => (e.gate ?? []).includes(x)); o.fn = [...new Set([...(o.fn ?? []), ...(e.fn ?? [])])]; } }   // gate: what every site needs
  const formats = [...byId.values()].sort((a, b) => a.file.localeCompare(b.file) || a.line - b.line);
  for (const e of formats) { if (e.lines) { e.lines.sort((a, b) => a - b); e.line = e.lines[0]; } if (!e.gate?.length) { delete e.gate; delete e.fn; } }
  const counts = { native: formats.filter(e => e.kind === 'native').length, managed: formats.filter(e => e.kind === 'managed').length, partial: formats.filter(e => e.partial).length };
  if (!counts.native || !counts.managed) throw new Error(`log-formats: extraction found ${counts.native} native and ${counts.managed} managed formats; both must be above 0 (is the source tree complete?)`);
  return { version: 1, commit: src.commit(), built: new Date().toISOString(), counts, switches: switchesOf(toksOf), formats };
}

// ---------- diff ----------
const words = (f: string) => new Set(f.replace(/\{[^}]*\}|%[-+ #0-9.*]*\w*/g, ' ').split(/[^A-Za-z0-9:_-]+/).filter(Boolean));
function sim(a: Entry, b: Entry): number {
  const x = words(a.format), y = words(b.format); if (!x.size || !y.size) return 0;
  let n = 0; for (const w of x) if (y.has(w)) n++;
  return n / (x.size + y.size - n);
}
export type Diff = { added: Entry[]; removed: Entry[]; changed: { old: Entry; new: Entry }[] };
export function diffManifests(a: Manifest, b: Manifest): Diff {
  const ids = new Set(a.formats.map(e => e.id)), nids = new Set(b.formats.map(e => e.id));
  const removed = a.formats.filter(e => !nids.has(e.id)), added = b.formats.filter(e => !ids.has(e.id));
  const changed: Diff['changed'] = [];
  const pairs: [number, number, number][] = [];
  removed.forEach((r, i) => added.forEach((n, j) => { if (r.file === n.file && r.kind === n.kind) { const s = sim(r, n); if (s >= 0.5) pairs.push([s, i, j]); } }));
  pairs.sort((p, q) => q[0] - p[0]);
  const ur = new Set<number>(), ua = new Set<number>();
  for (const [, i, j] of pairs) if (!ur.has(i) && !ua.has(j)) { ur.add(i); ua.add(j); changed.push({ old: removed[i], new: added[j] }); }
  return { added: added.filter((_, j) => !ua.has(j)), removed: removed.filter((_, i) => !ur.has(i)), changed };
}

// literal runs a rule regex needs, longest first (escapes decoded; classes, groups and quantified chars break a run)
export function anchors(rule: string): string[] {
  const runs: string[] = []; let cur = '';
  const brk = () => { if (cur) runs.push(cur); cur = ''; };
  for (let i = 0; i < rule.length; i++) {
    const c = rule[i];
    if (c === '\\') { const x = rule[++i]; if (x && '.()[]{}|*+?^$\\/-:;,= %'.includes(x)) cur += x; else brk(); continue; }
    if (c === '[') { brk(); while (i < rule.length && rule[i] !== ']') { if (rule[i] === '\\') i++; i++; } continue; }
    if (c === '{') { cur = cur.slice(0, -1); brk(); while (i < rule.length && rule[i] !== '}') i++; continue; }
    if (c === '*' || c === '?') { cur = cur.slice(0, -1); brk(); continue; }
    if (c === '+') { brk(); continue; }
    if ('()|^$.'.includes(c)) { brk(); continue; }
    cur += c;
  }
  brk();
  return runs.sort((a, b) => b.length - a.length);
}
export const anchor = (rule: string) => anchors(rule)[0] ?? '';
// a plausible line for a rule: classes and \d become "0", ".*" and optional atoms vanish, the first alternative wins
export function witness(rule: string): string {
  let out = '', i = 0;
  const atoms: number[] = [];   // start offsets in out of the atoms emitted so far
  const drop = () => { out = out.slice(0, atoms.pop() ?? out.length); };
  while (i < rule.length) {
    const c = rule[i], at = out.length;
    if (c === '^' || c === '$') { i++; continue; }
    if (c === '\\') { const x = rule[i + 1] ?? ''; out += /[dDwW]/.test(x) ? '0' : /[sS]/.test(x) ? ' ' : /[bB]/.test(x) ? '' : x; atoms.push(at); i += 2; continue; }
    if (c === '[') {
      let j = i + 1; while (j < rule.length && rule[j] !== ']') { if (rule[j] === '\\') j++; j++; }
      const body = rule.slice(i + 1, j);
      out += body.includes('\\d') || body.includes('0-9') ? '0' : (body.startsWith('^') ? body.slice(1) : body)[0] ?? 'x';
      atoms.push(at); i = j + 1; continue;
    }
    if (c === '(') { i += rule.startsWith('(?:', i) ? 3 : 1; continue; }
    if (c === ')') { i++; continue; }
    if (c === '|') { let d = 0; while (i < rule.length && !(rule[i] === ')' && d === 0)) { if (rule[i] === '\\') i++; else if (rule[i] === '(') d++; else if (rule[i] === ')') d--; i++; } continue; }
    if (c === '*' || c === '?') { drop(); i += rule[i + 1] === '?' ? 2 : 1; continue; }
    if (c === '+') { i += rule[i + 1] === '?' ? 2 : 1; continue; }
    if (c === '{') { const m = /^\{(\d+)(?:,\d*)?\}/.exec(rule.slice(i)); if (m && m[1] === '0') drop(); i += m ? m[0].length : 1; continue; }
    if (c === '.') { out += 'x'; atoms.push(at); i++; continue; }
    out += c; atoms.push(at); i++;
  }
  return out;
}

// does a queue log rule (JS regex source) match a format? Sample lines first (numeric holes take the numbers the rule itself
// names, uniformly or in order, so "G map sites 5/5" fits "%d/%d"); then the longest literal run of the rule inside the format's
// own text; then, for a format with free-text holes, the rule's witness line put in the holes (some literal run must still be in the format)
const ruleNums = (rule: string) => [...new Set(rule.replace(/\[[^\]]*\]/g, ' ').replace(/\{\d+(?:,\d*)?\}/g, ' ').replace(/\\./g, ' ').match(/\d+/g) ?? [])].slice(0, 8);
const NUMERIC = ['int', 'uint', 'float', 'hex'];
function numSample(segs: Seg[], nums: string[], shift: number): string {
  let i = 0;
  return segs.map(s => s.k === 'lit' ? s.v : s.k === 'alt' ? s.opts[0] : NUMERIC.includes(s.k) ? nums[(i++ + shift) % nums.length] : SAMPLE[s.k][0]).join('');
}
export function ruleMatches(rule: string, segs: Seg[]): boolean {
  let re: RegExp; try { re = new RegExp(rule); } catch { return false; }
  for (let v = 0; v < 3; v++) if (re.test(sampleLine(segs, v))) return true;
  if (segs.some(s => NUMERIC.includes(s.k))) {
    const nums = ruleNums(rule);
    if (nums.length) {
      for (const n of nums) if (re.test(numSample(segs, [n], 0))) return true;
      if (nums.length > 1) for (let k = 0; k < nums.length; k++) if (re.test(numSample(segs, nums, k))) return true;
    }
  }
  // literal runs of the rule (digit runs fuzzy: a hole prints any number) found in the format's own text; a run longer than 24 chars
  // counts when its first 24 chars are there and a hole follows (the hole may carry the rest)
  const lit = segs.map(x => x.k === 'lit' ? x.v : x.k === 'alt' ? x.opts[0] : NUMERIC.includes(x.k) ? '0' : '\u0000').join(''), as = anchors(rule).filter(x => x.length >= 8);
  const hit = (x: string) => new RegExp(reEsc(x).replace(/\d+/g, '\\d+')).test(lit);
  const holes = segs.some(x => x.k !== 'lit');
  if (as.some(x => hit(x) || (holes && x.length > 24 && hit(x.slice(0, 24))))) return true;
  if (as.length && segs.some(x => x.k === 'wild' || x.k === 'str')) {
    const w = witness(rule);   // a free-text hole can carry the rest of a run the format splits (a constant, a ternary)
    const lead = as.some(x => hit(x.slice(0, 12)));
    if (lead && re.test(segs.map(x => x.k === 'lit' ? x.v : x.k === 'wild' || x.k === 'str' ? w : x.k === 'alt' ? x.opts[0] : '0').join(''))) return true;
  }
  return false;
}
// segments back from a manifest entry (native formats re-parse; managed formats carry {expr} holes)
export function segsOf(e: Entry): Seg[] {
  if (e.kind === 'native') return parsePrintf(e.format.replace(/%s/g, e.partial ? '\u0001' : '%s'));
  const segs: Seg[] = []; const re = /\{([^{}]*)\}/g; let last = 0, m: RegExpExecArray | null;
  while ((m = re.exec(e.format))) {
    if (m.index > last) segs.push({ k: 'lit', v: e.format.slice(last, m.index) });
    const inner = m[1];
    if (inner.includes('|')) segs.push({ k: 'alt', opts: inner.split('|') }); else if (inner.endsWith(':X')) segs.push({ k: 'hex' }); else segs.push({ k: 'wild' });
    last = m.index + m[0].length;
  }
  if (last < e.format.length) segs.push({ k: 'lit', v: e.format.slice(last) });
  return merge(segs);
}

export type Rule = { queue: string; path: string; job: string; rule: string; min: number; asi: string };
export function collectRules(s3: string, days: number, now = Date.now(), queue?: string): Rule[] {
  const dirs: { dir: string; fresh: boolean }[] = [{ dir: join(s3, 'tools', 'harness', 'queues'), fresh: false }];
  const wt = join(s3, '.claude', 'worktrees');
  if (existsSync(wt)) for (const w of readdirSync(wt)) dirs.push({ dir: join(wt, w, 'tools', 'harness', 'queues'), fresh: true });
  const out: Rule[] = [], seen = new Set<string>();
  for (const { dir, fresh } of dirs) {
    if (!existsSync(dir)) continue;
    for (const f of readdirSync(dir)) {
      if (!f.endsWith('.json') || (queue && !f.includes(queue))) continue;
      const p = join(dir, f);
      try {
        if (fresh && now - statSync(p).mtimeMs > days * 86400000) continue;
        const s = readFileSync(p, 'utf8'); if (!s.includes('extraAsi')) continue;
        const d = JSON.parse(s);
        for (const j of Array.isArray(d.jobs) ? d.jobs : []) {
          const x = j?.extraAsi; if (!x || !/atlas/i.test(String(x.asi ?? '')) || !x.logRequire) continue;
          for (const [rule, min] of Object.entries<number>(x.logRequire)) {
            if (!(min > 0)) continue;
            const key = `${f}\0${j.id}\0${rule}`; if (seen.has(key)) continue; seen.add(key);
            out.push({ queue: f, path: p, job: String(j.id), rule, min, asi: String(x.asi) });
          }
        }
      } catch { /* unreadable or half-written queue: skip */ }
    }
  }
  return out;
}
export function classifyRules(rules: Rule[], oldM: Manifest, newM: Manifest): { broken: { rule: Rule; matched: Entry[] }[]; dead: Rule[] } {
  const os = oldM.formats.map(e => ({ e, s: segsOf(e) })), ns = newM.formats.map(e => ({ e, s: segsOf(e) }));
  const cache = new Map<string, { matched: Entry[]; ok: boolean; dead: boolean }>(), broken: { rule: Rule; matched: Entry[] }[] = [], dead: Rule[] = [];
  for (const r of rules) {
    let c = cache.get(r.rule);
    if (!c) {
      const matched = os.filter(x => ruleMatches(r.rule, x.s)).map(x => x.e), inNew = ns.some(x => ruleMatches(r.rule, x.s));
      c = { matched, ok: matched.length === 0 || inNew, dead: matched.length === 0 && !inNew }; cache.set(r.rule, c);
    }
    if (!c.ok) broken.push({ rule: r, matched: c.matched }); else if (c.dead) dead.push(r);
  }
  return { broken, dead };
}
export const brokenRules = (rules: Rule[], o: Manifest, n: Manifest) => classifyRules(rules, o, n).broken;

export function loadManifest(spec: string, root: string): Manifest {
  if (spec.startsWith('ref:')) return extract(gitSrc(root, spec.slice(4)));
  if (spec.startsWith('root:')) return extract(fsSrc(spec.slice(5)));
  return JSON.parse(readFileSync(spec, 'utf8'));
}

export function s3Root(root: string, env: NodeJS.ProcessEnv = process.env): string {
  const r = resolve(env.S3M_ROOT ?? join(root, '..', 'sims-3-modernization'));
  if (!existsSync(r)) throw new Error(`s3 repo not found at ${r}: set S3M_ROOT or pass --s3`);
  return r;
}

export function report(oldM: Manifest, newM: Manifest, o: { s3?: string; days: number; all: boolean; unmatched?: boolean; queue?: string; log?: (s: string) => void }): { diff: Diff; broken: { rule: Rule; matched: Entry[] }[] } {
  const log = o.log ?? console.log;
  const d = diffManifests(oldM, newM), cap = o.all ? 1e9 : 25;
  log(`log formats: old ${oldM.commit} (${oldM.formats.length}) -> new ${newM.commit} (${newM.formats.length}): +${d.added.length} added, -${d.removed.length} removed, ~${d.changed.length} changed`);
  const sec = (title: string, xs: string[]) => { if (xs.length) { log(`  ${title}:`); xs.slice(0, cap).forEach(x => log('    ' + x)); if (xs.length > cap) log(`    ... ${xs.length - cap} more (--all)`); } };
  sec('changed', d.changed.map(c => `${c.new.file}:${c.new.line}\n      was ${c.old.format}\n      now ${c.new.format}`));
  sec('removed', d.removed.map(e => `${e.file}:${e.line} ${e.format}`));
  sec('added', d.added.map(e => `${e.file}:${e.line} ${e.format}`));
  let broken: { rule: Rule; matched: Entry[] }[] = [];
  if (o.s3) {
    const rules = collectRules(o.s3, o.days, Date.now(), o.queue);
    const cl = classifyRules(rules, oldM, newM);
    broken = cl.broken;
    log(`queue rules: ${rules.length} required extraAsi log rules scanned, ${broken.length} break with the new formats`);
    const byQ = new Map<string, { rule: string; jobs: string[]; was: string }>();
    for (const b of broken) { const k = b.rule.queue + '\0' + b.rule.rule; const x = byQ.get(k) ?? { rule: b.rule.rule, jobs: [], was: b.matched[0]?.format ?? '' }; x.jobs.push(b.rule.job); byQ.set(k, x); }
    const lines = [...byQ].map(([k, x]) => `queue ${k.split('\0')[0]} job ${[...new Set(x.jobs)].join(',')} rule ${JSON.stringify(x.rule)} breaks with this build (matched old: ${x.was})`);
    lines.slice(0, cap).forEach(l => log('  ' + l));
    if (lines.length > cap) log(`  ... ${lines.length - cap} more (--all)`);
    if (o.unmatched) {
      const dq = new Map<string, Set<string>>();
      for (const r of cl.dead) { if (!dq.has(r.rule)) dq.set(r.rule, new Set()); dq.get(r.rule)!.add(r.queue + ' job ' + r.job); }
      log(`  rules that match no format in either build: ${dq.size} (a line built at run time, such as a pass-through RESULT line, also lands here)`);
      [...dq].slice(0, cap).forEach(([rule, q]) => log(`    ${JSON.stringify(rule)}  [${[...q].slice(0, 2).join('; ')}${q.size > 2 ? `; +${q.size - 2}` : ''}]`));
      if (dq.size > cap) log(`    ... ${dq.size - cap} more (--all)`);
    }
  }
  return { diff: d, broken };
}

// ---------- self-check ----------
function selfCheck(): void {
  const cpp = `
static void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }
void f() {
  Log("physics root: %g -> %d m at 0x%08X, %s", 1.0f, 2, 3, "x");   // a comment Log("not this %d")
  Log("long "
      "line %lu of %I64u (%.2f%%)", 1, 2, 3.0);
  if (a) Log(ok ? "yes %d" : "no %s", 1); else Log("%s", s);
  Log("tag" PRIx64 " v%d", 1);
  _snprintf(b, sizeof b, "atlas:snap %d", 1); Log("%s", b);
  strcmp(x, "atlas:never %d");
}
`;
  const inl = `static void PsLog(const char* fmt, ...) { Log("atlas:stream %s", m); }\nvoid g() { PsLog("ahead %d", 1); }\n`;
  const cs = `
class A {
  static void Say(string line) { Native.Log(line); }
  void M() {
    Say("atlas:seed RESEED world=" + sWorld + " lot=0x" + id.ToString("X16") + " n=" + (n > 1 ? "many" : "one") + ", " + 'c');
    Say("hub: plain literal");
    Say(string.Format("atlas:fmt {0} and {1:X}", a, b));
    string line = "atlas:freeze RESULT " + (ok ? "PASS" : "FAIL") + " sim " + id;
    return a == "atlas:cmp" ? r : "atlas:ret " + r;
    if (r.StartsWith("atlas:freeze RESULT PASS")) { }
    Say("Rd cost: in-window " + t + " ms, black layer " + (black ? x + " ms" : "0 ms") + ", registry " + reg);
    Say(line);
  }
}`;
  const files = { 'native/atlas/atlas.cpp': cpp, 'native/atlas/predict.inl': inl, 'native/atlas/pagedlots.cpp': '#include "predict.inl"\nstatic void Log(const char* fmt, ...) { AtlasLogV(fmt, a); }\n', 'mods/atlas/src/A.cs': cs };
  const m = extract(memSrc(files));
  const by = (s: string) => m.formats.find(e => e.format === s);
  // native
  assert.ok(!m.formats.some(e => /not this|never/.test(e.format)), 'comments and compares are not formats');
  assert.ok(!m.formats.some(e => e.file.endsWith('atlas.cpp') && e.format === '%s'));
  const phys = by('physics root: %g -> %d m at 0x%08X, %s')!;
  assert.ok(phys && phys.kind === 'native' && !phys.partial && phys.prefix === 'physics root: ');
  assert.ok(new RegExp(phys.regex).test('physics root: 4096 -> -3 m at 0x006E8341, hello world'));
  assert.ok(new RegExp(phys.regex).test('physics root: 1.5e+06 -> 4096 m at 0x00A1B2C3, x'));
  assert.ok(!new RegExp(phys.regex).test('physics root: 4096 -> x m at 0x1, y'));
  const lng = by('long line %lu of %I64u (%.2f%%)')!;
  assert.ok(lng && new RegExp(lng.regex).test('long line 5 of 66 (0.25%)'), 'adjacent literals join, %% is a percent');
  assert.ok(by('yes %d') && by('no %s'), 'ternary gives two formats');
  const pm = m.formats.find(e => e.format.startsWith('tag'))!;
  assert.ok(pm && pm.partial && pm.format === 'tag%s v%d' && new RegExp(pm.regex).test('tag12 v3'), 'a macro in the format is a partial hole');
  assert.ok(by('atlas:snap %d'), 'snprintf of an atlas: line');
  const ps = by('atlas:stream ahead %d')!;
  assert.ok(ps && ps.file.endsWith('predict.inl'), 'an .inl wrapper adds its prefix');
  // managed
  const rs = m.formats.find(e => e.format.startsWith('atlas:seed RESEED'))!;
  assert.ok(rs && rs.partial && rs.kind === 'managed');
  assert.ok(new RegExp(rs.regex).test('atlas:seed RESEED world=Big lot=0x00000000000000FF n=one, c'));
  assert.ok(by('hub: plain literal') && !by('hub: plain literal')!.partial);
  const fm = m.formats.find(e => e.format.startsWith('atlas:fmt'))!;
  assert.ok(fm && !fm.partial, 'string.Format with a literal format is complete');
  assert.ok(new RegExp(fm.regex).test('atlas:fmt 7 and FF'));
  const fr = m.formats.find(e => e.format.startsWith('atlas:freeze RESULT'))!;
  assert.ok(fr && new RegExp(fr.regex).test('atlas:freeze RESULT PASS sim 5') && !new RegExp(fr.regex).test('atlas:freeze RESULT MAYBE sim 5'), 'line variable with a ternary alt');
  assert.ok(m.formats.some(e => e.format.startsWith('atlas:ret ')), 'return of a ternary branch');
  assert.ok(!m.formats.some(e => /atlas:cmp|RESULT PASS$/.test(e.format)), 'comparisons and StartsWith are not formats');
  assert.strictEqual(m.formats.length, new Set(m.formats.map(e => e.id)).size, 'unique ids');
  // stable ids
  const m2 = extract(memSrc({ ...files, 'native/atlas/atlas.cpp': '\n\n' + cpp }));
  assert.deepStrictEqual(m.formats.map(e => e.id), m2.formats.map(e => e.id), 'moving lines keeps ids');
  assert.deepStrictEqual(diffManifests(m, m2), { added: [], removed: [], changed: [] });
  // unknown wrapper fails; empty tree fails
  assert.throws(() => extract(memSrc({ 'native/atlas/b.cpp': 'static void Zed(const char* fmt, ...) { AtlasLogV(fmt, a); }\nvoid f() { Zed("q %d", 1); }', 'mods/atlas/src/A.cs': cs })), /does not list/);
  assert.throws(() => extract(memSrc({})), /both must be above 0/);
  // diff: a reworded line is changed, a new one added, a gone one removed
  const mk = (t: string) => extract(memSrc({ 'native/atlas/atlas.cpp': `static void Log(const char* fmt, ...) { AtlasLogV(fmt, a); }\nvoid f() { ${t} }`, 'mods/atlas/src/A.cs': 'class A { void M() { Say("atlas:m ok " + x); } }' }));
  const o1 = mk('Log("atlas:rebase RESULT PASS slide %d %d (%d ms)", 1, 2, 3); Log("gone line %d", 1); Log("atlas:rebase G map sites %d/%d", 5, 5);');
  const n1 = mk('Log("atlas:rebase RESULT OK slide %d %d (%d ms)", 1, 2, 3); Log("brand new thing %d", 1); Log("atlas:rebase G map sites %d/%d", 13, 13);');
  const dd = diffManifests(o1, n1);
  assert.strictEqual(dd.changed.length, 1); assert.ok(dd.changed[0].new.format.includes('RESULT OK'));
  assert.strictEqual(dd.added.length, 1); assert.strictEqual(dd.removed.length, 1);
  // rules: one survives, two break, one never matched an old format
  const rules: Rule[] = ['^atlas:rebase RESULT PASS slide -?\\d+', '^gone line \\d+$', '^never existed$', '^atlas:m ok ', '^atlas:rebase G map sites 5/5$'].map((rule, i) => ({ queue: 'q.json', path: 'q.json', job: 'j' + i, rule, min: 1, asi: 'atlas.asi' }));
  const cl = classifyRules(rules, o1, n1);
  assert.deepStrictEqual(cl.broken.map(b => b.rule.rule), ['^atlas:rebase RESULT PASS slide -?\\d+', '^gone line \\d+$']);
  assert.deepStrictEqual(cl.dead.map(r => r.rule), ['^never existed$']);
  assert.strictEqual(anchor('^atlas:icalls ready 3: groups 0x[0-9A-F]{4}$'), 'atlas:icalls ready 3: groups 0x');
  assert.strictEqual(anchor('RdRegistry=1 \\(docs/022 §8\\.8\\.38:'), 'RdRegistry=1 (docs/022 §8.8.38:');
  assert.strictEqual(witness('^Rd tick [\\d.]+ ms \\(shift (a|b)x?\\)$'), 'Rd tick 0 ms (shift a)');
  const hexSegs = parsePrintf('atlas:icalls ready 3: groups 0x%04X');
  assert.ok(ruleMatches('^atlas:icalls ready 3: groups 0x[0-9A-F]{4}$', hexSegs), 'a width the samples miss still matches by its literal run');
  const cost = segsOf(m.formats.find(e => e.format.startsWith('Rd cost:'))!);
  assert.ok(ruleMatches('Rd cost: .*black layer 0 ms', cost), 'a rule fits through the free-text holes of a concatenated line');
  assert.ok(!ruleMatches('^Rd costs: in-window', cost), 'a reworded literal does not fit');
  // gates and switches (s3 preflight fails a rule whose every format is gated off by the job's ini)
  const gm = extract(memSrc({ 'native/atlas/rebase.cpp': `static void Log(const char* fmt, ...) { AtlasLogV(fmt, a); }
static int g_scene, g_fx, g_split, g_two, g_raw;
void Init() { g_scene = (int)GetPrivateProfileIntW(L"Rebase", L"SceneMaps", 0, ini) == 1; g_fx = (int)GetPrivateProfileIntW(L"Rebase", L"Effects", 0, ini) == 1;
  g_split = (int)GetPrivateProfileIntW(L"Rebase", L"SplitRender", 0, ini) == 1; g_two = GetPrivateProfileIntW(L"A", L"B", 0, ini); g_raw = GetPrivateProfileIntW(L"Rebase", L"Offload", 4, ini); }
void Other() { g_two = 7; }
void SelfCheck() { g_scene = 1; Fx(0); g_scene = 0; }
void QuietCheck() { g_quiet = 1; g_fx = 1; Fx(0); g_fx = 0; g_quiet = 0; }
void Pass(int oneWay) {
  if (p == 1 && g_scene && !g_split) { if (dir == 0) Log("UH-5 dir %d: fog %d", 0, 1); }
  for (int i = 0; i < 3; i++) { if (oneWay) Log("R-9 plan %d", i); }
  if (x) { } else { Log("else line %d", 1); }
}
static int Fx(int dir) {
  if (!g_fx || on[dir]) return 0;
  if (!a && !b) return 0;
  Log("UH-6 dir %d: effects %d", dir, 1);
  switch (k) { case 1: if (!g_split) return 0; break; case 2: Log("case two %d", 2); }
  auto f = [&](int z) { Log("lambda %d", z); };
  return 1;
}`, 'mods/atlas/src/A.cs': 'class A { void M() { Say("atlas:m ok " + x); } }' }));
  const gby = (p: string) => gm.formats.find(e => e.format.includes(p))!;
  assert.deepStrictEqual(gby('UH-5').gate, ['dir==0', 'p==1', 'g_scene', '!g_split'], 'braceless if + enclosing if conjuncts');
  assert.deepStrictEqual(gby('R-9').gate, ['oneWay'], 'a for loop adds nothing, its if does');
  assert.strictEqual(gby('else line').gate, undefined, 'an else branch adds nothing');
  assert.deepStrictEqual(gby('UH-6').gate, ['g_fx'], 'early return: only !X disjuncts, not !a && !b');
  assert.deepStrictEqual([gby('UH-6').fn, gby('UH-5').fn], [['Fx'], ['Pass']], 'function of each gated site');
  assert.deepStrictEqual(gby('case two').gate, ['g_fx'], 'a return behind a case label does not gate the next case (g_split), the function start does');
  assert.deepStrictEqual(gby('lambda').gate, undefined, 'a lambda body stops the walk');
  assert.deepStrictEqual(gm.switches, { g_fx: { section: 'Rebase', key: 'Effects', def: 0, ini: 'atlas', cmp: '==1' }, g_raw: { section: 'Rebase', key: 'Offload', def: 4, ini: 'atlas' },
    g_scene: { section: 'Rebase', key: 'SceneMaps', def: 0, ini: 'atlas', cmp: '==1', selfCalls: ['Fx'] }, g_split: { section: 'Rebase', key: 'SplitRender', def: 0, ini: 'atlas', cmp: '==1' } }, 'g_two set to 7 elsewhere: unknown; SelfCheck sets ignored');
  console.log('log-formats: PASS (self-check)');
}

// ---------- CLI ----------
function main(argv: string[]): number {
  const root = resolve(import.meta.dirname, '..');
  const opt: Record<string, string | boolean> = {}, pos: string[] = [];
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--strict' || a === '--all' || a === '--unmatched') opt[a.slice(2)] = true;
    else if (['--root', '--ref', '--out', '--s3', '--days', '--queue'].includes(a)) { if (i + 1 >= argv.length) { console.error(`${a} needs a value`); return 2; } opt[a.slice(2)] = argv[++i]; }
    else if (a.startsWith('--')) { console.error(`unknown option ${a}`); return 2; }
    else pos.push(a);
  }
  try {
    const base = resolve(String(opt.root ?? root));
    if (pos[0] === 'diff') {
      if (pos.length !== 3) { console.error('usage: log-formats.ts diff <old> <new> [--s3 <dir>] [--days 7] [--queue <name part>] [--unmatched] [--strict] [--all]'); return 2; }
      const s3 = opt.s3 ? resolve(String(opt.s3)) : s3Root(base);
      const r = report(loadManifest(pos[1], base), loadManifest(pos[2], base), { s3, days: Number(opt.days ?? 7), all: !!opt.all, unmatched: !!opt.unmatched, queue: opt.queue ? String(opt.queue) : undefined });
      return opt.strict && r.broken.length ? 1 : 0;
    }
    if (pos.length) { console.error(`unexpected argument ${pos[0]}`); return 2; }
    const m = opt.ref ? extract(gitSrc(base, String(opt.ref))) : extract(fsSrc(base));
    const out = resolve(String(opt.out ?? join(base, 'log-formats.json')));
    mkdirSync(dirname(out), { recursive: true });
    writeFileSync(out, JSON.stringify(m, null, 1) + '\n');
    console.log(`log-formats: ${m.counts.native} native, ${m.counts.managed} managed (${m.counts.partial} partial) at ${m.commit} -> ${out}`);
    return 0;
  } catch (e: any) { console.error(`log-formats: ${e.message}`); return 1; }
}

if (/log-formats\.ts$/.test(process.argv[1] ?? '')) {
  if (process.argv.includes('--self-check')) selfCheck();
  else process.exit(main(process.argv.slice(2)));
}
