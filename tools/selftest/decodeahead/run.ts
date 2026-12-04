// Offline self-check of native/atlas/decodecore.h (docs/022 §8.8.29 step 7): decode ahead == inline decode, stale pages
// refused, clouded budget pick.   node tools/selftest/decodeahead/run.ts
// Windows-only by nature: builds with Visual Studio's x86 compiler, as atlas.asi (run.cmd).
import { execFileSync } from 'node:child_process';
import { join } from 'node:path';

execFileSync('cmd.exe', ['/d', '/c', join(import.meta.dirname, 'run.cmd')], { stdio: 'inherit', timeout: 300_000 });
