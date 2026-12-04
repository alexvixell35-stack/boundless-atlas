// Offline self-check of the predictive streaming core (mods/atlas/src/PredictCore.cs, docs/050 PS-1, PS-2, PS-5, PS-6
// and the M-1 track recorder), with mutation runs on the recorder: each mutant must compile and fail the check.
//   node tools/selftest/predict/run.ts
// The M-1 replay and the recorder's log round trip: node tools/predict-replay.ts --check
import { join } from 'node:path';
import { runWithMutants } from '../mutate.ts';

runWithMutants('predict', join(import.meta.dirname, 'PredictTest.cs'), 'PredictCore.cs', [
  ['if (float.IsNaN(v.X) || float.IsNaN(v.Z)) return null;', '', 'recorder: unreadable position recorded'],
  ['if (t == l.T) return null;', '', 'recorder: two rows in one second'],
  ['bool same = l.Routing == v.Routing && l.Head == head &&', 'bool same = l.Head == head &&', 'recorder: route state change not recorded'],
  ['bool same = l.Routing == v.Routing && l.Head == head &&', 'bool same = l.Routing == v.Routing &&', 'recorder: head lot change not recorded'],
  ['Math.Abs(v.X - l.X) < MoveM && Math.Abs(v.Z - l.Z) < MoveM', 'Math.Abs(v.Z - l.Z) < MoveM', 'recorder: move on x not recorded'],
  ['Math.Abs(v.X - l.X) < MoveM && Math.Abs(v.Z - l.Z) < MoveM', 'Math.Abs(v.X - l.X) < MoveM', 'recorder: move on z not recorded'],
  ['Math.Abs(v.X - l.X) < MoveM && Math.Abs(v.Z - l.Z) < MoveM', 'Math.Abs(v.X - l.X) <= MoveM && Math.Abs(v.Z - l.Z) < MoveM', 'recorder: a move of exactly MoveM not recorded'],
  ['(!v.Routing || (Math.Abs(v.DestX - l.DestX) < MoveM && Math.Abs(v.DestZ - l.DestZ) < MoveM));', '(!v.Routing || (Math.Abs(v.DestZ - l.DestZ) < MoveM));', 'recorder: goal change on x not recorded'],
  ['(!v.Routing || (Math.Abs(v.DestX - l.DestX) < MoveM && Math.Abs(v.DestZ - l.DestZ) < MoveM));', '(!v.Routing || (Math.Abs(v.DestX - l.DestX) < MoveM));', 'recorder: goal change on z not recorded'],
  ['(!v.Routing || (Math.Abs(v.DestX - l.DestX) < MoveM && Math.Abs(v.DestZ - l.DestZ) < MoveM));', '((Math.Abs(v.DestX - l.DestX) < MoveM && Math.Abs(v.DestZ - l.DestZ) < MoveM));', 'recorder: goal of a standing viewer compared'],
  ['if (same) { Unchanged++; return null; }', 'if (same) { Unchanged++; }', 'recorder: unchanged viewer recorded'],
  ['if (Rows + LotRows >= MaxRows) { Capped++; return null; }\n                if (l == null)', 'if (l == null)', 'recorder: no row cap'],
  ['if (mLots.ContainsKey(id)) return null;', '', 'recorder: a lot recorded twice'],
  ['if (Rows + LotRows >= MaxRows) { Capped++; return null; }\n                mLots[id] = true;', 'mLots[id] = true;', 'recorder: no lot row cap'],
  ['if (!mLast.Remove(id)) return null;', 'mLast.Remove(id);', 'recorder: gone row for a viewer never recorded'],
  ['return (int)((nowMs - mStartMs) / 1000); }', 'return (int)(nowMs / 1000); }', 'recorder: seconds not counted from the first row'],
  ['mLast.Clear(); mLots.Clear(); mStartMs = -1;', 'mLast.Clear(); mLots.Clear();', 'recorder: clear keeps the old start'],
  ['mLast.Clear(); mLots.Clear(); mStartMs = -1;', 'mLast.Clear(); mStartMs = -1;', 'recorder: clear keeps the lots'],
  ['{13:0.###},{14:X}",', '{13:0.###},{14}",', 'recorder: head lot not hex'],
  ['t, v.Id, v.Kind, v.X, v.Z, v.Routing ? 1 : 0,', 't, v.Id, v.Kind, v.Z, v.X, v.Routing ? 1 : 0,', 'recorder: x and z swapped in the row'],
]);
