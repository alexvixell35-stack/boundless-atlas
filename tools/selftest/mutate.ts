// Shared runner for a pure-core self-check with mutation runs: builds <test>.cs with the core, runs it, then builds one
// copy of the core per mutant and requires the same test to fail on each (a mutant that survives fails the run).
// Used by tools/selftest/recloud and tools/selftest/tilepage.
// Windows-only by nature: the .NET Framework C# compiler (TS3_CSC names another).
import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { basename, join, resolve } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..', '..');
const CSC = process.env.TS3_CSC ?? 'C:\\Windows\\Microsoft.NET\\Framework\\v4.0.30319\\csc.exe';

// mutants: [from, to, what]; each `from` must occur exactly once in the core (line ends as \n)
export function runWithMutants(name: string, test: string, coreName: string, mutants: [string, string, string][], args: string[] = []): void {
  const out = join(ROOT, 'mods', 'atlas', 'out', 'selftest');
  mkdirSync(out, { recursive: true });
  const core = join(ROOT, 'mods', 'atlas', 'src', coreName);
  const build = (exe: string, coreFile: string) => execFileSync(CSC, ['/nologo', '/optimize+', '/platform:x86', '/langversion:5', '/warnaserror+', `/out:${exe}`, test, coreFile], { stdio: 'inherit' });
  const exe = join(out, `${name}-test.exe`);
  build(exe, core);
  execFileSync(exe, args, { stdio: 'inherit' });
  const src = readFileSync(core, 'utf8').replace(/\r\n/g, '\n');  // the working copy may be CRLF
  let caught = 0;
  for (const [i, [from, to, what]] of mutants.entries()) {
    if (src.split(from).length !== 2) throw new Error(`mutant ${i} (${what}): pattern not found exactly once in ${basename(core)}`);
    const f = join(out, `${basename(coreName, '.cs')}.m${i}.cs`), e = join(out, `${name}-m${i}.exe`);
    writeFileSync(f, src.replace(from, () => to));
    build(e, f);
    let failed = false;
    try { execFileSync(e, args, { stdio: 'pipe' }); } catch { failed = true; }
    if (failed) caught++; else console.log(`MUTANT SURVIVED ${i}: ${what}`);
  }
  console.log(`${name} mutations: ${caught}/${mutants.length} caught`);
  if (caught !== mutants.length) process.exit(1);
}
