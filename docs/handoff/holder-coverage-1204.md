# Holder coverage: interface for s3 preflight (2026-12-04)

`tools/holder-coverage.ts` (Boundless Atlas) checks one s3 queue against `docs/data/holder-kinds.json` (docs/070).

Call: `node <atlas>/tools/holder-coverage.ts <s3 queue.json> [--build <dir>] [--json]`
- Exit 0 = every slide / paging job covers every in-scope holder kind; 1 = at least one FAIL; 2 = usage.
- `--json` prints rows `{ job, id, result: OK | WAIVED | FAIL, why }`; without it, FAIL / WAIVED lines and a summary.
- Jobs checked: `extraAsi.ini["Rebase.Enable"]` = 1 (slide) or any `PagedLots.*` = 1 (paging). Others are skipped.
- Build: `--build`, else the folder of each job's `extraAsi.asi`, resolved from the queue's repo root (queue path
  `<root>/tools/harness/queues/x.json`). `<build>/log-formats.json` wins when present (any string in it may hold the
  literal); else native literals are searched in `atlas.asi`, script literals in the `.package` files of the build folder
  and of the job's `modSet` (UTF-16 or UTF-8).
- Required: a key of `job.logRequire` or `job.extraAsi.logRequire` whose regex matches the kind's `sample` line.
- Waiver: `holderWaive: { "<kind id>": "<reason>" }` on the job or the queue; a blank reason does not count. Gap kinds
  always need a waiver until their fix adds a proof line.
- `onlyIfSave` kinds apply only to jobs whose `run` mentions a save.

Preflight should run it once per queue and stop the queue on exit 1, printing the FAIL lines. The tool reads files only.

First run (2026-12-04, queues not edited): every armed slide queue FAILs (no waivers yet, most proof lines not required);
see the Atlas PR for per-queue counts.
