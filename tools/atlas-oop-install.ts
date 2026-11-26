// Installs the Atlas region store plugin into Apex Radiance's restart host (docs/025 §6.1: the install step writes the
// Apex settings Atlas needs; the gate in atlas.asi only reads them).
//   node tools/atlas-oop-install.ts --bin <The Sims 3\Game\Bin> [--dll <atlas-oop.dll>] [--toml <ApexRadiance.toml>] [--dry-run]
//   node tools/atlas-oop-install.ts --bin <...> --uninstall [--dry-run]
//   node tools/atlas-oop-install.ts --self-check
// What it does: copies atlas-oop.dll next to ts3wrap.exe (the host loads plugins from its own folder only), and in
// ApexRadiance.toml sets [ui] restart_host = true and adds "atlas-oop.dll" to [oop] plugins. Only those two keys are
// touched: every other line, comment, order and line end stays as it was; a backup <toml>.atlas-bak is written first.
// --uninstall removes the dll and our entry from [oop] plugins and leaves restart_host as it is (Apex's own feature).
// Defaults: --dll native/atlas-oop/out/atlas-oop.dll; --toml <Documents>\Electronic Arts\The Sims 3\Apex Radiance\
// ApexRadiance.toml (TS3_USER overrides the Sims 3 user folder, as the sims3-modernization harness does).
// Cross-platform (paths only; the game itself runs on Windows).
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { copyFileSync, existsSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync, mkdirSync } from 'node:fs';
import { homedir, tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';

export const PLUGIN = 'atlas-oop.dll';
const ROOT = resolve(import.meta.dirname, '..');

// Pure: the toml text with our two keys set (or our plugin removed). Throws when a key has a shape we do not edit.
export function editToml(text: string, uninstall = false): { text: string; changes: string[] } {
  const eol = text.includes('\r\n') ? '\r\n' : '\n';
  const lines = text.length ? text.split(/\r?\n/) : [];
  if (lines.length && lines[lines.length - 1] === '') lines.pop();
  const changes: string[] = [];
  // shortcut: tables as [name] headers only; a root dotted key (ui.restart_host = ...) or an inline table is refused, not edited
  for (const l of lines) if (/^\s*(ui|oop)\.\w+\s*=/.test(l) || /^\s*(ui|oop)\s*=\s*\{/.test(l)) throw new Error(`unsupported toml shape: "${l.trim()}" (edit by hand)`);
  const table = (name: string) => {
    const start = lines.findIndex(l => new RegExp(`^\\s*\\[\\s*${name}\\s*\\]\\s*(#.*)?$`).test(l));
    if (start < 0) return null;
    let end = start + 1;
    while (end < lines.length && !/^\s*\[/.test(lines[end])) end++;
    return { start, end };
  };
  const keyLine = (t: { start: number; end: number }, key: string) => {
    for (let i = t.start + 1; i < t.end; i++) if (new RegExp(`^\\s*${key}\\s*=`).test(lines[i])) return i;
    return -1;
  };
  const ensureTable = (name: string) => {
    let t = table(name);
    if (!t) {
      if (lines.length && lines[lines.length - 1].trim() !== '') lines.push('');
      lines.push(`[${name}]`);
      t = { start: lines.length - 1, end: lines.length };
    }
    return t;
  };
  if (!uninstall) {
    const ui = ensureTable('ui'), i = keyLine(ui, 'restart_host');
    if (i < 0) { lines.splice(ui.start + 1, 0, 'restart_host = true'); changes.push('[ui] restart_host = true (added)'); }
    else if (!/^\s*restart_host\s*=\s*true\s*(#.*)?$/.test(lines[i])) { lines[i] = lines[i].replace(/=\s*[^#]*?(\s*#.*)?$/, (_m, c) => `= true${c ?? ''}`); changes.push('[ui] restart_host = true (was off)'); }
  }
  const oop = uninstall ? table('oop') : ensureTable('oop');
  if (oop) {
    const i = keyLine(oop, 'plugins');
    if (i < 0) {
      if (!uninstall) { lines.splice(oop.start + 1, 0, `plugins = ["${PLUGIN}"]`); changes.push(`[oop] plugins = ["${PLUGIN}"] (added)`); }
    } else {
      const m = /^(\s*plugins\s*=\s*)\[(.*)\](\s*(#.*)?)$/.exec(lines[i]);
      if (!m) throw new Error(`[oop] plugins is not a one-line array: "${lines[i].trim()}" (edit by hand)`);
      const names = m[2].split(',').map(s => s.trim()).filter(Boolean).map(s => {
        const q = /^"([^"\\]*)"$|^'([^']*)'$/.exec(s);
        if (!q) throw new Error(`[oop] plugins entry ${s} is not a plain string (edit by hand)`);
        return q[1] ?? q[2];
      });
      const has = names.some(n => n.toLowerCase() === PLUGIN);
      const next = uninstall ? names.filter(n => n.toLowerCase() !== PLUGIN) : has ? names : [...names, PLUGIN];
      if (next.length > 8) throw new Error('[oop] plugins already lists 8 plugins, the most the Apex host takes');
      if (next.length !== names.length) {
        lines[i] = `${m[1]}[${next.map(n => `"${n}"`).join(', ')}]${m[3]}`;
        changes.push(uninstall ? `[oop] plugins: ${PLUGIN} removed` : `[oop] plugins: ${PLUGIN} added`);
      }
    }
  }
  return { text: lines.join(eol) + eol, changes };
}

const sha = (p: string) => createHash('sha256').update(readFileSync(p)).digest('hex');

export function install(o: { bin: string; dll: string; toml: string; dryRun: boolean; uninstall: boolean }): string[] {
  const out: string[] = [];
  const say = (s: string) => { out.push(s); };
  if (!existsSync(join(o.bin, 'ts3wrap.exe'))) throw new Error(`no ts3wrap.exe in ${o.bin}: install Apex Radiance with its restart host (plugin host, Apex PR #158) first`);
  const target = join(o.bin, PLUGIN);
  const act = o.dryRun ? 'would' : 'did';
  if (o.uninstall) {
    if (existsSync(target)) { if (!o.dryRun) rmSync(target); say(`${act} remove ${target}`); } else say(`${target} not there`);
  } else {
    if (!existsSync(o.dll)) throw new Error(`no ${o.dll}: build it (native/atlas-oop/build.cmd) or pass --dll`);
    if (existsSync(target) && sha(target) === sha(o.dll)) say(`${target} already this build (sha256 ${sha(o.dll).slice(0, 12)})`);
    else { if (!o.dryRun) copyFileSync(o.dll, target); say(`${act} copy ${o.dll} -> ${target} (sha256 ${sha(o.dll).slice(0, 12)})`); }
  }
  const before = existsSync(o.toml) ? readFileSync(o.toml, 'utf8') : '';
  if (!before && o.uninstall) { say(`${o.toml} not there: nothing to remove`); return out; }
  const { text, changes } = editToml(before, o.uninstall);
  if (!changes.length) { say(`${o.toml}: already set`); return out; }
  for (const c of changes) say(`${act} set ${c} in ${o.toml}`);
  if (!o.dryRun) {
    mkdirSync(dirname(o.toml), { recursive: true });
    if (before) writeFileSync(o.toml + '.atlas-bak', before);
    writeFileSync(o.toml + '.atlas-tmp', text);
    renameSync(o.toml + '.atlas-tmp', o.toml);
    const back = readFileSync(o.toml, 'utf8');
    if (back !== text) throw new Error(`${o.toml}: read-back differs after the write (backup at ${o.toml}.atlas-bak)`);
    say(`${o.toml}: written and read back${before ? `, backup ${o.toml}.atlas-bak` : ''}`);
  }
  return out;
}

function selfCheck() {
  // edits only our keys, keeps comments, order and CRLF
  const a = editToml('# Apex\r\n[ui]\r\ndeveloper_mode = false\r\n\r\n[patches.Mimalloc]\r\nenabled = true\r\n');
  assert.equal(a.text, '# Apex\r\n[ui]\r\nrestart_host = true\r\ndeveloper_mode = false\r\n\r\n[patches.Mimalloc]\r\nenabled = true\r\n\r\n[oop]\r\nplugins = ["atlas-oop.dll"]\r\n');
  assert.equal(a.changes.length, 2);
  assert.deepEqual(editToml(a.text).changes, []);  // idempotent
  const b = editToml('[ui]\nrestart_host = false # off\n[oop]\nplugins = ["other.dll"]\n[x]\nplugins = []\n');
  assert.equal(b.text, '[ui]\nrestart_host = true # off\n[oop]\nplugins = ["other.dll", "atlas-oop.dll"]\n[x]\nplugins = []\n');
  assert.equal(editToml(b.text, true).text, '[ui]\nrestart_host = true # off\n[oop]\nplugins = ["other.dll"]\n[x]\nplugins = []\n');
  assert.equal(editToml('', false).text, '[ui]\nrestart_host = true\n\n[oop]\nplugins = ["atlas-oop.dll"]\n');
  assert.equal(editToml('[oop]\nplugins = [\'Atlas-OOP.dll\']\n').changes.filter(c => c.includes('plugins')).length, 0);  // already listed (any case)
  assert.throws(() => editToml('[oop]\nplugins = [\n "a.dll",\n]\n'), /one-line array/);
  assert.throws(() => editToml('ui.restart_host = false\n'), /unsupported toml shape/);
  assert.throws(() => editToml('[oop]\nplugins = ["1","2","3","4","5","6","7","8"]\n'), /8 plugins/);
  assert.equal(editToml('[ui]\nrestart_host=true\n[oop]\nplugins = []\n').text, '[ui]\nrestart_host=true\n[oop]\nplugins = ["atlas-oop.dll"]\n');
  // a full round in a temp folder: dry run writes nothing, install, again (no change), uninstall
  const tmp = mkdtempSync(join(tmpdir(), 'atlas-oop-install-'));
  try {
    const bin = join(tmp, 'Bin'), dll = join(tmp, 'atlas-oop.dll'), toml = join(tmp, 'Apex Radiance', 'ApexRadiance.toml');
    mkdirSync(bin); mkdirSync(dirname(toml));
    writeFileSync(join(bin, 'ts3wrap.exe'), 'host'); writeFileSync(dll, 'plugin'); writeFileSync(toml, '[ui]\nrestart_host = false\n');
    const o = { bin, dll, toml, dryRun: true, uninstall: false };
    assert.ok(install(o).some(l => l.startsWith('would copy')));
    assert.ok(!existsSync(join(bin, PLUGIN)) && readFileSync(toml, 'utf8') === '[ui]\nrestart_host = false\n' && !existsSync(toml + '.atlas-bak'));
    install({ ...o, dryRun: false });
    assert.equal(readFileSync(join(bin, PLUGIN), 'utf8'), 'plugin');
    assert.equal(readFileSync(toml, 'utf8'), '[ui]\nrestart_host = true\n\n[oop]\nplugins = ["atlas-oop.dll"]\n');
    assert.equal(readFileSync(toml + '.atlas-bak', 'utf8'), '[ui]\nrestart_host = false\n');
    assert.deepEqual(install({ ...o, dryRun: false }).filter(l => l.startsWith('did')), []);
    install({ ...o, dryRun: false, uninstall: true });
    assert.ok(!existsSync(join(bin, PLUGIN)));
    assert.equal(readFileSync(toml, 'utf8'), '[ui]\nrestart_host = true\n\n[oop]\nplugins = []\n');
    rmSync(join(bin, 'ts3wrap.exe'));
    assert.throws(() => install(o), /no ts3wrap\.exe/);
  } finally { rmSync(tmp, { recursive: true, force: true }); }
  console.log('atlas-oop-install self-check: PASS');
}

if (import.meta.url === `file:///${process.argv[1]?.replace(/\\/g, '/').replace(/^\//, '')}` || process.argv[1]?.endsWith('atlas-oop-install.ts')) {
  const args = process.argv.slice(2);
  const opt = (k: string) => { const i = args.indexOf(k); return i >= 0 ? args[i + 1] : undefined; };
  try {
    if (args.includes('--self-check')) selfCheck();
    else {
      const bin = opt('--bin');
      if (!bin) throw new Error('usage: node tools/atlas-oop-install.ts --bin <Game\\Bin> [--dll <file>] [--toml <file>] [--dry-run] [--uninstall] | --self-check');
      const user = process.env.TS3_USER ?? join(homedir(), 'Documents', 'Electronic Arts', 'The Sims 3');
      for (const l of install({ bin: resolve(bin), dll: resolve(opt('--dll') ?? join(ROOT, 'native', 'atlas-oop', 'out', PLUGIN)),
        toml: resolve(opt('--toml') ?? join(user, 'Apex Radiance', 'ApexRadiance.toml')), dryRun: args.includes('--dry-run'), uninstall: args.includes('--uninstall') })) console.log(l);
    }
  } catch (e) { console.error(`atlas-oop-install: ${(e as Error).message}`); process.exit(1); }
}
