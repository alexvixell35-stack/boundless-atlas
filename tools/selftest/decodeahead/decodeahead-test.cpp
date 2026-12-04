// Offline self-check of native/atlas/decodecore.h (docs/022 §8.8.29 step 7): decode ahead on a worker thread, handed over
// through the slot, equals the inline decode bit for bit on fixture pages (header, sizes, unpacked script stream, refusal
// reason); a page or header changed after the worker read it is refused (decoded inline instead); the clouded budget pick.
// Fixture pages are written here from the format (DBPF 2.0 + 64-byte header) into a temp folder, never into the repo.
#include "../../../native/atlas/decodecore.h"
#include <stdio.h>
#include <string>
#include <vector>

static int g_checks, g_fails;
static void Check(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }

typedef std::vector<BYTE> Bytes;
static void Put(Bytes& b, DWORD v) { for (int i = 0; i < 4; i++) b.push_back((BYTE)(v >> (8 * i))); }

// RefPack, literal blocks only (a valid stream any decoder must accept), 3-byte size.
static Bytes Pack(const Bytes& plain) {
  Bytes o = { 0x10, 0xFB, (BYTE)(plain.size() >> 16), (BYTE)(plain.size() >> 8), (BYTE)plain.size() };
  size_t i = 0;
  while (plain.size() - i >= 4) {
    size_t k = (plain.size() - i) & ~(size_t)3; if (k > 112) k = 112;
    o.push_back((BYTE)(0xE0 + (k - 4) / 4)); o.insert(o.end(), plain.begin() + i, plain.begin() + i + k); i += k;
  }
  o.push_back((BYTE)(0xFC + (plain.size() - i))); o.insert(o.end(), plain.begin() + i, plain.end());
  return o;
}

struct Res { DWORD type, inst; Bytes body; DWORD mem; WORD comp; };
static Bytes Package(const std::vector<Res>& rs) {
  Bytes p(96, 0); memcpy(&p[0], "DBPF", 4); p[4] = 2;
  std::vector<DWORD> offs;
  for (const Res& r : rs) { offs.push_back((DWORD)p.size()); p.insert(p.end(), r.body.begin(), r.body.end()); }
  DWORD ioff = (DWORD)p.size();
  Put(p, 0);                                          // index flags: every field per entry
  for (size_t i = 0; i < rs.size(); i++) {
    const Res& r = rs[i];
    Put(p, r.type); Put(p, 0); Put(p, (DWORD)((u64)r.inst >> 32)); Put(p, r.inst);
    Put(p, offs[i]); Put(p, (DWORD)r.body.size() | 0x80000000u); Put(p, r.mem); Put(p, r.comp);
  }
  DWORD isize = (DWORD)p.size() - ioff;
  *(DWORD*)&p[36] = (DWORD)rs.size(); *(DWORD*)&p[44] = isize; *(DWORD*)&p[64] = ioff;
  return p;
}

static const DWORD kStamp = 0x4E0F1234;
static std::wstring g_dir;
static bool WriteFileAll(const std::wstring& path, const void* d, size_t n) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD w = 0; BOOL ok = WriteFile(f, d, (DWORD)n, &w, NULL); CloseHandle(f);
  return ok && w == n;
}
// writes <name>.page and <name>.page.hdr; returns the header path
static std::wstring WritePage(const wchar_t* name, u64 lotId, const Bytes& pkg, bool badCrc = false) {
  std::wstring page = g_dir + name + L".page", hdr = page + L".hdr";
  PageHeader h; memset(&h, 0, sizeof h);
  h.lotId = lotId; h.generation = 1; h.linkStamp = kStamp; h.pkgLength = (DWORD)pkg.size();
  h.pkgCrc = Crc32(pkg.data(), pkg.size()) ^ (badCrc ? 1u : 0u); h.objectCount = 3;
  HeaderSeal(&h);
  WriteFileAll(page, pkg.data(), pkg.size()); WriteFileAll(hdr, &h, sizeof h);
  return hdr;
}

static bool Same(const DcPage& a, const DcPage& b) {
  if ((a.why == NULL) != (b.why == NULL) || (a.why && strcmp(a.why, b.why))) return false;
  if (a.why) return true;
  return !memcmp(&a.h, &b.h, sizeof a.h) && !wcscmp(a.page, b.page) && a.list == b.list && a.scriptSize == b.scriptSize
      && a.scriptCode == b.scriptCode && a.scriptLen == b.scriptLen && (!a.scriptLen || !memcmp(a.script, b.script, a.scriptLen));
}
static void WaitReady(DcSlot* s) { for (int i = 0; i < 5000 && s->state == 1; i++) Sleep(1); }

int main() {
  setvbuf(stdout, NULL, _IONBF, 0);
  wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
  g_dir = std::wstring(tmp) + L"atlas-decodeahead-" + std::to_wstring(GetCurrentProcessId()) + L"\\";
  CreateDirectoryW(g_dir.c_str(), NULL);

  Bytes text; for (int i = 0; i < 5000; i++) text.push_back((BYTE)(i * 37 + (i >> 7)));
  Bytes objs = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
  static const BYTE kVec[] = { 0x10, 0xFB, 0x00, 0x00, 0x0A, 0xE0, 'a', 'b', 'c', 'a', 0x08, 0x02, 0xFD, 'X' }; // back copy (streamreader self-check)
  Bytes packed = Pack(text), vec(kVec, kVec + sizeof kVec), broken = packed; broken[10] ^= 0xFF; broken.resize(broken.size() - 3);
  struct Fx { const wchar_t* name; u64 lot; Bytes pkg; bool badCrc; const Bytes* plain; };
  Bytes abc = { 'a', 'b', 'c', 'a', 'b', 'c', 'a', 'b', 'c', 'X' };
  std::vector<Fx> fx = {
    { L"refpack", 0x1111, Package({ { kTypeObjects, 0x1111, objs, 9, 0 }, { kTypeScript, 1, packed, (DWORD)text.size(), 0xFFFF } }), false, &text },
    { L"stored", 0x2222, Package({ { kTypeScript, 1, text, (DWORD)text.size(), 0 }, { kTypeObjects, 0x2222, objs, 9, 0 } }), false, &text },
    { L"backcopy", 0x3333, Package({ { kTypeObjects, 0x3333, objs, 9, 0 }, { kTypeScript, 1, vec, 10, 0xFFFF } }), false, &abc },
    { L"damaged", 0x4444, Package({ { kTypeObjects, 0x4444, objs, 9, 0 }, { kTypeScript, 1, broken, (DWORD)text.size(), 0xFFFF } }), false, NULL },
    { L"badcrc", 0x5555, Package({ { kTypeObjects, 0x5555, objs, 9, 0 }, { kTypeScript, 1, packed, (DWORD)text.size(), 0xFFFF } }), true, NULL },
    { L"nolist", 0x6666, Package({ { kTypeScript, 1, packed, (DWORD)text.size(), 0xFFFF } }), false, NULL },
  };
  // pagecore.h's RefPack (the hashed x86/x64 copy, another implementation) agrees with DcRefPack on the packed fixture
  { Bytes o(text.size()); Check(RefPack(packed.data(), packed.size(), o.data(), o.size()) == (long long)text.size() && o == text, "pagecore RefPack unpacks the fixture to its text"); }

  static DcSlot slot;
  for (const Fx& f : fx) {
    std::wstring hdr = WritePage(f.name, f.lot, f.pkg, f.badCrc);
    DcPage in; DcDecode(hdr.c_str(), kStamp, &in);             // inline, this thread
    Check(DcStart(&slot, f.lot, hdr.c_str(), kStamp) == 1, "worker started");
    WaitReady(&slot);
    DcPage ahead; memset(&ahead, 0, sizeof ahead);
    const char* why = DcTake(&slot, hdr.c_str(), &ahead);
    char m[200];
    if (in.why) { _snprintf(m, sizeof m, "%ls: refused alike (inline '%s', take '%s')", f.name, in.why, why ? why : "taken"); Check(why && !strcmp(why, in.why) && slot.state == 0, m); }
    else {
      _snprintf(m, sizeof m, "%ls: worker decode equals inline decode bit for bit", f.name); Check(!why && Same(in, ahead), m);
      _snprintf(m, sizeof m, "%ls: script stream equals the fixture text", f.name);
      Check(f.plain ? (in.scriptCode == 0 && Bytes(in.script, in.script + in.scriptLen) == *f.plain) : in.scriptCode == kDcPack && !in.script, m);
    }
    DcFree(&in); DcFree(&ahead);
  }
  Check(fx.size() == 6, "six fixture pages");

  std::wstring hdr = g_dir + L"refpack.page.hdr", page = g_dir + L"refpack.page";
  DcPage got;
  Check(DcTake(&slot, hdr.c_str(), &got) == kDcNone, "nothing asked: no decode ahead");
  DcStart(&slot, 0x1111, hdr.c_str(), kStamp); WaitReady(&slot);
  Check(DcStart(&slot, 0x1111, hdr.c_str(), kStamp) == 2, "asked again for the same page: already decoded");
  Check(DcTake(&slot, (g_dir + L"stored.page.hdr").c_str(), &got) != NULL && slot.state == 0, "another last page: refused, slot dropped");
  DcStart(&slot, 0x9999, hdr.c_str(), kStamp); WaitReady(&slot);
  { const char* w = DcTake(&slot, hdr.c_str(), &got); Check(w && !strcmp(w, "the last page is of another lot"), "page of another lot refused"); }

  // the page is written again after the worker read it (same size, one byte and the write time differ)
  DcStart(&slot, 0x1111, hdr.c_str(), kStamp); WaitReady(&slot);
  { Bytes p = fx[0].pkg; p[100] ^= 1; WriteFileAll(page, p.data(), p.size());
    HANDLE h = CreateFileW(page.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    FILETIME ft; GetSystemTimeAsFileTime(&ft); ((ULARGE_INTEGER*)&ft)->QuadPart += 20000000; SetFileTime(h, NULL, NULL, &ft); CloseHandle(h); }
  { const char* w = DcTake(&slot, hdr.c_str(), &got); Check(w && strstr(w, "write time") && slot.state == 0, "page rewritten after the worker read it: refused"); }
  // the header changes but keeps its size and write time: the header bytes catch it
  WritePage(L"refpack", 0x1111, fx[0].pkg);
  DcStart(&slot, 0x1111, hdr.c_str(), kStamp); WaitReady(&slot);
  { HANDLE h = CreateFileW(hdr.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    FILETIME c, a, w; GetFileTime(h, &c, &a, &w);
    PageHeader ph; DWORD n = 0; ReadFile(h, &ph, sizeof ph, &n, NULL); ph.generation++; HeaderSeal(&ph);
    SetFilePointer(h, 0, NULL, FILE_BEGIN); WriteFile(h, &ph, sizeof ph, &n, NULL); SetFileTime(h, NULL, NULL, &w); CloseHandle(h); }
  { const char* w = DcTake(&slot, hdr.c_str(), &got); Check(w && !strcmp(w, "header bytes changed"), "header rewritten with the same size and time: refused"); }
  // unchanged: taken, and the bytes moved out of the slot
  WritePage(L"refpack", 0x1111, fx[0].pkg);
  DcStart(&slot, 0x1111, hdr.c_str(), kStamp); WaitReady(&slot);
  Check(DcTake(&slot, hdr.c_str(), &got) == NULL && got.script && !slot.d.script && slot.state == 0 && DcStillSame(&got) == NULL, "unchanged page taken, bytes moved");
  DcFree(&got);

  // step 7a budget pick: clouded and empty -> CloudedBudgetMs; visible, occupied or unknown -> BudgetMs; 0 -> BudgetMs
  Check(DcBudget(7, 3, 1, 0) == 7, "clouded, no Sim: clouded budget");
  Check(DcBudget(7, 3, 0, 0) == 3, "visible: 3 ms");
  Check(DcBudget(7, 3, 1, 2) == 3, "a Sim on the lot: 3 ms");
  Check(DcBudget(7, 3, -1, 0) == 3, "clouded unknown: 3 ms");
  Check(DcBudget(7, 3, 1, -1) == 3, "Sims unknown: 3 ms");
  Check(DcBudget(0, 3, 1, 0) == 3, "switch 0: 3 ms always");
  Check(DcBudget(8, 3, 1, 0) == 8 && DcBudget(6, 3, 1, 0) == 6, "6 and 8 ms");

  WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW((g_dir + L"*").c_str(), &fd);
  if (fh != INVALID_HANDLE_VALUE) { do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((g_dir + fd.cFileName).c_str()); } while (FindNextFileW(fh, &fd)); FindClose(fh); }
  RemoveDirectoryW(g_dir.c_str());
  printf("decode ahead selftest: %s (%d checks, %d failed)\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
