// Native half of the multi-window tracker log (docs/049 MW-1 / MW-3, docs/069). Reads [MultiWindow] and [Kit] Release
// from atlas.ini and registers internal calls for the script half (mods/atlas/src/MultiWindow.cs), group 15:
//   Atlas.MultiWindowNative::Switch(string) -> Track, TestTier, Pager (MW-4), Budget (MW-5), Release or Version as read; -1 other names
//   Atlas.MultiWindowNative::Log(string)    -> one line in atlas.log
//   Atlas.MultiWindowNative::FreeMB()       -> largest free block of the process's user range in MB
//   Atlas.MultiWindowNative::CommitMB()     -> private commit of the process in MB, -1 unknown (MW-5: growth since load)
// Registered whatever the switches say (Track defaults to 0: the script half then starts nothing). Nothing here writes
// game memory or patches code.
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

#define MW_VERSION 3   // 3: [MultiWindow] Budget, CommitMB (MW-5); 2: [MultiWindow] Pager (MW-4)

static const DWORD kMwHostStamp = 0x52DEC247, kMwHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67 (as houseboat.cpp)

static wchar_t g_mwDir[MAX_PATH];
static int g_mwTrack, g_mwTestTier, g_mwRelease, g_mwPager, g_mwBudget;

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

static DWORD WINAPI MwBoot(LPVOID) {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_mwDir); ini[MAX_PATH - 1] = 0;
  g_mwTrack = (int)GetPrivateProfileIntW(L"MultiWindow", L"Track", 0, ini);
  g_mwTestTier = (int)GetPrivateProfileIntW(L"MultiWindow", L"TestTier", 0, ini);
  g_mwRelease = (int)GetPrivateProfileIntW(L"Kit", L"Release", 0, ini);
  g_mwPager = (int)GetPrivateProfileIntW(L"MultiWindow", L"Pager", 0, ini);
  g_mwBudget = (int)GetPrivateProfileIntW(L"MultiWindow", L"Budget", 0, ini);
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kMwHostStamp || size != kMwHostSize) { MwLog("atlas:mw SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X); tracker off", stamp, size); return 0; }
  static const AtlasIcall kIcs[] = { { "Atlas.MultiWindowNative::Switch", (const void*)IcMwSwitch }, { "Atlas.MultiWindowNative::Log", (const void*)IcMwLog },
                                     { "Atlas.MultiWindowNative::FreeMB", (const void*)IcMwFreeMB }, { "Atlas.MultiWindowNative::CommitMB", (const void*)IcMwCommitMB } };
  if (!AtlasIcallsAdd(kIcGroupMultiWindow, "multiwindow", kIcs, sizeof kIcs / sizeof kIcs[0])) { MwLog("atlas:mw internal calls not registered; tracker off"); return 0; }
  MwLog("atlas:mw native %d (Track=%d, TestTier=%d, Release=%d), %d internal calls registered", MW_VERSION, g_mwTrack, g_mwTestTier, g_mwRelease, (int)(sizeof kIcs / sizeof kIcs[0]));
  MwLog("atlas:mw switches Pager=%d Budget=%d (each needs Track=1; logging only)", g_mwPager, g_mwBudget);
  return 0;
}

// ---- offline self-check: rundll32 atlas.asi,AtlasSelfCheckMultiWindow ----
static void MwSelfCheck() {
  int checks = 0, fails = 0;
  SelfCheckScope sc("multiwindow");   // the checks set the switches to read them back: put back to the ini values (selfscope.h)
  SC_DRIVEN(sc, g_mwTrack); SC_DRIVEN(sc, g_mwTestTier); SC_DRIVEN(sc, g_mwRelease); SC_DRIVEN(sc, g_mwPager); SC_DRIVEN(sc, g_mwBudget);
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
