// Offline self-check of re-born, pure part (mods/atlas/src/ReBornCore.cs, docs/071), with mutation runs: a rule that
// lets a dirty lot be rebuilt from the world file, that takes an unknown-scope Sim for an NPC, or that forgets a touch
// must fail the check.
//   node tools/selftest/reborn/run.ts
import { join } from 'node:path';
import { runWithMutants } from '../mutate.ts';

runWithMutants('reborn', join(import.meta.dirname, 'ReBornTest.cs'), 'ReBornCore.cs', [
  ['return !known || inHousehold || selected;', 'return inHousehold || selected;', 'an unknown-scope Sim taken for an NPC'],
  ['return !known || inHousehold || selected;', 'return !known || inHousehold;', 'the selected Sim taken for an NPC'],
  ['return !known || inHousehold || selected;', 'return !known || selected;', 'a household Sim taken for an NPC'],
  ['return !known || inHousehold || selected;', 'return true;', 'every NPC taken for household'],
  ['if (lot == 0) { mAll |= kind | kLotUnknown; return; }', 'if (lot == 0) return;', 'a touch with no lot named dropped'],
  ['if (lot == 0) { mAll |= kind | kLotUnknown; return; }', 'if (lot == 0) { mAll |= kind; return; }', 'a touch with no lot named not marked as such'],
  ['mTouched[lot] = m | kind;', 'mTouched[lot] = kind;', 'a second touch forgets the first'],
  ['if (!HouseholdScope(known, inHousehold, selected)) return false;', '', 'an NPC makes a lot dirty'],
  ['Touch(lot, kind);\n                return true;', 'return true;', 'a household Sim leaves no mark'],
  ['return m | mAll; }', 'return m; }', 'the every-lot touches not read'],
  ['return m | mAll; }', 'return mAll; }', "the lot's own touches not read"],
  ['mTouched.Clear(); mAll = 0; }', 'mTouched.Clear(); }', 'world quit keeps the every-lot touches'],
  ['mTouched.Clear(); mAll = 0; }', 'mAll = 0; }', 'world quit keeps the lots'],
]);
