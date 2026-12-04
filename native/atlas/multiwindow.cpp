// Native half of the multi-window tracker log (docs/049 MW-1 / MW-3, docs/069). Reads [MultiWindow] and [Kit] Release
// from atlas.ini and registers internal calls for the script half (mods/atlas/src/MultiWindow.cs), group 15:
//   Atlas.MultiWindowNative::Switch(string) -> Track, TestTier, Pager (MW-4), Budget (MW-5), Sidecar (MW-8), Release or Version as read; -1 other names
//   Atlas.MultiWindowNative::Log(string)    -> one line in atlas.log
//   Atlas.MultiWindowNative::FreeMB()       -> largest free block of the process's user range in MB
//   Atlas.MultiWindowNative::CommitMB()     -> private commit of the process in MB, -1 unknown (MW-5: growth since load)
//   Atlas.MultiWindowNative::SlotsLen(string key) / SlotsChar(int) / SlotsWrite(string key, string text) -> the MW-8 sidecar
//     <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<key>.slots.jsonl (never in the .sims3), as freeze.cpp's place file
// Registered whatever the switches say (Track defaults to 0: the script half then starts nothing). Nothing here writes
// game memory or patches code; the only file written is the slots sidecar, and only with [MultiWindow] Sidecar=1.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define PSAPI_VERSION 2   // GetProcessMemoryInfo from kernel32 (K32GetProcessMemoryInfo): no psapi.lib
#include <psapi.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include "atlas_mem.h"
#include "selfscope.h"
#include "atlas_icall.h"

#define MW_VERSION 4   // 4: [MultiWindow] Sidecar, Slots* (MW-8); 3: [MultiWindow] Budget, CommitMB (MW-5); 2: [MultiWindow] Pager (MW-4)

static const DWORD kMwHostStamp = 0x52DEC247, kMwHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67 (as houseboat.cpp)

static wchar_t g_mwDir[MAX_PATH];
static int g_mwTrack, g_mwTestTier, g_mwRelease, g_mwPager, g_mwBudget, g_mwSidecar;

void AtlasLogV(const char* fmt, va_list a);   // atlas.cpp: the one writer of atlas.log
static void MwLog(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }

// EA's MonoString is {vtable, length, UTF-16 at +8}; non-ASCII becomes '_'
static void MwStr(const void* ms, char* out, size_t cap) {
  out[0] = 0;
  if (!ms || !AtlasReadable((DWORD_PTR)ms, 8)) return;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n > 4096 || !AtlasReadable((DWORD_PTR)ms + 8, (SIZE_T)n * 2)) return;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  size_t i = 0;
  for (; i < (size_t)n && i + 1 < cap; i++) out[i] = w[i] >= 0x20 && w[i] < 0x7F ? (char)w[i] : '_';
  out[i] = 0;
}

static int MwSwitchByName(const char* s) {
  if (!strcmp(s, "Track")) return g_mwTrack;
  if (!strcmp(s, "TestTier")) return g_mwTestTier;
  if (!strcmp(s, "Release")) return g_mwRelease;
  if (!strcmp(s, "Pager")) return g_mwPager;
  if (!strcmp(s, "Budget")) return g_mwBudget;
  if (!strcmp(s, "Sidecar")) return g_mwSidecar;
  if (!strcmp(s, "Version")) return MW_VERSION;
  return -1;
}
static int __cdecl IcMwSwitch(const void* name) { char s[64]; MwStr(name, s, sizeof s); return MwSwitchByName(s); }
static void __cdecl IcMwLog(const void* line) { char s[1024]; MwStr(line, s, sizeof s); MwLog("%s", s); }

// largest free region between lo and hi (VirtualQuery walk), in MB
static int MwLargestFreeMB(DWORD_PTR lo, DWORD_PTR hi) {
  SIZE_T best = 0;
  MEMORY_BASIC_INFORMATION mbi;
  for (DWORD_PTR p = lo; p < hi && VirtualQuery((LPCVOID)p, &mbi, sizeof mbi); ) {
    if (mbi.State == MEM_FREE && mbi.RegionSize > best) best = mbi.RegionSize;
    DWORD_PTR next = (DWORD_PTR)mbi.BaseAddress + mbi.RegionSize;
    if (next <= p) break;
    p = next;
  }
  return (int)(best >> 20);
}
static int __cdecl IcMwFreeMB() {
  SYSTEM_INFO si; GetSystemInfo(&si);
  return MwLargestFreeMB((DWORD_PTR)si.lpMinimumApplicationAddress, (DWORD_PTR)si.lpMaximumApplicationAddress);
}

static int __cdecl IcMwCommitMB() {
  PROCESS_MEMORY_COUNTERS_EX pmc; pmc.cb = sizeof pmc;
  if (!GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof pmc)) return -1;
  return (int)(pmc.PrivateUsage >> 20);
}

// ---- MW-8: the slots sidecar file ----
bool AtlasSidecarDir(wchar_t* out);   // seedsims.cpp: <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\ (trailing \)
enum { kMwSlotsMax = 16384 };
static char g_mwFile[kMwSlotsMax];
static int g_mwFileLen;

// EA's MonoString as ASCII, whole or not at all: its length, -1 when unreadable, not ASCII or too long for cap
static int MwText(const void* ms, char* out, int cap) {
  if (!ms || !AtlasReadable((DWORD_PTR)ms, 8)) return -1;
  int n = *(const int*)((const BYTE*)ms + 4);
  if (n < 0 || n >= cap || !AtlasReadable((DWORD_PTR)ms + 8, (SIZE_T)n * 2)) return -1;
  const wchar_t* w = (const wchar_t*)((const BYTE*)ms + 8);
  for (int i = 0; i < n; i++) { if (w[i] < 0x20 || w[i] >= 0x7F) return -1; out[i] = (char)w[i]; }
  out[n] = 0;
  return n;
}

// key = ParkCore.PlaceKey: 16 lower-case hex digits (the game guid), '-', 8 (hash of the save id); anything else is refused
static bool MwKeyOk(const char* k) {
  if (strlen(k) != 25 || k[16] != '-') return false;
  for (int i = 0; i < 25; i++) if (i != 16 && !((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'f'))) return false;
  return true;
}
static bool MwSlotsPath(const void* key, wchar_t* path) {
  char k[32]; wchar_t dir[MAX_PATH];
  if (MwText(key, k, sizeof k) < 0 || !MwKeyOk(k) || !AtlasSidecarDir(dir)) return false;
  int n = _snwprintf(path, MAX_PATH, L"%s%S.slots.jsonl", dir, k);
  return n > 0 && n < MAX_PATH - 8;   // room for ".tmp"
}
static int __cdecl IcMwSlotsLen(const void* key) {
  g_mwFileLen = 0;
  wchar_t path[MAX_PATH];
  if (!MwSlotsPath(key, path)) { MwLog("atlas:mw sidecar SKIP read: key or folder refused"); return -2; }
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? -1 : -2;
  DWORD n = GetFileSize(f, NULL), got = 0;
  int rc = -2;
  if (n != INVALID_FILE_SIZE && n <= (DWORD)kMwSlotsMax && ReadFile(f, g_mwFile, n, &got, NULL) && got == n) { g_mwFileLen = (int)n; rc = (int)n; }
  CloseHandle(f);
  return rc;
}
static int __cdecl IcMwSlotsChar(int i) { return i >= 0 && i < g_mwFileLen ? (unsigned char)g_mwFile[i] : -1; }
static int __cdecl IcMwSlotsWrite(const void* key, const void* text) {
  wchar_t path[MAX_PATH], tmp[MAX_PATH];
  if (!g_mwSidecar) return 9;   // the switch gates the only write of this file
  if (!MwSlotsPath(key, path)) return 1;
  static char body[kMwSlotsMax];
  int n = MwText(text, body, sizeof body);
  if (n <= 0) return 2;
  if (_snwprintf(tmp, MAX_PATH, L"%s.tmp", path) < 0) return 3;
  tmp[MAX_PATH - 1] = 0;
  HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return 4;
  DWORD put = 0;
  BOOL ok = WriteFile(f, body, (DWORD)n, &put, NULL) && put == (DWORD)n && FlushFileBuffers(f);
  CloseHandle(f);
  if (!ok) { DeleteFileW(tmp); return 5; }
  if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(tmp); return 6; }
  return 0;
}

static DWORD WINAPI MwBoot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_mwDir); ini[MAX_PATH - 1] = 0;
  g_mwTrack = (int)GetPrivateProfileIntW(L"MultiWindow", L"Track", 0, ini);
  g_mwTestTier = (int)GetPrivateProfileIntW(L"MultiWindow", L"TestTier", 0, ini);
  g_mwRelease = (int)GetPrivateProfileIntW(L"Kit", L"Release", 0, ini);
  g_mwPager = (int)GetPrivateProfileIntW(L"MultiWindow", L"Pager", 0, ini);
  g_mwBudget = (int)GetPrivateProfileIntW(L"MultiWindow", L"Budget", 0, ini);
  g_mwSidecar = (int)GetPrivateProfileIntW(L"MultiWindow", L"Sidecar", 0, ini);
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kMwHostStamp || size != kMwHostSize) { MwLog("atlas:mw SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X); tracker off", stamp, size); return 0; }
  static const AtlasIcall kIcs[] = { { "Atlas.MultiWindowNative::Switch", (const void*)IcMwSwitch }, { "Atlas.MultiWindowNative::Log", (const void*)IcMwLog },
                                     { "Atlas.MultiWindowNative::FreeMB", (const void*)IcMwFreeMB }, { "Atlas.MultiWindowNative::CommitMB", (const void*)IcMwCommitMB },
                                     { "Atlas.MultiWindowNative::SlotsLen", (const void*)IcMwSlotsLen }, { "Atlas.MultiWindowNative::SlotsChar", (const void*)IcMwSlotsChar },
                                     { "Atlas.MultiWindowNative::SlotsWrite", (const void*)IcMwSlotsWrite } };
  if (!AtlasIcallsAdd(kIcGroupMultiWindow, "multiwindow", kIcs, sizeof kIcs / sizeof kIcs[0])) { MwLog("atlas:mw internal calls not registered; tracker off"); return 0; }
  MwLog("atlas:mw native %d (Track=%d, TestTier=%d, Release=%d), %d internal calls registered", MW_VERSION, g_mwTrack, g_mwTestTier, g_mwRelease, (int)(sizeof kIcs / sizeof kIcs[0]));
  MwLog("atlas:mw switches Pager=%d Budget=%d Sidecar=%d (each needs Track=1; logging only)", g_mwPager, g_mwBudget, g_mwSidecar);
  return 0;
}

// ---- offline self-check: rundll32 atlas.asi,AtlasSelfCheckMultiWindow ----
static void MwSelfCheck() {
  int checks = 0, fails = 0;
  SelfCheckScope sc("multiwindow");   // the checks set the switches to read them back: put back to the ini values (selfscope.h)
  SC_DRIVEN(sc, g_mwTrack); SC_DRIVEN(sc, g_mwTestTier); SC_DRIVEN(sc, g_mwRelease); SC_DRIVEN(sc, g_mwPager); SC_DRIVEN(sc, g_mwBudget); SC_DRIVEN(sc, g_mwSidecar);
#define MW_CHECK(c, what) do { checks++; if (!(c)) { fails++; MwLog("atlas:mw self-check FAIL %s", what); } } while (0)
  g_mwTrack = 1; g_mwTestTier = 512; g_mwRelease = 0;
  MW_CHECK(MwSwitchByName("Track") == 1 && MwSwitchByName("TestTier") == 512 && MwSwitchByName("Release") == 0, "switch names map to their values");
  g_mwPager = 1; g_mwBudget = 1;
  MW_CHECK(MwSwitchByName("Pager") == 1 && MwSwitchByName("Budget") == 1, "MW-4 and MW-5 switch names");
  void* big = VirtualAlloc(NULL, 48 << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  int c0 = IcMwCommitMB();
  if (big) VirtualFree(big, 0, MEM_RELEASE);
  int c1 = IcMwCommitMB();
  MW_CHECK(c0 > 0 && (!big || c0 - c1 >= 40), "private commit read; 48 MB committed and released shows");
  g_mwSidecar = 1;
  MW_CHECK(MwSwitchByName("Sidecar") == 1, "MW-8 switch name");
  MW_CHECK(MwKeyOk("0123456789abcdef-89abcdef") && !MwKeyOk("0123456789ABCDEF-89abcdef") && !MwKeyOk("0123456789abcdef_89abcdef") && !MwKeyOk("..\\..\\6789abcdef-89abcdef")
           && !MwKeyOk("0123456789abcdef-89abcde") && !MwKeyOk("0123456789abcdef-89abcdef0") && !MwKeyOk(""), "sidecar key: 16 hex, '-', 8 hex, nothing else");
  // a MonoString image: {vtable, length, UTF-16}
  struct { void* vt; int len; wchar_t s[8]; } ms = { NULL, 3, L"a-9" }, wide = { NULL, 2, { L'a', 0x263A } };
  char tx[8];
  MW_CHECK(MwText(&ms, tx, sizeof tx) == 3 && !strcmp(tx, "a-9") && MwText(&ms, tx, 3) == -1 && MwText(&wide, tx, sizeof tx) == -1 && MwText(NULL, tx, sizeof tx) == -1,
           "sidecar text: whole or refused (too long, not ASCII, null)");
  g_mwSidecar = 0;
  MW_CHECK(IcMwSlotsWrite(&ms, &ms) == 9, "Sidecar=0: nothing is written");
  g_mwSidecar = 1;
  MW_CHECK(IcMwSlotsWrite(&ms, &ms) == 1 && IcMwSlotsLen(&ms) == -2 && IcMwSlotsChar(0) == -1, "a bad key is refused before any path is built");
  MW_CHECK(MwSwitchByName("Version") == MW_VERSION && MwSwitchByName("track") == -1 && MwSwitchByName("") == -1, "version, case-sensitive names, unknown -1");
  void* p = VirtualAlloc(NULL, 64 << 20, MEM_RESERVE, PAGE_NOACCESS);
  int whole = IcMwFreeMB();
  MW_CHECK(whole > 0, "largest free block > 0 MB");
  if (p) {
    // the reserved 64 MB is not free; a walk over just its range finds nothing free
    MW_CHECK(MwLargestFreeMB((DWORD_PTR)p, (DWORD_PTR)p + (64 << 20)) == 0, "a reserved range is not free");
    VirtualFree(p, 0, MEM_RELEASE);
    MW_CHECK(MwLargestFreeMB((DWORD_PTR)p, (DWORD_PTR)p + (64 << 20)) >= 64, "released: the range is free again");
  }
  char s[32]; MwStr(NULL, s, sizeof s);
  MW_CHECK(s[0] == 0, "null string reads empty");
  MW_CHECK(!sc.Finish(), "self-check leaves a live switch changed");
#undef MW_CHECK
  MwLog("atlas:mw self-check %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
}
#pragma comment(linker, "/EXPORT:AtlasSelfCheckMultiWindow=_AtlasSelfCheckMultiWindow@16")
extern "C" void CALLBACK AtlasSelfCheckMultiWindow(HWND, HINSTANCE, LPSTR, int) { MwSelfCheck(); }

// Runs before DllMain; the thread starts after the loader lock is released (as houseboat.cpp). Not a registry boot.
static struct MwStarter {
  MwStarter() {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&MwBoot, &self)) return;
    DWORD n = GetModuleFileNameW(self, g_mwDir, MAX_PATH);
    while (n && g_mwDir[n - 1] != L'\\') n--;
    if (!n) return;
    g_mwDir[n] = 0;
    HANDLE t = AtlasIcBoot(MwBoot);
    if (t) CloseHandle(t);
  }
} g_mwStarter;
