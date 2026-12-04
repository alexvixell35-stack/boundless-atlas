// Offline self-check of pages as save data, pure part (mods/atlas/src/PageSaveCore.cs, docs/071), with mutation runs: a
// rule that lets a lot stay out without a rebuild path, a gate that passes too much, or a reference read from a damaged
// line must fail the check.
//   node tools/selftest/pagesave/run.ts
import { join } from 'node:path';
import { runWithMutants } from '../mutate.ts';

runWithMutants('pagesave', join(import.meta.dirname, 'PageSaveTest.cs'), 'PageSaveCore.cs', [
  ['if (!on) return kOff;', '', 'stays out with the switch off'],
  ['if (!pageGood) return kPageBad;', '', 'stays out with a bad page'],
  ['if (kept != 0) return kKeptContents;', 'if (kept > 0) return kKeptContents;', 'stays out with an unreadable kept count'],
  ['if (kept != 0) return kKeptContents;', '', 'stays out with kept contents'],
  ['if (!inWorldFile) return kNotInWorldFile;', '', 'stays out with no world source'],
  ['if (!vanillaKnown) return kVanillaUnknown;', '', 'stays out with no vanilla census'],
  ['if (stay == null || stay.Length == 0) return false;', 'if (stay == null) return false;\n            if (stay.Length == 0) return true;', 'no lot out refuses'],
  ['if (loaderInFlight && stay.Length == 1) return false;', '', 'loader A in flight refused'],
  ['if (loaderInFlight && stay.Length == 1) return false;', 'if (loaderInFlight) return false;', 'loader A in flight covers every lot'],
  ['foreach (int s in stay) if (s != kStay) return true;', 'foreach (int s in stay) if (s != kStay && s != kKeptContents) return true;', 'kept contents saved out'],
  ['foreach (int s in stay) if (s != kStay) return true;\n            return false;', 'return stay[0] != kStay;', 'only the first lot asked'],
  ['if (r == null || r.Lot == 0 || r.Generation == 0 || !NameOk(r.Header)) return null;', 'if (r == null || r.Generation == 0 || !NameOk(r.Header)) return null;', 'line for lot 0'],
  ['if (r == null || r.Lot == 0 || r.Generation == 0 || !NameOk(r.Header)) return null;', 'if (r == null || r.Lot == 0 || !NameOk(r.Header)) return null;', 'line for generation 0'],
  ['if (r == null || r.Lot == 0 || r.Generation == 0 || !NameOk(r.Header)) return null;', 'if (r == null || r.Lot == 0 || r.Generation == 0 || r.Header == null) return null;', 'line with a path as the header name'],
  ['name.Length > 200 ||', '', 'no name length cap'],
  ['|| name == "." || name == "..") return false;', ') return false;', 'dot names accepted'],
  ["if (c == '/' || c == '\\\\' || c == ':' || c < ' ' || c == ' ') return false;", "if (c == '\\\\' || c == ':' || c < ' ' || c == ' ') return false;", 'slash accepted in a name'],
  ["if (c == '/' || c == '\\\\' || c == ':' || c < ' ' || c == ' ') return false;", "if (c == '/' || c == ':' || c < ' ' || c == ' ') return false;", 'backslash accepted in a name'],
  ["if (c == '/' || c == '\\\\' || c == ':' || c < ' ' || c == ' ') return false;", "if (c == '/' || c == '\\\\' || c < ' ' || c == ' ') return false;", 'drive colon accepted in a name'],
  ["if (c == '/' || c == '\\\\' || c == ':' || c < ' ' || c == ' ') return false;", "if (c == '/' || c == '\\\\' || c == ':' || c == ' ') return false;", 'control character accepted in a name'],
  ['if (f.Length != 8 || f[0] != kTag ||', 'if (f.Length < 8 || f[0] != kTag ||', 'a line with extra fields read'],
  ['if (f.Length != 8 || f[0] != kTag ||', 'if (f.Length != 8 ||', 'another tag read'],
  ['|| f[1] != kVersion.ToString(CultureInfo.InvariantCulture)) return null;', ') return null;', 'another version read'],
  ['out r.Lot) || r.Lot == 0) return null;', 'out r.Lot)) return null;', 'lot 0 read'],
  ['out r.Generation) || r.Generation == 0) return null;', 'out r.Generation)) return null;', 'generation 0 read'],
  ['if (!NameOk(f[7])) return null;', '', 'a header name that leaves the folder read'],
  ['if (!lotEmpty) return kNothing;', '', 'a lot with objects loaded over'],
  ['if (reference != null && pageMatches) return kFromPage;', 'if (pageMatches) return kFromPage;', 'page used without a reference'],
  ['if (reference != null && pageMatches) return kFromPage;', 'if (reference != null) return kFromPage;', 'a page that does not match used'],
  ['return inWorldFile ? kFromWorld : kEmptyNotice;', 'return kFromWorld;', 'world file used for a lot it does not hold'],
  ['return r != null && sameGame && r.Lot == lot', 'return r != null && r.Lot == lot', 'page of another game matches'],
  ['r.Lot == lot && r.Generation == generation', 'r.Generation == generation', 'page of another lot matches'],
  ['r.Generation == generation && r.Crc == crc', 'r.Crc == crc', 'a later page matches'],
  ['r.Crc == crc && r.Count == count', 'r.Count == count', 'a changed page matches'],
  ['r.Count == count && r.Census == census;', 'r.Census == census;', 'another object count matches'],
  ['r.Count == count && r.Census == census;', 'r.Count == count;', 'another census matches'],
]);
