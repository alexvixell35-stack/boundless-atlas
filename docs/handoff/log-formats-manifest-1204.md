# Log-format manifest (handoff to the s3 preflight agent), 2026-12-04

`tools/log-formats.ts` reads every atlas.log line format out of the Atlas source, so a reworded log line breaks at build or stage time
instead of in a game run. It is the primary source for `tools/harness/preflight.ts`; the strings of the pinned asi and package stay the fallback.

## Where the file is

- The build writes it: `native/atlas/build.cmd` -> `native/atlas/out/log-formats.json` (next to `atlas.asi`), `tools/build-mod.ts` -> `mods/atlas/out/log-formats.json` (next to `atlas.package`). Both runs fail when extraction fails.
- `node tools/stage-build.ts <name>` copies it to `<s3>/game-copy/<name>/log-formats.json`, beside `atlas.asi`, `atlas.package`, `atlas.ini`. If the build left none it extracts from `--from` and stops on failure.
- A queue pins `extraAsi.asi = game-copy/<name>/atlas.asi`: the manifest of that build is `dirname(asi)/log-formats.json`. An older staged build has none: use the binary strings, or extract from its commit: `node tools/log-formats.ts --ref <commit> --out <file>` (the version line carries the commit).
- Manifests are build output (`log-formats.json` is in .gitignore), never committed.

## Format

```json
{ "version": 1, "commit": "430820d-dirty", "built": "2026-12-04T05:30:00.000Z",
  "counts": { "native": 816, "managed": 382, "partial": 352 },
  "formats": [ { "id": "native/atlas/rebase.cpp#1a2b3c4d", "file": "native/atlas/rebase.cpp", "line": 3717, "kind": "native",
                 "prefix": "atlas:rebase P3: load hook 0xC6CF80 ", "format": "atlas:rebase P3: load hook 0xC6CF80 %s; G map sites %d/%d ...",
                 "regex": "^atlas:rebase P3: load hook 0xC6CF80 .*?; G map sites -?\\d+/-?\\d+ ...$", "partial": true, "lines": [3717, 3801] } ] }
```

- `id`: file + `#` + first 8 hex of sha1(format): stable across line moves; a changed format is a new id. Identical formats in one file are one entry (`line` = first, `lines` = all, only when more than one).
- `kind`: `native` (printf format after the wrapper's own prefix is added, so `format` is the full line) or `managed` (C# `Say(...)` calls and every `"atlas:..."`-led string expression; `{expr}` marks a hole, `{a|b}` a ternary of two literals, `{x:X}` a hex hole).
- `prefix`: the literal start of the line up to its first hole. `regex`: JS regex source, anchored `^...$`, no flags; `%d` `-?\d+`, `%u` `\d+`, `%x` `[0-9A-Fa-f]+`, `%f/%g` a number, `%s` and `{expr}` `.*?`.
- `partial: true`: concatenation or an unknown macro in the format, so the holes are best effort. Lines handed to the log as a ready string (`Log("%s", line)`) carry no format and are not listed; a rule that only matches such a line cannot be checked (the `RESULT PASS slide` family).

## Diff and queue check

```
node tools/log-formats.ts diff <old> <new> [--s3 <dir>] [--days 7] [--queue <name part>] [--unmatched] [--strict] [--all]
```

`<old>`/`<new>`: a manifest path, `ref:<git ref>` (extracted from git, no checkout) or `root:<dir>`. It prints added / removed / changed formats (a changed format is a removed and an added one in the same file with similar words), then scans `<s3>/tools/harness/queues/*.json` plus `<s3>/.claude/worktrees/*/tools/harness/queues/*.json` modified in the last `--days` for jobs whose `extraAsi.asi` is an Atlas asi, takes their `extraAsi.logRequire` rules (min > 0) and lists each rule that matched an old format and matches no new one: `queue X job Y rule Z breaks with this build`. `--unmatched` also lists rules matching no format in either build (stale text, or a line built at run time). Prints only; `--strict` exits 1 when a rule breaks. s3 root: `--s3`, else `S3M_ROOT`, else `../sims-3-modernization`.

`stage-build.ts` runs this after staging against the newest other staged manifest (else `ref:origin/main`): `--against <manifest|ref:x>`, `--no-diff`, `--strict`, `--unmatched`.

How a rule is matched to a format (`ruleMatches`): the rule regex against sample lines of the format (holes filled with 0/1/123, hex, text, and the numbers the rule itself names); else a literal run of the rule (8+ chars, digits fuzzy) found in the format's own text; else, for a format with a text hole, the rule's witness line put into the hole. Lenient on purpose: it flags a reworded literal, not a changed value (a rule pinning `5/5` against `%d/%d` still "matches"). `preflight.ts` can import `ruleMatches`, `segsOf` and `classifyRules` from `tools/log-formats.ts`, or just test `new RegExp(rule)` against `sample` lines of its own.

## Limits

- Token-level scan, no preprocessor: a new variadic log wrapper in `native/atlas` makes extraction fail until `WRAPPERS` in `tools/log-formats.ts` names it with its prefix (this is on purpose: an unlisted wrapper would hide its lines).
- `atlas-oop` (plugin.cpp) and test folders are not scanned.

## Gates and switches (2026-12-04 evening)

- Each native entry may carry `gate`: the conditions its call needs, as source text (conjuncts of every enclosing `if (...)` / `while (...)` up to the function body, plus `X` for each earlier `if (!X || ...) return` in those blocks; a format logged from several sites keeps only what every site needs).
- The manifest carries `switches`: globals assigned from `GetPrivateProfileIntW(L"Section", L"Key", def, ini)` (optionally `== n` / `!= n` / `> n`), with section, key, default, ini (`atlas` or `ts3native` for `g_s3ini`) and comparison. A global also set elsewhere to anything but 0 / false / a plain local (a restore) is left out as unknown; sets inside self-check code (a `*check*` file, a function named `*Check*` / `*Test*`) do not count.
- s3 `tools/harness/preflight.ts` fails a required atlas.log rule when every format that matches it is gated off by the job's `extraAsi.ini` (example: UH-5/6/7 lines required with `[Rebase] SceneMaps/Effects/RoutePaths=0`), and a rule whose formats need `oneWay` in a job that runs only round trips. Unknown conditions are WARN at most.
- Limits: one function deep (a caller's gate is not seen); a braceless `if` nested in another braceless statement is missed.
- Gated entries also carry `fn` (the function of each site), and a switch carries `selfCalls`: the functions a self-check calls after setting that switch non-zero (self-checks that set `g_quiet = 1` excluded: they write only their own "self-check" lines). A gated line logged from one of those functions can show up at boot whatever the ini says, so s3 preflight reports it as WARN (possible hollow pass), not FAIL. Only direct calls are seen.
