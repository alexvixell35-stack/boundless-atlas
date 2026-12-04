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
  ['mTouched.Clear(); mAll = 0; mWorld.Clear(); ReBorn', 'mTouched.Clear(); mWorld.Clear(); ReBorn', 'world quit keeps the every-lot touches'],
  ['mTouched.Clear(); mAll = 0; mWorld.Clear(); ReBorn', 'mAll = 0; mWorld.Clear(); ReBorn', 'world quit keeps the lots'],
  ['mTouched.Clear(); mAll = 0; mWorld.Clear(); ReBorn', 'mTouched.Clear(); mAll = 0; ReBorn', 'world quit keeps the known histories'],
  ['mWorld.Clear(); ReBorn = RefusedDirty = RefusedOther = NpcStateLost = 0; }', 'mWorld.Clear(); }', 'world quit keeps the counters'],
  ['if (may == kDirty) RefusedDirty++; else RefusedOther++; }', 'if (may != kMay) RefusedDirty++; else RefusedOther++; }', 'every refusal counted as dirty'],
  ['if (may == kDirty) RefusedDirty++; else RefusedOther++; }', 'RefusedOther++; }', 'a dirty refusal not counted as dirty'],
  ['{ ReBorn++; if (changed) NpcStateLost++; }', '{ ReBorn++; NpcStateLost++; }', 'every re-born counted as lost NPC state'],
  ['{ ReBorn++; if (changed) NpcStateLost++; }', '{ ReBorn++; }', 'lost NPC state not counted'],
  ['{ ReBorn++; if (changed) NpcStateLost++; }', '{ if (changed) NpcStateLost++; }', 're-borns not counted'],
  ['{ if (lot != 0) mWorld[lot] = true; }', '{ mWorld[lot] = true; }', 'lot 0 taken as a lot'],
  ['return mWorld.ContainsKey(lot); }', 'return mWorld.Count != 0; }', "another lot's page-in makes this lot's history known"],
  ['if (!on) return kOff;', '', 're-born with the switch off'],
  ['if (!bornMarked) return kNotBornMarked;', '', 're-born without world-file numbers'],
  ['if (mask != 0) return kDirty;', '', 'a dirty lot re-borns'],
  ['if (mask != 0) return kDirty;', 'if ((mask & kSimOnLot) != 0) return kDirty;', 'only a Sim on the lot counts as dirty'],
  ['if (mask != 0) return kDirty;', 'if ((mask & ~kLotUnknown) != 0) return kDirty;', 'a touch with no lot named does not count'],
  ['if (mask != 0) return kDirty;', 'if (mask != 0 && !sinceLoadOnly) return kDirty;', 'ReBorn=2 re-borns a dirty lot'],
  ['if (!fromWorld && !sinceLoadOnly) return kHistoryUnknown;', '', 'a lot of unknown history re-borns'],
  ['if (!fromWorld && !sinceLoadOnly) return kHistoryUnknown;', 'if (!fromWorld) return kHistoryUnknown;', 'ReBorn=2 not honoured'],
  ['if (!fromWorld && !sinceLoadOnly) return kHistoryUnknown;', 'if (!sinceLoadOnly) return kHistoryUnknown;', 'a lot built from the world file refused'],
  ['return may == kMay && !loaderHasIt; }', 'return may == kMay; }', 'the save gate takes a lot loader A is building'],
  ['return may == kMay && !loaderHasIt; }', 'return !loaderHasIt; }', 'the save gate takes a dirty lot'],
  ['return may == kMay && !loaderHasIt; }', 'return may != kOff && !loaderHasIt; }', 'the save gate takes every lot once the switch is on'],
  ['return may == kMay && !loaderHasIt; }', 'return may <= kNotBornMarked && !loaderHasIt; }', 'the save gate takes a lot without world-file numbers'],
]);
