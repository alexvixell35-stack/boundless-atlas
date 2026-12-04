// Offline self-check of the dropped-column parking rule (mods/atlas/src/SlideParkCore.cs, docs/022 §8.8.31): smaller-step
// targets, household points never dropped, parked positions follow the slides and come back once inside the window.
// With mutation runs on the leaving-strip plan (docs/030 G-696): a plan that pages on a dry look, that pages two lots
// through a P1 that cannot park, or that lets the driver drop a loaded lot must fail the check.
//   node tools/selftest/slidepark/run.ts
import { join } from 'node:path';
import { runWithMutants } from '../mutate.ts';

runWithMutants('slidepark', join(import.meta.dirname, 'SlideParkTest.cs'), 'SlideParkCore.cs', [
  ['if (loaded <= 0) return LotPlan.Go;', '', 'a strip of shells only does not go'],
  ['if (driver) return LotPlan.Hold;', '', 'the driver drops a loaded lot'],
  ['if (!page) return LotPlan.Classified;', '', 'a dry look pages'],
  ['return loaded > 1 && !many ? LotPlan.OverPager : LotPlan.PageEach;', 'return LotPlan.PageEach;', 'two lots paged through a P1 that cannot park'],
  ['return loaded > 1 && !many ? LotPlan.OverPager : LotPlan.PageEach;', 'return loaded > 1 ? LotPlan.OverPager : LotPlan.PageEach;', 'two lots refuse although P1 parks'],
]);
