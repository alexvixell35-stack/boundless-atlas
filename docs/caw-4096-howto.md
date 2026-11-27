# CAW at 4096 m: how to

1. Close CAW. Run: `node tools/caw-patch.ts` (Node 22.18 or newer). It finds your CAW install, copies it to `Documents\Boundless Atlas\CAW-4096\` (about 300 MB, once), lifts the size list and checks the Large Address Aware flag. It never writes into the install. Options: `--from <CAW folder>`, `--to <folder>`.
2. Start `Documents\Boundless Atlas\CAW-4096\CAW.exe` (not the installed one). If the game registration is stale, start it with `-l:en-US` (docs/009 §6).
3. File, New World, pick a 16-bit heightmap PNG of 4096 x 4096. Sizes must be multiples of 256 and at most 4096 (paint-tile index limit). The 1792 entry is replaced by 4096; 256..1536 and 2048 still work.
4. Save often. CAW can run out of memory on save or export at this size; the copy is Large Address Aware (4 GB of address space), which helps but does not remove the limit.

Check: `node tools/caw-patch.ts --check`. Remove: `node tools/caw-patch.ts --undo` (deletes only a folder that holds our manifest). Self test: `--self-check`.
A refusal "not the known build" means your CAW.exe differs from the one this was verified on; nothing is changed.
