// Offline self-check of the dropped-column parking rule (mods/atlas/src/SlideParkCore.cs, docs/022 §8.8.31): smaller-step
// targets, household points never dropped, parked positions follow the slides and come back once inside the window.
// With mutation runs on the leaving-strip rules (docs/030 G-696, docs/071 re-born): a rule that lets the driver drop a
// dirty lot or leave a dropped one behind, that holds the window for a clean lot, that holds a test command, or a plan
// that pages on a dry look or through a P1 that cannot park must fail the check.
//   node tools/selftest/slidepark/run.ts
import { join } from 'node:path';
import { runWithMutants } from '../mutate.ts';

const holds = 'return driver && (dropped || !mayReBorn); }';
const hold = 'if (holding > 0) return LotPlan.Hold;';
const pages = 'return loaded > 1 && !many ? LotPlan.OverPager : LotPlan.PageEach;';
runWithMutants('slidepark', join(import.meta.dirname, 'SlideParkTest.cs'), 'SlideParkCore.cs', [
  [holds, 'return driver && dropped; }', 'the driver drops a dirty lot'],
  [holds, 'return driver && !mayReBorn; }', "a lot that stayed P1's does not hold the window"],
  [holds, 'return driver; }', 'a clean lot holds the window: re-born never frees it'],
  [holds, 'return dropped || !mayReBorn; }', 'a test command is held'],
  [holds, 'return driver && dropped && !mayReBorn; }', 'a dirty lot holds only once it is dropped'],
  [hold, '', 'a holding lot does not hold the plan'],
  [hold, 'if (holding > 0 && loaded > 0) return LotPlan.Hold;', 'a dropped lot with no loaded lot beside it is left behind'],
  [hold, 'if (holding >= loaded) return LotPlan.Hold;', 'one dirty lot among clean ones does not hold'],
  [hold, 'if (holding > 0 && !page) return LotPlan.Hold;', 'the window is held on the dry look only'],
  ['if (loaded <= 0) return LotPlan.Go;', '', 'a strip of shells only does not go'],
  ['if (!page) return LotPlan.Classified;', '', 'a dry look pages'],
  [pages, 'return LotPlan.PageEach;', 'two lots paged through a P1 that cannot park'],
  [pages, 'return loaded > 1 ? LotPlan.OverPager : LotPlan.PageEach;', 'two lots refuse although P1 parks'],
]);
