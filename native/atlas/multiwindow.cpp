// Native half of the multi-window tracker log (docs/049 MW-1 / MW-3, docs/069). Reads [MultiWindow] and [Kit] Release
// from atlas.ini and registers internal calls for the script half (mods/atlas/src/MultiWindow.cs), group 15:
//   Atlas.MultiWindowNative::Switch(string) -> Track, TestTier, Pager (MW-4), Budget (MW-5), Sidecar (MW-8), Isolate (MW-6), SameSlot (MW-10), Release or Version as read; -1 other names
//   Atlas.MultiWindowNative::Log(string)    -> one line in atlas.log
//   Atlas.MultiWindowNative::FreeMB()       -> largest free block of the process's user range in MB
//   Atlas.MultiWindowNative::CommitMB()     -> private commit of the process in MB, -1 unknown (MW-5: growth since load)
//   Atlas.MultiWindowNative::Isolate(float x0, float z0, float x1, float z1, int on) -> the camera slot's live rectangle for the
//     MW-6 hooks; 1 when they are installed. IsoCount(int site) -> what site 0..4 skipped so far; 5 -> installed;
//     7 -> MW-10 segment rays clipped so far; 8 -> the MW-10 ray clip installed; 10 -> the MW-6 camera clamp installed
//   Atlas.MultiWindowNative::SlotsLen(string key) / SlotsChar(int) / SlotsWrite(string key, string text) -> the MW-8 sidecar
//     <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<key>.slots.jsonl (never in the .sims3), as freeze.cpp's place file
// Registered whatever the switches say (Track defaults to 0: the script half then starts nothing). The only file written
// is the slots sidecar, and only with [MultiWindow] Sidecar=1. The only code patched is MW-6's seven hook sites, and only
// with [MultiWindow] Isolate=1 (its four camera bound reads also with CameraClamp=1), and MW-10's 28 segment ray calls, only with [MultiWindow] RayClip=1 and SameSlot=1 (each
// through the patch registry, after its self-check and every shape matched).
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

#define MW_VERSION 8   // 8: Mask reads -4 / -5 (a slot's extra shift) and the test probe -6 ([MultiWindow] MaskProbe); 7: [MultiWindow] Mask, the armed mask of the slide (MW-2); 6: [MultiWindow] SameSlot (MW-10); 5: [MultiWindow] Isolate, render isolation hooks (MW-6); 4: [MultiWindow] Sidecar, Slots* (MW-8); 3: [MultiWindow] Budget, CommitMB (MW-5); 2: [MultiWindow] Pager (MW-4)

static const DWORD kMwHostStamp = 0x52DEC247, kMwHostSize = 0x00E5A000;  // TS3W.exe Steam 1.67 (as houseboat.cpp)

static wchar_t g_mwDir[MAX_PATH];
static int g_mwTrack, g_mwTestTier, g_mwRelease, g_mwPager, g_mwBudget, g_mwSidecar, g_mwIsolate, g_mwSameSlot, g_mwMask, g_mwMaskProbe, g_mwSimOnly;
int AtlasRebaseMask(int slot, int i0, int j0, int i1, int j1);   // rebase-mask.inl: arm (slot > 0), disarm (0), read (-1 .. -5), test probe (-6)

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
  if (!strcmp(s, "SimOnly")) return g_mwSimOnly;
  if (!strcmp(s, "Isolate")) return g_mwIsolate;
  if (!strcmp(s, "SameSlot")) return g_mwSameSlot;
  if (!strcmp(s, "Mask")) return g_mwMask;
  if (!strcmp(s, "MaskProbe")) return g_mwMask == 1 ? g_mwMaskProbe : 0;
  if (!strcmp(s, "Version")) return MW_VERSION;
  return -1;
}
// MW-2: the slide's mask. Mask=0: an arm is refused here (-90) without a line, and a read or a disarm answers 0 (nothing can be armed).
// The test probe (-6) is refused here (-90) unless MaskProbe=1 stands beside Mask=1: no slide and no other read reaches it
static int __cdecl IcMwMask(int slot, int i0, int j0, int i1, int j1) {
  if (slot == -6 && (g_mwMask != 1 || g_mwMaskProbe != 1)) return -90;
  return g_mwMask == 1 ? AtlasRebaseMask(slot, i0, j0, i1, j1) : slot > 0 ? -90 : 0;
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

// ---- MW-6: render isolation (docs/049 §3.4, G-561 / G-575 / G-577; Steam 1.67 sites, docs/handoff/mw-next-1204.md §6) ----
// Only the camera slot is drawn and counts as on screen. Five hooks test a position against one rectangle, the camera
// slot's live rectangle in EA metres (set by the script half), and take EA's own "not this one" path when it lies outside:
//   0 quadtree cull loop 0x6E4F90, at the object fetch 0x6E513D: bound sphere model+0x70 (x, y, z, r) -> next object 0x6E582C
//   1 linear cull loop 0x6E5880, at its layer-mask reject 0x6E5A07: the same sphere -> EA's reject target 0x6E6295
//   2 camera visibility helper 0x980D50 (feeds the agent on-screen byte): its sphere argument -> EA's "not visible" return
//   3 IC_World_IsObjectOnScreenImpl 0x78AAB0, the plane test call 0x78ABD3: its sphere argument -> 0 (off screen)
//   4 fog compute 0x6FE890, marker loop 0x6FE978: marker position +0x10 -> next marker 0x6FEB74
//   5 lot scoring (G-570): the scorer 0xC6C290's only call of the lot distance 0xC62D80, at 0xC6C5D7 (thiscall WM, point*,
//     lot*, float* distSq; ret 0xC; score in st0): a lot whose four corners (+0x134, world x, z pairs) all lie beyond one
//     edge -> distSq and score FLT_MAX. The scorer then sorts it last and its LOD-distance test fails, so it goes inactive
//     and leaves Max Active Lots to the camera slot. A lot of priority > 0 ([lot+0xC4], the focus lot, the lot under the
//     camera point) is activated whatever its distance, as EA does.
// A sphere is skipped only when it lies wholly outside the rectangle; a radius <= 0 or any NaN keeps EA's path (an unset
// bound is never culled). Render and on-screen answers only: no sim state is written (a lot's active state only adds its
// objects to the scene or takes them out, docs/049 §3.5). Rectangle off (the default, CAS, no camera location): every
// stub runs EA's path after one load and one compare.
// clamp (+20): the camera clamp (G-571, below) may use the rectangle: on, and wider and deeper than its two 50 m insets
struct MwRect { float x0, z0, x1, z1; DWORD on, clamp; };
static MwRect g_mwIsoBuf[2];
static MwRect* volatile g_mwIsoCur = &g_mwIsoBuf[0];   // the writer fills the idle buffer, then stores the pointer: no torn rectangle
static DWORD g_mwIsoCulled[7];                         // per site; plain adds on the render / main thread: a tally, not exact
static bool g_mwIsoInstalled;
static const float kMwCamInset = 50.0f;                // EA's camera clamp inset (0xFED328, read at 0x978CA7; docs/021 §8)

static void MwIsoSet(float x0, float z0, float x1, float z1, int on) {
  MwRect* idle = g_mwIsoCur == &g_mwIsoBuf[0] ? &g_mwIsoBuf[1] : &g_mwIsoBuf[0];
  idle->x0 = x0; idle->z0 = z0; idle->x1 = x1; idle->z1 = z1;
  idle->on = on && x0 < x1 && z0 < z1 ? 1 : 0;   // an empty or NaN rectangle never isolates
  idle->clamp = idle->on && x1 - x0 > 2 * kMwCamInset && z1 - z0 > 2 * kMwCamInset ? 1 : 0;   // narrower: EA's world box
  g_mwIsoCur = idle;
}
// the rule the stubs code, in C (the self-check holds the assembly to it)
static bool MwIsoRejects(const MwRect* r, float x, float z, float rad) {
  if (!r->on || !(rad > 0)) return false;
  return r->x0 - rad > x || x - rad > r->x1 || r->z0 - rad > z || z - rad > r->z1;
}
static bool MwIsoRejectsPoint(const MwRect* r, float x, float z) { return r->on && (r->x0 > x || x > r->x1 || r->z0 > z || z > r->z1); }
// 5: c = the lot's four corners (x, z pairs). Every test is "a > b", false on NaN: a NaN corner keeps EA's score.
static bool MwIsoRejectsLot(const MwRect* r, const float* c) {
  if (!r->on) return false;
  bool lx = true, hx = true, lz = true, hz = true;
  for (int k = 0; k < 4; k++) {
    const float x = c[2 * k], z = c[2 * k + 1];
    lx = lx && r->x0 > x; hx = hx && x > r->x1; lz = lz && r->z0 > z; hz = hz && z > r->z1;
  }
  return lx || hx || lz || hz;
}
static int __cdecl MwLotOut(DWORD lot) {
  if (!lot || !MwIsoRejectsLot(g_mwIsoCur, (const float*)(DWORD_PTR)(lot + 0x134))) return 0;
  g_mwIsoCulled[5]++;
  return 1;
}
static const float kMwLotFar = 3.4028235e38f;   // FLT_MAX: past any Lot LOD distance, last in the sort

// rc: a register holding g_mwIsoCur; jumps to keep when the rectangle is off
#define MW_ISO_ON(rc, keep) __asm mov rc, g_mwIsoCur __asm cmp dword ptr [rc + 16], 0 __asm je keep
// X, Z, R: the sphere's memory operands. Every reject test is "a > b" (ja), which is false on NaN. Uses xmm0, xmm1.
#define MW_ISO_SPHERE(X, Z, R, rc, keep, reject) \
  __asm movss xmm1, dword ptr R  __asm xorps xmm0, xmm0  __asm comiss xmm1, xmm0  __asm jbe keep \
  __asm movss xmm0, dword ptr [rc]  __asm subss xmm0, xmm1  __asm comiss xmm0, dword ptr X  __asm ja reject \
  __asm movss xmm0, dword ptr X  __asm subss xmm0, xmm1  __asm comiss xmm0, dword ptr [rc + 8]  __asm ja reject \
  __asm movss xmm0, dword ptr [rc + 4]  __asm subss xmm0, xmm1  __asm comiss xmm0, dword ptr Z  __asm ja reject \
  __asm movss xmm0, dword ptr Z  __asm subss xmm0, xmm1  __asm comiss xmm0, dword ptr [rc + 12]  __asm ja reject
// a point (fog marker): uses xmm0 only
#define MW_ISO_POINT(X, Z, rc, reject) \
  __asm movss xmm0, dword ptr [rc]  __asm comiss xmm0, dword ptr X  __asm ja reject \
  __asm movss xmm0, dword ptr X  __asm comiss xmm0, dword ptr [rc + 8]  __asm ja reject \
  __asm movss xmm0, dword ptr [rc + 4]  __asm comiss xmm0, dword ptr Z  __asm ja reject \
  __asm movss xmm0, dword ptr Z  __asm comiss xmm0, dword ptr [rc + 12]  __asm ja reject
// the cull loops are mid-function: xmm0 / xmm1 are kept (lea leaves the flags alone)
#define MW_ISO_SAVE __asm lea esp, [esp - 32] __asm movups xmmword ptr [esp], xmm0 __asm movups xmmword ptr [esp + 16], xmm1
#define MW_ISO_RESTORE __asm movups xmm0, xmmword ptr [esp] __asm movups xmm1, xmmword ptr [esp + 16] __asm lea esp, [esp + 32]

// 0: quadtree loop. At 0x6E513D EA loads the model (ecx) and then edx; eax, edi, the stack and the flags are as EA left
// them, flags are dead (the next flag user follows a call). Skipping lands on 0x6E582C, where EA's own box-test reject
// goes: it reloads everything it needs from the stack.
static __declspec(naked) void MwQuadStub() {
  __asm mov ecx, dword ptr [eax + edi * 4]   // displaced
  MW_ISO_ON(edx, q_keep)                     // edx is written by the displaced lea below
  MW_ISO_SAVE
  MW_ISO_SPHERE([ecx + 70h], [ecx + 78h], [ecx + 7Ch], edx, q_in, q_out)
  __asm q_in:
  MW_ISO_RESTORE
  __asm q_keep:
  __asm lea edx, [esp + 0C0h]                // displaced
  __asm push 0x006E5147
  __asm ret
  __asm q_out:
  MW_ISO_RESTORE
  __asm inc dword ptr [g_mwIsoCulled]
  __asm push 0x006E582C
  __asm ret
}
// 1: linear loop. The hook replaces EA's layer-mask reject "jne 0x6E6295" (flags from its cmp; ecx = the model, stored at
// [esp+0x98] just before; edx is dead). Our reject takes the same jump from the same state, so it is EA's own reject.
static __declspec(naked) void MwLinStub() {
  __asm jne l_ea                             // displaced: EA's layer mask says no
  MW_ISO_ON(edx, l_keep)
  MW_ISO_SAVE
  MW_ISO_SPHERE([ecx + 70h], [ecx + 78h], [ecx + 7Ch], edx, l_in, l_out)
  __asm l_in:
  MW_ISO_RESTORE
  __asm l_keep:
  __asm push 0x006E5A0D                      // EA's any-mask test (sets the flags itself)
  __asm ret
  __asm l_out:
  MW_ISO_RESTORE
  __asm inc dword ptr [g_mwIsoCulled + 4]
  __asm l_ea:
  __asm push 0x006E6295
  __asm ret
}
// 2: cdecl 0x980D50(camera, sphere*) -> al. Function entry: eax, edx, xmm and the flags are free.
static __declspec(naked) void MwSeenStub() {
  __asm mov eax, dword ptr [esp + 8]
  MW_ISO_ON(edx, s_in)
  MW_ISO_SPHERE([eax], [eax + 8], [eax + 12], edx, s_in, s_out)
  __asm s_in:
  __asm push ebp                             // displaced
  __asm mov ebp, esp
  __asm and esp, 0FFFFFFF0h
  __asm push 0x00980D56
  __asm ret
  __asm s_out:
  __asm inc dword ptr [g_mwIsoCulled + 8]
  __asm xor al, al                           // EA's own "not visible" answer (0x980D8C)
  __asm ret
}
// 3: in place of "call 0x68D130" (thiscall frustum, sphere*; ret 4) at 0x78ABD3
static __declspec(naked) void MwIcStub() {
  __asm mov eax, dword ptr [esp + 4]
  MW_ISO_ON(edx, i_in)
  MW_ISO_SPHERE([eax], [eax + 8], [eax + 12], edx, i_in, i_out)
  __asm i_in:
  __asm push 0x0068D130                      // EA's plane test with the arguments as they were
  __asm ret
  __asm i_out:
  __asm inc dword ptr [g_mwIsoCulled + 12]
  __asm xor al, al
  __asm ret 4
}
// 4: fog marker loop, eax = the marker. The displaced movss loads xmm0, so xmm0 is free; ecx is kept.
static __declspec(naked) void MwFogStub() {
  __asm push ecx
  MW_ISO_ON(ecx, f_in)
  MW_ISO_POINT([eax + 10h], [eax + 18h], ecx, f_out)
  __asm f_in:
  __asm pop ecx
  __asm movss xmm0, dword ptr [eax + 38h]    // displaced
  __asm push 0x006FE97D
  __asm ret
  __asm f_out:
  __asm pop ecx
  __asm inc dword ptr [g_mwIsoCulled + 16]
  __asm movss xmm0, dword ptr [eax + 38h]    // as on EA's own skip path
  __asm push 0x006FEB74
  __asm ret
}
// 5: in place of "call 0xC62D80" at 0xC6C5D7. On entry: [esp] = return, +4 point*, +8 lot*, +12 distSq*; ecx = EA's this.
// EA's caller reloads every register it uses after the call and pops the score with fstp; eax, edx and xmm are free here
// as at any call.
static __declspec(naked) void MwLotStub() {
  __asm push ecx
  __asm push dword ptr [esp + 12]            // the lot
  __asm call MwLotOut
  __asm add esp, 4
  __asm pop ecx
  __asm test eax, eax
  __asm jnz o_far
  __asm push 0x00C62D80                      // EA's distance with the arguments and return as they were
  __asm ret
  __asm o_far:
  __asm mov eax, dword ptr [esp + 12]
  __asm mov edx, dword ptr [kMwLotFar]
  __asm mov dword ptr [eax], edx             // distSq, as EA writes it
  __asm fld dword ptr [kMwLotFar]            // the score, as EA returns it
  __asm ret 0Ch
}
// 6 (G-564): EA's sound-event start 0x9442D0 reads the emitter position into [esp+0x30] (x +0x30, z +0x38) with the call
// at 0x944359, then drops the event when it lies over 200 m from the camera point (comiss at 0x944390, ja to its
// "return 0" epilogue 0x94493B). In place of the two movaps at 0x94435E: an emitter outside the camera rectangle takes
// that same epilogue; a NaN coordinate keeps EA's path. ecx is dead here (clobbered by that call, next written at
// 0x9443E4 / 0x9443F0 after another call); eax is saved; xmm0 is EA's to load next; the flags are set again at 0x944390.
// Body: ecx = the position (x, y, z); falls through to keep, or jumps to drop.
#define MW_AUDIO_BODY(keep, drop) \
  __asm mov eax, g_mwIsoCur  __asm cmp dword ptr [eax + 16], 0  __asm je keep \
  __asm movss xmm0, dword ptr [ecx]  __asm comiss xmm0, dword ptr [eax]  __asm jp keep  __asm jb drop \
  __asm comiss xmm0, dword ptr [eax + 8]  __asm ja drop \
  __asm movss xmm0, dword ptr [ecx + 8]  __asm comiss xmm0, dword ptr [eax + 4]  __asm jp keep  __asm jb drop \
  __asm comiss xmm0, dword ptr [eax + 12]  __asm ja drop
static __declspec(naked) void MwAudioStub() {
  __asm push eax
  __asm lea ecx, [esp + 4 + 30h]
  MW_AUDIO_BODY(a_keep, a_drop)
  __asm a_keep:
  __asm pop eax
  __asm movaps xmm1, xmmword ptr [edi + 60h]   // EA's two instructions
  __asm movaps xmm0, xmmword ptr [esp + 30h]
  __asm push 0x00944367
  __asm ret
  __asm a_drop:
  __asm inc dword ptr [g_mwIsoCulled + 24]
  __asm pop eax
  __asm push 0x0094493B                         // EA's own drop: pop edi, esi, ebx; return 0
  __asm ret
}
// the same body on a C call, for the self-check: 1 = dropped
static __declspec(naked) int __cdecl MwAudioAsm(const float*) {
  __asm mov ecx, dword ptr [esp + 4]
  MW_AUDIO_BODY(t_keep, t_drop)
  __asm t_keep:
  __asm xor eax, eax
  __asm ret
  __asm t_drop:
  __asm mov eax, 1
  __asm ret
}
// ---- MW-6 camera clamp (G-571; docs/021 §8, docs/049 §6.6) ----
// EA's main camera update 0x976FC0 clamps its target to [WM+0xB4 + 50, WM+0xBC - 50] x [WM+0xB8 + 50, WM+0xC0 - 50]
// (edi = WM, loaded from [0x11ECBC4] at 0x978AF5), reading each bound with one 8-byte "movss xmm0, [edi+N]": 0x978CD3
// (+0xB8), 0x978D08 (+0xB4), 0x978D53 (+0xC0), 0x978DA7 (+0xBC). With [MultiWindow] CameraClamp=1 each read takes the
// camera rectangle's matching edge (MwRect has EA's order: rect + N - 0xB4) while the rectangle's clamp flag is set, so
// the target stays 50 m inside the camera slot. eax is live there and kept; the flags are dead (the next flag user is a
// sar / and before any jump). Camera only: nothing else reads these loads.
#define MW_CLAMP_BODY(N, ea, done) \
  __asm push eax  __asm mov eax, g_mwIsoCur  __asm cmp dword ptr [eax + 20], 0  __asm je ea \
  __asm movss xmm0, dword ptr [eax + (N - 0B4h)]  __asm pop eax  __asm jmp done \
  __asm ea:  __asm pop eax  __asm movss xmm0, dword ptr [edi + N] \
  __asm done:
static __declspec(naked) void MwCamZ0() { MW_CLAMP_BODY(0B8h, z0_ea, z0_ok) __asm push 0x00978CDB __asm ret }
static __declspec(naked) void MwCamX0() { MW_CLAMP_BODY(0B4h, x0_ea, x0_ok) __asm push 0x00978D10 __asm ret }
static __declspec(naked) void MwCamZ1() { MW_CLAMP_BODY(0C0h, z1_ea, z1_ok) __asm push 0x00978D5B __asm ret }
static __declspec(naked) void MwCamX1() { MW_CLAMP_BODY(0BCh, x1_ea, x1_ok) __asm push 0x00978DAF __asm ret }
// the same body on a C call, for the self-check: edi = a fake WM, eax = a marker; *out = what the camera update reads;
// returns eax as the body left it
#define MW_CLAMP_TEST(name, N) \
static __declspec(naked) DWORD __cdecl name(const BYTE*, float*) { \
  __asm push edi  __asm mov edi, dword ptr [esp + 8]  __asm mov eax, 5A5A1234h \
  MW_CLAMP_BODY(N, t_ea, t_ok) \
  __asm mov ecx, dword ptr [esp + 12]  __asm movss dword ptr [ecx], xmm0  __asm pop edi  __asm ret }
MW_CLAMP_TEST(MwCamAsmX0, 0B4h)
MW_CLAMP_TEST(MwCamAsmZ0, 0B8h)
MW_CLAMP_TEST(MwCamAsmX1, 0BCh)
MW_CLAMP_TEST(MwCamAsmZ1, 0C0h)
static bool g_mwClampInstalled;
// the same macros on a C call, for the self-check: bit 0 = rejected, bit 1 = xmm0 / xmm1 came back unchanged
static __declspec(naked) int __cdecl MwIsoAsmSphere(const float*) {
  __asm mov ecx, dword ptr [esp + 4]
  __asm mov eax, 3F800000h
  __asm movd xmm0, eax
  __asm mov eax, 40000000h
  __asm movd xmm1, eax
  MW_ISO_ON(edx, a_keep)
  MW_ISO_SAVE
  MW_ISO_SPHERE([ecx], [ecx + 8], [ecx + 12], edx, a_in, a_out)
  __asm a_in:
  MW_ISO_RESTORE
  __asm a_keep:
  __asm xor ecx, ecx
  __asm jmp a_end
  __asm a_out:
  MW_ISO_RESTORE
  __asm mov ecx, 1
  __asm a_end:
  __asm movd eax, xmm0
  __asm cmp eax, 3F800000h
  __asm jne a_ret
  __asm movd eax, xmm1
  __asm cmp eax, 40000000h
  __asm jne a_ret
  __asm or ecx, 2
  __asm a_ret:
  __asm mov eax, ecx
  __asm ret
}
static __declspec(naked) int __cdecl MwIsoAsmPoint(const float*) {
  __asm mov eax, dword ptr [esp + 4]
  __asm push ecx
  MW_ISO_ON(ecx, p_in)
  MW_ISO_POINT([eax], [eax + 8], ecx, p_out)
  __asm p_in:
  __asm pop ecx
  __asm xor eax, eax
  __asm ret
  __asm p_out:
  __asm pop ecx
  __asm mov eax, 1
  __asm ret
}

// op: 0xE9 a jmp to the stub with no-ops after it, 0xE8 a call in place of EA's call
struct MwHook { const char* name; DWORD addr; BYTE len; BYTE op; BYTE want[10]; void* to; };
static const MwHook kMwHooks[] = {
  { "quadtree cull fetch 0x6E513D", 0x006E513D, 10, 0xE9, { 0x8B, 0x0C, 0xB8, 0x8D, 0x94, 0x24, 0xC0, 0x00, 0x00, 0x00 }, (void*)MwQuadStub },
  { "linear cull mask reject 0x6E5A07", 0x006E5A07, 6, 0xE9, { 0x0F, 0x85, 0x88, 0x08, 0x00, 0x00 }, (void*)MwLinStub },
  { "camera visibility 0x980D50", 0x00980D50, 6, 0xE9, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0 }, (void*)MwSeenStub },
  { "on-screen plane test call 0x78ABD3", 0x0078ABD3, 5, 0xE8, { 0xE8, 0x58, 0x25, 0xF0, 0xFF }, (void*)MwIcStub },
  { "fog marker 0x6FE978", 0x006FE978, 5, 0xE9, { 0xF3, 0x0F, 0x10, 0x40, 0x38 }, (void*)MwFogStub },
  { "lot scoring distance call 0xC6C5D7", 0x00C6C5D7, 5, 0xE8, { 0xE8, 0xA4, 0x67, 0xFF, 0xFF }, (void*)MwLotStub },
  { "sound event position 0x94435E", 0x0094435E, 9, 0xE9, { 0x0F, 0x28, 0x4F, 0x60, 0x0F, 0x28, 0x44, 0x24, 0x30 }, (void*)MwAudioStub } };
enum { kMwHookN = sizeof kMwHooks / sizeof kMwHooks[0] };
// EA code the stubs return into or rely on, read only
struct MwShape { const char* name; DWORD addr; BYTE len; BYTE want[8]; };
static const MwShape kMwShapes[] = {
  { "quadtree resume 0x6E5147", 0x006E5147, 4, { 0x89, 0x7C, 0x24, 0x14 } },
  { "quadtree next object 0x6E582C", 0x006E582C, 7, { 0x8B, 0x44, 0x24, 0x78, 0x83, 0xC0, 0x04 } },
  { "linear model store 0x6E5A00", 0x006E5A00, 7, { 0x89, 0x8C, 0x24, 0x98, 0x00, 0x00, 0x00 } },
  { "linear resume 0x6E5A0D", 0x006E5A0D, 4, { 0x85, 0x44, 0x24, 0x74 } },
  { "linear next object 0x6E6295", 0x006E6295, 7, { 0x8B, 0x8C, 0x24, 0x90, 0x00, 0x00, 0x00 } },
  { "camera visibility body 0x980D56", 0x00980D56, 3, { 0x83, 0xEC, 0x2C } },
  { "camera visibility not-visible return 0x980D8C", 0x00980D8C, 7, { 0x32, 0xC0, 0x5E, 0x8B, 0xE5, 0x5D, 0xC3 } },
  { "frustum plane test 0x68D130", 0x0068D130, 6, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0 } },
  { "frustum plane test ret 4 0x68D1EF", 0x0068D1EF, 3, { 0xC2, 0x04, 0x00 } },
  { "fog marker compare 0x6FE97D", 0x006FE97D, 8, { 0x0F, 0x2F, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00 } },
  { "fog marker next 0x6FEB74", 0x006FEB74, 5, { 0x8B, 0x40, 0x40, 0x85, 0xC0 } },
  { "lot distance 0xC62D80", 0x00C62D80, 6, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0 } },
  { "lot distance ret 0xC 0xC63034", 0x00C63034, 3, { 0xC2, 0x0C, 0x00 } },
  { "scorer after the call: fstp score 0xC6C5DC", 0x00C6C5DC, 8, { 0x8B, 0x54, 0x24, 0x7C, 0x8B, 0x4C, 0x24, 0x34 } },
  { "sound event position read call 0x944359", 0x00944359, 5, { 0xE8, 0xE2, 0x52, 0x01, 0x00 } },
  { "sound event resume 0x944367", 0x00944367, 3, { 0x0F, 0x5C, 0xC1 } },
  { "sound event 200 m drop 0x944390", 0x00944390, 8, { 0x0F, 0x2F, 0x05, 0x44, 0x36, 0x04, 0x01, 0x0F } },
  { "sound event return 0 0x94493B", 0x0094493B, 8, { 0x5F, 0x5E, 0x33, 0xC0, 0x5B, 0x8B, 0xE5, 0x5D } } };
// the camera clamp's four bound reads (G-571), installed after the isolate hooks with [MultiWindow] CameraClamp=1
static const MwHook kMwCamHooks[] = {
  { "camera clamp z0 read 0x978CD3", 0x00978CD3, 8, 0xE9, { 0xF3, 0x0F, 0x10, 0x87, 0xB8, 0x00, 0x00, 0x00 }, (void*)MwCamZ0 },
  { "camera clamp x0 read 0x978D08", 0x00978D08, 8, 0xE9, { 0xF3, 0x0F, 0x10, 0x87, 0xB4, 0x00, 0x00, 0x00 }, (void*)MwCamX0 },
  { "camera clamp z1 read 0x978D53", 0x00978D53, 8, 0xE9, { 0xF3, 0x0F, 0x10, 0x87, 0xC0, 0x00, 0x00, 0x00 }, (void*)MwCamZ1 },
  { "camera clamp x1 read 0x978DA7", 0x00978DA7, 8, 0xE9, { 0xF3, 0x0F, 0x10, 0x87, 0xBC, 0x00, 0x00, 0x00 }, (void*)MwCamX1 } };
enum { kMwCamHookN = sizeof kMwCamHooks / sizeof kMwCamHooks[0] };
static const MwShape kMwCamShapes[] = {
  { "camera WM load 0x978AF5", 0x00978AF5, 6, { 0x8B, 0x3D, 0xC4, 0xCB, 0x1E, 0x01 } },
  { "camera inset load 0x978CA7", 0x00978CA7, 8, { 0xF3, 0x0F, 0x10, 0x25, 0x28, 0xD3, 0xFE, 0x00 } },
  { "camera resume 0x978CDB", 0x00978CDB, 4, { 0xF3, 0x0F, 0x58, 0xC4 } },
  { "camera resume 0x978D10", 0x00978D10, 6, { 0xF3, 0x0F, 0x11, 0x6C, 0x24, 0x0C } },
  { "camera resume 0x978D5B", 0x00978D5B, 8, { 0xF3, 0x0F, 0x11, 0x6C, 0x24, 0x14, 0x8B, 0xD0 } },
  { "camera resume 0x978DAF", 0x00978DAF, 4, { 0x8B, 0xD0, 0xF7, 0xD2 } } };

// the bytes a hook writes at `at`
static void MwHookBytes(const MwHook* h, const BYTE* at, BYTE* put) {
  memset(put, 0x90, 10);
  put[0] = h->op;
  DWORD rel = (DWORD)(DWORD_PTR)h->to - ((DWORD)(DWORD_PTR)at + 5);
  memcpy(put + 1, &rel, 4);
}
// NULL = written and read back
static const char* MwPoke(BYTE* at, const BYTE* bytes, BYTE len) {
  DWORD old = 0;
  if (!VirtualProtect(at, len, PAGE_EXECUTE_READWRITE, &old)) return "VirtualProtect failed";
  memcpy(at, bytes, len);
  VirtualProtect(at, len, old, &old);
  FlushInstructionCache(GetCurrentProcess(), at, len);
  return memcmp(at, bytes, len) ? "read-back differs" : NULL;
}

static int g_mwChecks, g_mwFails;
static const char* g_mwFirstFail;   // the first failed check of the last isolation self-check: named on the stand-down line
static void MwIsoChk(bool ok, const char* what) { g_mwChecks++; if (!ok) { g_mwFails++; if (!g_mwFirstFail) g_mwFirstFail = what; MwLog("atlas:mw isolate self-check FAIL %s", what); } }

// no game needed: at install before any hook is written, and in rundll32 atlas.asi,AtlasSelfCheckMultiWindow
static bool MwIsoSelfCheck() {
  g_mwChecks = g_mwFails = 0; g_mwFirstFail = NULL;
  SelfCheckScope sc("multiwindow-isolate");
  SC_KEEP(sc, g_mwIsoBuf); SC_KEEP(sc, g_mwIsoCur); SC_KEEP(sc, g_mwIsoCulled);
  MwRect* const cur0 = g_mwIsoCur; const MwRect buf0[2] = { g_mwIsoBuf[0], g_mwIsoBuf[1] };
  __declspec(align(16)) float s[4] = { 200, 0, 300, 10 };
  MwIsoSet(100, 200, 300, 400, 0);
  MwIsoChk(MwIsoAsmSphere(s) == 2 && !MwIsoRejects(g_mwIsoCur, 5000, 5000, 1), "rectangle off: nothing is skipped");
  MwRect* a = g_mwIsoCur;
  MwIsoSet(100, 200, 300, 400, 1);
  MwIsoChk(g_mwIsoCur != a && g_mwIsoCur->on == 1 && a->on == 0, "a new rectangle goes to the idle buffer, then the pointer flips");
  struct { float x, z, r; int out; const char* what; } t[] = {
    { 200, 300, 10, 0, "inside" }, { 95, 300, 10, 0, "overlaps the low x edge" }, { 89, 300, 10, 1, "wholly below x0" }, { 90, 300, 10, 0, "touching x0 stays" },
    { 311, 300, 10, 1, "wholly above x1" }, { 310, 300, 10, 0, "touching x1 stays" }, { 200, 189, 10, 1, "wholly below z0" }, { 200, 411, 10, 1, "wholly above z1" },
    { 200, 405, 10, 0, "overlaps the high z edge" }, { 5000, 5000, 0, 0, "radius 0: an unset bound is kept" }, { 5000, 5000, -1, 0, "negative radius kept" },
    { 5000, 5000, 6000, 0, "a huge sphere overlaps" }, { 50, 300, 1e30f, 0, "radius 1e30 kept" } };
  for (int i = 0; i < (int)(sizeof t / sizeof t[0]); i++) {
    s[0] = t[i].x; s[2] = t[i].z; s[3] = t[i].r;
    MwIsoChk(MwIsoAsmSphere(s) == (t[i].out | 2) && MwIsoRejects(g_mwIsoCur, t[i].x, t[i].z, t[i].r) == (t[i].out != 0), t[i].what);
  }
  const DWORD nanBits = 0x7FC00000; float nan; memcpy(&nan, &nanBits, 4);
  s[0] = nan; s[2] = 300; s[3] = 10; bool n1 = MwIsoAsmSphere(s) == 2 && !MwIsoRejects(g_mwIsoCur, nan, 300, 10);
  s[0] = 5000; s[2] = nan; bool n2 = MwIsoAsmSphere(s) == 3 && MwIsoRejects(g_mwIsoCur, 5000, nan, 10);
  s[2] = 5000; s[3] = nan; bool n3 = MwIsoAsmSphere(s) == 2 && !MwIsoRejects(g_mwIsoCur, 5000, 5000, nan);
  MwIsoChk(n1 && n3, "NaN x or NaN radius: kept");
  MwIsoChk(n2, "a NaN z with x wholly outside is still skipped by x alone");
  // the assembly against the C rule: values on a 0.25 grid, so both compute them exactly
  DWORD seed = 561; int diff = 0, outs = 0, kept = 0, edge = 0;
  for (int i = 0; i < 20000; i++) {
    seed = seed * 1664525 + 1013904223; s[0] = (float)((int)(seed >> 16) % 2400 - 400) * 0.25f;
    seed = seed * 1664525 + 1013904223; s[2] = (float)((int)(seed >> 16) % 2400 - 400) * 0.25f;
    seed = seed * 1664525 + 1013904223; s[3] = (float)((int)(seed >> 16) % 300 - 20) * 0.25f;
    const int r = MwIsoAsmSphere(s); const bool c = MwIsoRejects(g_mwIsoCur, s[0], s[2], s[3]);
    if (r != ((c ? 1 : 0) | 2)) diff++;
    if (c) outs++; else kept++;
    // mutation case: a rule that also skips a touching sphere (>=) must differ somewhere, or the set has no edge cases
    const MwRect* q = g_mwIsoCur;
    if (s[3] > 0 && !c && (q->x0 - s[3] >= s[0] || s[0] - s[3] >= q->x1 || q->z0 - s[3] >= s[2] || s[2] - s[3] >= q->z1)) edge++;
  }
  MwIsoChk(diff == 0 && outs > 2000 && kept > 2000, "20000 spheres: the stub test equals the C rule and keeps xmm0 / xmm1");
  MwIsoChk(edge > 0, "the 20000 spheres include touching ones (a >= rule would be caught)");
  __declspec(align(16)) float p[4] = { 200, 0, 300, 0 };
  bool pt = MwIsoAsmPoint(p) == 0 && !MwIsoRejectsPoint(g_mwIsoCur, 200, 300);
  p[0] = 99; pt = pt && MwIsoAsmPoint(p) == 1 && MwIsoRejectsPoint(g_mwIsoCur, 99, 300);
  p[0] = 100; pt = pt && MwIsoAsmPoint(p) == 0;
  p[0] = 301; pt = pt && MwIsoAsmPoint(p) == 1;
  p[0] = 200; p[2] = 199; pt = pt && MwIsoAsmPoint(p) == 1;
  p[2] = 401; pt = pt && MwIsoAsmPoint(p) == 1 && MwIsoRejectsPoint(g_mwIsoCur, 200, 401);
  p[2] = nan; pt = pt && MwIsoAsmPoint(p) == 0;
  MwIsoChk(pt, "fog marker point: outside each edge skipped, on an edge or NaN kept");
  MwIsoSet(100, 200, 300, 400, 0);
  p[0] = 99; p[2] = 300;
  MwIsoChk(MwIsoAsmPoint(p) == 0, "rectangle off: no marker is skipped");
  MwIsoSet(300, 200, 100, 400, 1); bool e1 = g_mwIsoCur->on == 0;
  MwIsoSet(nan, 200, 100, 400, 1);
  MwIsoChk(e1 && g_mwIsoCur->on == 0, "an empty or NaN rectangle never isolates");
  // 5: lot corners against the rectangle, then the stub's far answer on a fake lot (its other path enters EA's code)
  MwIsoSet(100, 200, 300, 400, 1);
  struct { float c[8]; bool out; const char* what; } lt[] = {
    { { 150, 250, 160, 250, 160, 260, 150, 260 }, false, "lot inside" },
    { { 90, 250, 99, 250, 99, 260, 90, 260 }, true, "lot wholly below x0" },
    { { 90, 250, 101, 250, 101, 260, 90, 260 }, false, "lot across x0" },
    { { 90, 250, 100, 250, 100, 260, 90, 260 }, false, "lot touching x0 stays" },
    { { 301, 250, 310, 250, 310, 260, 301, 260 }, true, "lot wholly above x1" },
    { { 150, 180, 160, 180, 160, 199, 150, 199 }, true, "lot wholly below z0" },
    { { 150, 401, 160, 401, 160, 420, 150, 420 }, true, "lot wholly above z1" },
    { { 95, 205, 105, 195, 95, 185, 85, 195 }, false, "a turned lot past the corner but on no one side: kept" },
    { { 90, 250, nan, 250, 99, 260, 90, 260 }, false, "a NaN corner: kept" } };
  bool lk = true;
  for (int i = 0; i < (int)(sizeof lt / sizeof lt[0]); i++) { const bool r = MwIsoRejectsLot(g_mwIsoCur, lt[i].c); if (r != lt[i].out) { lk = false; MwLog("atlas:mw isolate self-check lot case: %s", lt[i].what); } }
  MwIsoChk(lk, "lot corners: wholly beyond one edge is skipped, across, touching, turned or NaN kept");
  typedef float (__fastcall *MwLotFn)(DWORD self, DWORD unused, const float* pt, DWORD lot, float* distSq);   // thiscall, ret 0xC
  __declspec(align(16)) BYTE fake[0x160]; memset(fake, 0, sizeof fake);
  memcpy(fake + 0x134, lt[1].c, sizeof lt[1].c);
  __declspec(align(16)) float lpt[4] = { 0, 0, 0, 1 }; float dsq = 0;
  const DWORD c5 = g_mwIsoCulled[5];
  const float lsc = ((MwLotFn)(void*)MwLotStub)(0x1234, 0, lpt, (DWORD)(DWORD_PTR)fake, &dsq);
  MwIsoChk(lsc == kMwLotFar && dsq == kMwLotFar && g_mwIsoCulled[5] == c5 + 1, "lot stub: a lot outside gets FLT_MAX as score and distSq, ret 0xC");
  g_mwIsoCulled[5] = c5;   // the live tally stays as the game left it
  MwIsoSet(100, 200, 300, 400, 0);
  MwIsoChk(!MwLotOut((DWORD)(DWORD_PTR)fake) && !MwLotOut(0), "rectangle off or no lot: EA's score");
  // sound events (G-564): the stub body on positions (x, y, z) against the rectangle (100, 200)-(300, 400)
  {
    struct { float p[3]; int drop; } au[] = {
      { { 150, 9, 250 }, 0 }, { { 100, 0, 200 }, 0 }, { { 300, 0, 400 }, 0 },     // inside, on the low and the high corner
      { { 99, 0, 250 }, 1 }, { { 301, 0, 250 }, 1 }, { { 150, 0, 199 }, 1 }, { { 150, 0, 401 }, 1 },   // past each edge
      { { nan, 0, 250 }, 0 }, { { 150, 0, nan }, 0 } };                            // NaN: EA's path
    bool ok = true;
    MwIsoSet(100, 200, 300, 400, 1);
    for (int k = 0; k < (int)(sizeof au / sizeof au[0]); k++) ok = ok && MwAudioAsm(au[k].p) == au[k].drop;
    MwIsoSet(100, 200, 300, 400, 0);
    ok = ok && MwAudioAsm(au[3].p) == 0;
    MwIsoChk(ok, "sound event: a position past one edge of the camera rectangle is dropped; inside, on an edge, NaN or the rectangle off keep EA's path");
  }
  // camera clamp: the stubs' body against a fake WM (EA's world box at +0xB4)
  {
    __declspec(align(16)) BYTE wm[0xD0]; memset(wm, 0, sizeof wm);
    float* box = (float*)(wm + 0xB4); box[0] = -10; box[1] = -20; box[2] = 5000; box[3] = 6000;
    typedef DWORD (__cdecl *MwCamFn)(const BYTE*, float*);
    const MwCamFn fn[4] = { MwCamAsmX0, MwCamAsmZ0, MwCamAsmX1, MwCamAsmZ1 };   // EA's order: x0, z0, x1, z1
    const float rim[4] = { 100, 200, 300, 400 };
    bool ck = true; float o;
    MwIsoSet(100, 200, 300, 400, 1);
    ck = ck && g_mwIsoCur->clamp == 1;
    for (int k = 0; k < 4; k++) { o = 0; ck = ck && fn[k](wm, &o) == 0x5A5A1234 && o == rim[k]; }
    MwIsoChk(ck, "camera clamp: a rectangle wider and deeper than 100 m gives each read its edge; eax kept");
    ck = true;
    MwIsoSet(100, 200, 200, 400, 1);   // 100 m wide: no room inside the two insets
    ck = ck && g_mwIsoCur->on == 1 && g_mwIsoCur->clamp == 0;
    for (int k = 0; k < 4; k++) { o = 0; ck = ck && fn[k](wm, &o) == 0x5A5A1234 && o == box[k]; }
    MwIsoSet(100, 200, 300, 400, 0);
    for (int k = 0; k < 4; k++) { o = 0; ck = ck && fn[k](wm, &o) == 0x5A5A1234 && o == box[k]; }
    MwIsoChk(ck, "camera clamp: rectangle off or 100 m or narrower: EA's world box");
  }
  // hook bytes on a buffer
  BYTE buf[16], put[10]; bool hk = true;
  for (int i = 0; i < kMwHookN; i++) {
    const MwHook* h = &kMwHooks[i];
    memcpy(buf, h->want, h->len);
    MwHookBytes(h, buf, put);
    hk = hk && h->len >= 5 && h->len <= 10 && (h->op == 0xE9 || h->op == 0xE8) && h->addr >= 0x00401000 && h->addr < 0x0125A000 && h->to
      && !MwPoke(buf, put, h->len) && buf[0] == h->op && (DWORD)(DWORD_PTR)buf + 5 + *(DWORD*)(buf + 1) == (DWORD)(DWORD_PTR)h->to
      && (h->op == 0xE8 ? h->len == 5 && h->want[0] == 0xE8 : true);
    for (int k = 5; k < h->len; k++) hk = hk && buf[k] == 0x90;
    hk = hk && !MwPoke(buf, h->want, h->len) && !memcmp(buf, h->want, h->len);
  }
  for (int i = 0; i < kMwCamHookN; i++) {
    const MwHook* h = &kMwCamHooks[i];
    memcpy(buf, h->want, h->len);
    MwHookBytes(h, buf, put);
    hk = hk && h->len == 8 && h->op == 0xE9 && h->to && !MwPoke(buf, put, h->len) && buf[0] == 0xE9
      && (DWORD)(DWORD_PTR)buf + 5 + *(DWORD*)(buf + 1) == (DWORD)(DWORD_PTR)h->to && buf[5] == 0x90 && buf[6] == 0x90 && buf[7] == 0x90;
    hk = hk && !MwPoke(buf, h->want, h->len) && !memcmp(buf, h->want, h->len);
  }
  MwIsoChk(hk, "each hook: a jmp or call rel32 to its stub, no-ops after, and the roll-back restores EA's bytes");
  g_mwIsoBuf[0] = buf0[0]; g_mwIsoBuf[1] = buf0[1]; g_mwIsoCur = cur0;
  MwIsoChk(!sc.Finish(), "self-check leaves the live rectangle changed");
  MwLog("atlas:mw isolate self-check %s (%d checks, %d failed)", g_mwFails ? "FAIL" : "PASS", g_mwChecks, g_mwFails);
  return g_mwFails == 0;
}

static bool MwSteam167() {
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  return *(const DWORD*)(nt + 8) == kMwHostStamp && *(const DWORD*)(nt + 0x50) == kMwHostSize;
}

// The camera clamp (G-571): run by MwIsoInstall once its hooks are in (the clamp reads Isolate's rectangle and was
// self-checked with it), with [MultiWindow] CameraClamp=1. All four reads or none.
static bool MwCamInstall(const wchar_t* ini) {
  if ((int)GetPrivateProfileIntW(L"MultiWindow", L"CameraClamp", 0, ini) != 1) return false;
  bool ok = AtlasReadable(0x00FED328, 4) && *(const float*)(DWORD_PTR)0x00FED328 == kMwCamInset;
  if (!ok) MwLog("atlas:mw camera clamp shape-mismatch site=inset 0xFED328 is not 50");
  for (int i = 0; i < kMwCamHookN; i++)
    if (!AtlasReadable(kMwCamHooks[i].addr, kMwCamHooks[i].len) || memcmp((void*)(DWORD_PTR)kMwCamHooks[i].addr, kMwCamHooks[i].want, kMwCamHooks[i].len)) { ok = false; MwLog("atlas:mw camera clamp shape-mismatch site=%s (another module's patch or another game build)", kMwCamHooks[i].name); }
  for (int i = 0; i < (int)(sizeof kMwCamShapes / sizeof kMwCamShapes[0]); i++)
    if (!AtlasReadable(kMwCamShapes[i].addr, kMwCamShapes[i].len) || memcmp((void*)(DWORD_PTR)kMwCamShapes[i].addr, kMwCamShapes[i].want, kMwCamShapes[i].len)) { ok = false; MwLog("atlas:mw camera clamp shape-mismatch site=%s", kMwCamShapes[i].name); }
  if (!ok) { MwLog("atlas:mw camera clamp SKIP shape mismatch: no hook written"); return false; }
  for (int i = 0; i < kMwCamHookN; i++) {
    BYTE put[10]; BYTE* at = (BYTE*)(DWORD_PTR)kMwCamHooks[i].addr;
    MwHookBytes(&kMwCamHooks[i], at, put);
    const char* why = MwPoke(at, put, kMwCamHooks[i].len);
    if (!why) continue;
    MwLog("atlas:mw camera clamp FAULT step=install site=%s %s: rolling back", kMwCamHooks[i].name, why);
    for (int k = i; k >= 0; k--) MwPoke((BYTE*)(DWORD_PTR)kMwCamHooks[k].addr, kMwCamHooks[k].want, kMwCamHooks[k].len);
    return false;
  }
  g_mwClampInstalled = true;
  MwLog("atlas:mw camera clamp installed: %d bound reads of the camera update, %d shapes; the target stays 50 m inside the camera rectangle while it is set",
        (int)kMwCamHookN, (int)(sizeof kMwCamShapes / sizeof kMwCamShapes[0]));
  return true;
}

// Patch registry install (atlas.cpp): all six hooks or none. false = nothing was written.
typedef bool (*AtlasInstallFn)();
void AtlasPatchRegister(const char* name, AtlasInstallFn fn);
static bool MwIsoInstall() {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_mwDir); ini[MAX_PATH - 1] = 0;
  g_mwIsolate = (int)GetPrivateProfileIntW(L"MultiWindow", L"Isolate", 0, ini);
  if (g_mwIsolate != 1) return false;
  if (!MwSteam167()) { MwLog("atlas:mw isolate SKIP not-steam-1.67: no hook written"); return false; }
  if (!MwIsoSelfCheck()) { MwLog("atlas:mw isolate SKIP self-check failed (first: %s): no hook written", g_mwFirstFail ? g_mwFirstFail : "?"); return false; }
  bool ok = true;
  for (int i = 0; i < kMwHookN; i++)
    if (!AtlasReadable(kMwHooks[i].addr, kMwHooks[i].len) || memcmp((void*)(DWORD_PTR)kMwHooks[i].addr, kMwHooks[i].want, kMwHooks[i].len)) { ok = false; MwLog("atlas:mw isolate shape-mismatch site=%s (another module's patch or another game build)", kMwHooks[i].name); }
  for (int i = 0; i < (int)(sizeof kMwShapes / sizeof kMwShapes[0]); i++)
    if (!AtlasReadable(kMwShapes[i].addr, kMwShapes[i].len) || memcmp((void*)(DWORD_PTR)kMwShapes[i].addr, kMwShapes[i].want, kMwShapes[i].len)) { ok = false; MwLog("atlas:mw isolate shape-mismatch site=%s", kMwShapes[i].name); }
  if (!ok) { MwLog("atlas:mw isolate SKIP shape mismatch: no hook written"); return false; }
  for (int i = 0; i < kMwHookN; i++) {
    BYTE put[10]; BYTE* at = (BYTE*)(DWORD_PTR)kMwHooks[i].addr;
    MwHookBytes(&kMwHooks[i], at, put);
    const char* why = MwPoke(at, put, kMwHooks[i].len);
    if (!why) continue;
    MwLog("atlas:mw isolate FAULT step=install site=%s %s: rolling back", kMwHooks[i].name, why);
    for (int k = i; k >= 0; k--) MwPoke((BYTE*)(DWORD_PTR)kMwHooks[k].addr, kMwHooks[k].want, kMwHooks[k].len);
    return false;
  }
  g_mwIsoInstalled = true;
  MwLog("atlas:mw isolate installed: %d hooks (quadtree and linear cull, camera visibility, on-screen call, fog markers, lot scoring, sound events), %d shapes; rectangle off until the script half sets it",
        (int)kMwHookN, (int)(sizeof kMwShapes / sizeof kMwShapes[0]));
  MwCamInstall(ini);
  return true;
}
static int __cdecl IcMwIsolate(float x0, float z0, float x1, float z1, int on) {
  if (!g_mwIsoInstalled) return 0;
  MwIsoSet(x0, z0, x1, z1, on);
  return 1;
}
// ---- MW-10: segment rays end in the slot of their start (docs/049 §3.4 ray census, G-565) ----
// PhysicsWorld_RayCastSegment 0x686FD0 (thiscall: from*, to*, type, hit*, flag; ret 0x14; from and to 16-byte aligned) has
// 28 direct call sites: camera collision and target rays (1000 m), mouse picks, build tools, line of sight, audio, sky.
// Under a moved mask the slots lie side by side, so a long ray crosses the guard and can hit another slot's terrain or
// objects. [MultiWindow] RayClip=1 (default 0; needs SameSlot=1, whose table it reads: longroute.cpp AtlasLrSlotRect)
// retargets the 28 calls (not the entry: s3 ts3native's route gate detours 0x686FD0, rtsites.cpp, and a second detour
// there fails its prologue check; EA is called through the entry, so that detour stays in the chain): when the fresh
// slot table holds the start and the end lies past that slot's edge, the end moves
// along the segment to the edge. A ray inside one slot, or starting in no slot, is unchanged. EA casts along the unit
// direction and keeps the nearest hit only when it is nearer than the end (hit+0 = its distance over the segment's
// length, below 1), so a hit inside the slot is the same either way and one past the edge becomes a miss; after a hit
// the fraction is scaled back to the caller's segment. Line of sight needs more than the clip (a clipped ray finds no
// blocker and answers "visible"): the script half's MwCanSeeHook answers it.
static volatile LONG g_mwRayClips;
static bool g_mwRayInstalled;
bool AtlasLrSlotRect(float x, float z, float* out);   // longroute.cpp
void AtlasLrSlotsSet(const float* r, int n);           // longroute.cpp (the self-check's two-slot table)

// the factor in [0, 1] that ends the segment f -> t at the edge of rect r (x0, z0, x1, z1) holding f; 1 = unchanged (an
// end inside or on the edge, a NaN)
static float MwRayCut(const float* r, const float* f, const float* t) {
  float k = 1.0f;
  const float dx = t[0] - f[0], dz = t[2] - f[2];
  if (dx > 0 && t[0] > r[2]) { const float c = (r[2] - f[0]) / dx; if (c < k) k = c; }
  else if (dx < 0 && t[0] < r[0]) { const float c = (r[0] - f[0]) / dx; if (c < k) k = c; }
  if (dz > 0 && t[2] > r[3]) { const float c = (r[3] - f[2]) / dz; if (c < k) k = c; }
  else if (dz < 0 && t[2] < r[1]) { const float c = (r[1] - f[2]) / dz; if (c < k) k = c; }
  return k > 0 ? k : 0;
}

// EA's entry called as fastcall, which is thiscall plus edx (EA does not read edx before it sets it); EA's ret 0x14 pops
// the five stack arguments. The hook has the same shape, so a retargeted call site calls it as it called EA.
typedef bool (__fastcall* MwRayFn)(void* world, void* edx, const float* from, const float* to, int type, float* hit, int flag);
static const DWORD kMwRayEntry = 0x00686FD0;
static MwRayFn g_mwRayEa = (MwRayFn)(DWORD_PTR)kMwRayEntry;   // the self-check puts a stand-in here for one test
static bool __fastcall MwRayHook(void* world, void* edx, const float* from, const float* to, int type, float* hit, int flag) {
  float r[4];
  const float k = from && to && AtlasLrSlotRect(from[0], from[2], r) ? MwRayCut(r, from, to) : 1.0f;
  if (!(k < 1.0f)) return g_mwRayEa(world, edx, from, to, type, hit, flag);
  __declspec(align(16)) float c[4] = { from[0] + (to[0] - from[0]) * k, from[1] + (to[1] - from[1]) * k, from[2] + (to[2] - from[2]) * k, to[3] };
  InterlockedIncrement(&g_mwRayClips);
  const bool h = g_mwRayEa(world, edx, from, c, type, hit, flag);
  if (h && hit) hit[0] *= k;
  return h;
}
// every direct call of the entry (E8 rel32; no other reference to it in the image) [verified, capstone xref of the Steam
// 1.67 copy, 2026-12-05]; none overlaps a ts3native patch site
static const DWORD kMwRayCalls[] = {
  0x786D18, 0x789EE7, 0x78A1D0, 0x78BF75, 0x78C1DD, 0x78C30E, 0x82B08D, 0x86CF89, 0x86D17A, 0x964DE0,
  0x96BCB4, 0x96C4A2, 0x97490F, 0x97F487, 0x97F695, 0x97F711, 0x97F8E6, 0x97F94B, 0x97FB2A, 0x9E5874,
  0x9E5D67, 0xCCEA0F, 0xCCED07, 0xCCEEE7, 0xCCF1FF, 0xCCF321, 0xCCF4AD, 0xCCF562 };
static const int kMwRayCallN = (int)(sizeof kMwRayCalls / sizeof kMwRayCalls[0]);
static_assert(sizeof kMwRayCalls / sizeof kMwRayCalls[0] == 28, "the xref found 28 call sites");
static DWORD MwRel(const BYTE* at, DWORD to) { return to - ((DWORD)(DWORD_PTR)at + 5); }   // rel32 of a call at `at` to `to`
static bool MwCallsTo(const BYTE* at, DWORD to) { return at[0] == 0xE8 && (DWORD)(DWORD_PTR)at + 5 + *(const DWORD*)(at + 1) == to; }
static const char* MwRetarget(BYTE* at, DWORD to) { const DWORD rel = MwRel(at, to); return MwPoke(at + 1, (const BYTE*)&rel, 4); }
static const MwShape kMwRayShapes[] = {
  { "segment ray body 0x686FD6", 0x00686FD6, 3, { 0x83, 0xEC, 0x60 } },
  { "segment ray from and to loads 0x686FE4", 0x00686FE4, 8, { 0x8B, 0x4D, 0x08, 0x0F, 0x28, 0x01, 0x8B, 0x4D } },
  { "segment ray fraction store 0x6870EC", 0x006870EC, 4, { 0xF3, 0x0F, 0x11, 0x00 } },
  { "segment ray hit return 0x68711B", 0x0068711B, 8, { 0xB0, 0x01, 0x8B, 0xE5, 0x5D, 0xC2, 0x14, 0x00 } } };

static int g_rayFakeN; static const float* g_rayFakeTo; static int g_rayFakeArgs;
static bool __fastcall MwRayFake(void* world, void*, const float* from, const float* to, int type, float* hit, int flag) {
  g_rayFakeN++; g_rayFakeTo = to;
  g_rayFakeArgs = world == (void*)0x1234 && from && type == 0x10 && flag == 0x77 ? 1 : 0;
  hit[0] = 0.5f;
  return true;
}
// no game needed: at install before the hook is written, and in rundll32 atlas.asi,AtlasSelfCheckMultiWindow. full: also
// the hook against a stand-in for EA with a two-slot table (rundll32 only: the table is the live one)
static bool MwRaySelfCheck(bool full) {
  int checks = 0, fails = 0;
#define RAY_CHECK(c, what) do { checks++; if (!(c)) { fails++; MwLog("atlas:mw rayclip self-check FAIL %s", what); } } while (0)
  const float r[4] = { 100, 200, 300, 400 };
  const float f[4] = { 200, 5, 300, 0 };
  float t[4] = { 250, 50, 350, 0 };
  RAY_CHECK(MwRayCut(r, f, t) == 1.0f, "an end inside the slot is unchanged");
  t[0] = 300; t[2] = 400;
  RAY_CHECK(MwRayCut(r, f, t) == 1.0f, "an end on the high edges is unchanged");
  t[0] = 600; t[2] = 300;
  RAY_CHECK(MwRayCut(r, f, t) == 0.25f, "past x1: cut at x1");
  t[0] = 200; t[2] = 100;
  RAY_CHECK(MwRayCut(r, f, t) == 0.5f, "past z0: cut at z0");
  t[0] = 0; t[2] = 700;
  RAY_CHECK(MwRayCut(r, f, t) == 0.25f, "past x0 (0.5) and z1 (0.25): the nearer edge cuts");
  const float e[4] = { 300, 0, 300, 0 }; t[0] = 400; t[2] = 300;
  RAY_CHECK(MwRayCut(r, e, t) == 0.0f, "a start on the high edge going out: factor 0 (EA answers its own no-length miss)");
  const DWORD nanBits = 0x7FC00000; float nan; memcpy(&nan, &nanBits, 4);
  t[0] = nan; t[2] = 300;
  RAY_CHECK(MwRayCut(r, f, t) == 1.0f, "a NaN end is unchanged");
  BYTE buf[8] = { 0xE8, 0, 0, 0, 0, 0xCC, 0xCC, 0xCC };
  bool hk = !MwRetarget(buf, kMwRayEntry) && MwCallsTo(buf, kMwRayEntry);
  hk = hk && !MwRetarget(buf, (DWORD)(DWORD_PTR)MwRayHook) && MwCallsTo(buf, (DWORD)(DWORD_PTR)MwRayHook) && !MwCallsTo(buf, kMwRayEntry);
  hk = hk && !MwRetarget(buf, kMwRayEntry) && MwCallsTo(buf, kMwRayEntry) && buf[5] == 0xCC;
  RAY_CHECK(hk, "call bytes: a call of the entry is retargeted to the hook, the opcode and the next byte kept, and the roll-back calls the entry again");
  if (full) {
    const MwRayFn ea0 = g_mwRayEa; const LONG n0 = g_mwRayClips;
    g_mwRayEa = MwRayFake;
    const float two[8] = { 0, 0, 512, 512, 768, 0, 1280, 512 };
    AtlasLrSlotsSet(two, 2);
    __declspec(align(16)) float a[4] = { 256, 10, 256, 1 }, b[4] = { 1280, 10, 256, 1 };
    float hit[16] = { 0 };
    g_rayFakeN = 0;
    bool h = MwRayHook((void*)0x1234, NULL, a, b, 0x10, hit, 0x77);
    const float* c = g_rayFakeTo;
    RAY_CHECK(h && g_rayFakeN == 1 && g_rayFakeArgs == 1 && c != b && ((DWORD_PTR)c & 15) == 0 && c[0] == 512 && c[1] == 10 && c[2] == 256 && c[3] == 1,
              "a ray leaving its slot: EA gets an aligned copy that ends on the slot's edge, the other arguments as given");
    RAY_CHECK(hit[0] == 0.125f && g_mwRayClips == n0 + 1, "the hit fraction is scaled back to the caller's segment (0.5 of a quarter), one clip counted");
    b[0] = 400; g_rayFakeN = 0;
    h = MwRayHook((void*)0x1234, NULL, a, b, 0x10, hit, 0x77);
    RAY_CHECK(h && g_rayFakeN == 1 && g_rayFakeTo == b && hit[0] == 0.5f, "a ray inside its slot: EA gets the caller's end and fraction");
    a[0] = 600; b[0] = 1000; g_rayFakeN = 0;
    h = MwRayHook((void*)0x1234, NULL, a, b, 0x10, hit, 0x77);
    RAY_CHECK(h && g_rayFakeTo == b, "a start in no slot (the guard): unchanged");
    AtlasLrSlotsSet(NULL, 0);
    a[0] = 256; g_rayFakeN = 0;
    h = MwRayHook((void*)0x1234, NULL, a, b, 0x10, hit, 0x77);
    RAY_CHECK(h && g_rayFakeTo == b, "no slot table: unchanged");
    g_mwRayEa = ea0; g_mwRayClips = n0;
  }
#undef RAY_CHECK
  MwLog("atlas:mw rayclip self-check %s (%d checks, %d failed)", fails ? "FAIL" : "PASS", checks, fails);
  return fails == 0;
}

// Patch registry install (atlas.cpp): the one hook after its self-check and every shape matched. false = nothing written.
static bool MwRayInstall() {
  wchar_t ini[MAX_PATH]; _snwprintf(ini, MAX_PATH, L"%satlas.ini", g_mwDir); ini[MAX_PATH - 1] = 0;
  const int on = (int)GetPrivateProfileIntW(L"MultiWindow", L"RayClip", 0, ini), same = (int)GetPrivateProfileIntW(L"MultiWindow", L"SameSlot", 0, ini);
  if (on != 1) return false;
  if (same != 1) { MwLog("atlas:mw rayclip SKIP SameSlot=%d: the slot table it reads is only kept with SameSlot=1; no hook written", same); return false; }
  if (!MwSteam167()) { MwLog("atlas:mw rayclip SKIP not-steam-1.67: no hook written"); return false; }
  if (!MwRaySelfCheck(false)) { MwLog("atlas:mw rayclip SKIP self-check failed: no hook written"); return false; }
  bool ok = true;
  for (int i = 0; i < kMwRayCallN; i++)
    if (!AtlasReadable(kMwRayCalls[i], 5) || !MwCallsTo((const BYTE*)(DWORD_PTR)kMwRayCalls[i], kMwRayEntry)) { ok = false; MwLog("atlas:mw rayclip shape-mismatch segment ray call 0x%06X", kMwRayCalls[i]); }
  for (int i = 0; i < (int)(sizeof kMwRayShapes / sizeof kMwRayShapes[0]); i++)
    if (!AtlasReadable(kMwRayShapes[i].addr, kMwRayShapes[i].len) || memcmp((void*)(DWORD_PTR)kMwRayShapes[i].addr, kMwRayShapes[i].want, kMwRayShapes[i].len)) { ok = false; MwLog("atlas:mw rayclip shape-mismatch %s", kMwRayShapes[i].name); }
  if (!ok) { MwLog("atlas:mw rayclip SKIP shape mismatch: no hook written"); return false; }
  for (int i = 0; i < kMwRayCallN; i++) {
    const char* why = MwRetarget((BYTE*)(DWORD_PTR)kMwRayCalls[i], (DWORD)(DWORD_PTR)MwRayHook);
    if (!why) continue;
    MwLog("atlas:mw rayclip FAULT step=install call 0x%06X %s: rolling back", kMwRayCalls[i], why);
    for (int k = i; k >= 0; k--) MwRetarget((BYTE*)(DWORD_PTR)kMwRayCalls[k], kMwRayEntry);
    return false;
  }
  g_mwRayInstalled = true;
  MwLog("atlas:mw rayclip installed: %d segment ray calls of 0x686FD0, %d shapes; acts while the SameSlot table holds two slots or more",
        kMwRayCallN, (int)(sizeof kMwRayShapes / sizeof kMwRayShapes[0]));
  return true;
}

// 0..4: what MW-6 site skipped so far; 5: MW-6 installed; 6: lots the MW-6 lot scoring site sent far; 7: MW-10 rays
// clipped so far; 8: MW-10 ray clip installed; 10: the MW-6 camera clamp installed; 11: sound events MW-6 dropped
static int __cdecl IcMwIsoCount(int site) {
  if (site == 10) return g_mwClampInstalled ? 1 : 0;
  if (site == 11) return (int)g_mwIsoCulled[6];
  return site >= 0 && site < 5 ? (int)g_mwIsoCulled[site] : site == 5 ? (g_mwIsoInstalled ? 1 : 0) : site == 6 ? (int)g_mwIsoCulled[5]
       : site == 7 ? (int)g_mwRayClips : site == 8 ? (g_mwRayInstalled ? 1 : 0) : -1;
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
  g_mwIsolate = (int)GetPrivateProfileIntW(L"MultiWindow", L"Isolate", 0, ini);
  g_mwSameSlot = (int)GetPrivateProfileIntW(L"MultiWindow", L"SameSlot", 0, ini);
  g_mwMask = (int)GetPrivateProfileIntW(L"MultiWindow", L"Mask", 0, ini);
  g_mwMaskProbe = (int)GetPrivateProfileIntW(L"MultiWindow", L"MaskProbe", 0, ini);
  g_mwSimOnly = (int)GetPrivateProfileIntW(L"MultiWindow", L"SimOnly", 0, ini);
  const BYTE* img = (const BYTE*)GetModuleHandleA(NULL);
  const BYTE* nt = img + *(const LONG*)(img + 0x3C);
  DWORD stamp = *(const DWORD*)(nt + 8), size = *(const DWORD*)(nt + 0x50);
  if (stamp != kMwHostStamp || size != kMwHostSize) { MwLog("atlas:mw SKIP not-steam-1.67 (link stamp 0x%08X, image size 0x%08X); tracker off", stamp, size); return 0; }
  static const AtlasIcall kIcs[] = { { "Atlas.MultiWindowNative::Switch", (const void*)IcMwSwitch }, { "Atlas.MultiWindowNative::Log", (const void*)IcMwLog },
                                     { "Atlas.MultiWindowNative::FreeMB", (const void*)IcMwFreeMB }, { "Atlas.MultiWindowNative::CommitMB", (const void*)IcMwCommitMB },
                                     { "Atlas.MultiWindowNative::SlotsLen", (const void*)IcMwSlotsLen }, { "Atlas.MultiWindowNative::SlotsChar", (const void*)IcMwSlotsChar },
                                     { "Atlas.MultiWindowNative::SlotsWrite", (const void*)IcMwSlotsWrite },
                                     { "Atlas.MultiWindowNative::Isolate", (const void*)IcMwIsolate }, { "Atlas.MultiWindowNative::IsoCount", (const void*)IcMwIsoCount },
                                     { "Atlas.MultiWindowNative::Mask", (const void*)IcMwMask } };
  if (!AtlasIcallsAdd(kIcGroupMultiWindow, "multiwindow", kIcs, sizeof kIcs / sizeof kIcs[0])) { MwLog("atlas:mw internal calls not registered; tracker off"); return 0; }
  MwLog("atlas:mw native %d (Track=%d, TestTier=%d, Release=%d), %d internal calls registered", MW_VERSION, g_mwTrack, g_mwTestTier, g_mwRelease, (int)(sizeof kIcs / sizeof kIcs[0]));
  MwLog("atlas:mw switches Pager=%d Budget=%d Sidecar=%d SameSlot=%d (each needs Track=1; logging only), Isolate=%d", g_mwPager, g_mwBudget, g_mwSidecar, g_mwSameSlot, g_mwIsolate);
  if (g_mwSimOnly == 1) MwLog("atlas:mw sim-only on (SimOnly=1, needs Pager=1): the pager plans each location without the selected Sim at the sim-only reach (docs/049 section 2.5); logging only");
  if (g_mwMask == 1) MwLog("atlas:mw mask on (Mask=1): a slide can be armed for one slot; only the whole terrain grid is accepted until the table passes take the rectangle");
  if (g_mwMask == 1 && g_mwMaskProbe == 1) MwLog("atlas:mw mask probe on (MaskProbe=1, TEST ONLY): 'rebase mask probe' runs EA's node maker and release once on the live planner; no tree is written");
  return 0;
}

// ---- offline self-check: rundll32 atlas.asi,AtlasSelfCheckMultiWindow ----
static void MwSelfCheck() {
  int checks = 0, fails = 0;
  SelfCheckScope sc("multiwindow");   // the checks set the switches to read them back: put back to the ini values (selfscope.h)
  SC_DRIVEN(sc, g_mwTrack); SC_DRIVEN(sc, g_mwTestTier); SC_DRIVEN(sc, g_mwRelease); SC_DRIVEN(sc, g_mwPager); SC_DRIVEN(sc, g_mwBudget); SC_DRIVEN(sc, g_mwSidecar); SC_DRIVEN(sc, g_mwIsolate); SC_DRIVEN(sc, g_mwSameSlot); SC_DRIVEN(sc, g_mwMask); SC_DRIVEN(sc, g_mwMaskProbe); SC_DRIVEN(sc, g_mwSimOnly);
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
  g_mwSimOnly = 1;
  MW_CHECK(MwSwitchByName("SimOnly") == 1, "MW-11 switch name");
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
  g_mwIsolate = 1; g_mwSameSlot = 1;
  MW_CHECK(MwSwitchByName("Isolate") == 1 && MwSwitchByName("SameSlot") == 1, "MW-6 and MW-10 switch names");
  MW_CHECK(IcMwIsolate(0, 0, 10, 10, 1) == 0 && IcMwIsoCount(5) == 0 && IcMwIsoCount(0) == 0 && IcMwIsoCount(6) == 0 && IcMwIsoCount(9) == -1, "no hooks installed: Isolate answers 0 and sets nothing");
  g_mwMask = 0;
  MW_CHECK(IcMwMask(-4, 0, 0, 0, 0) == 0 && IcMwMask(-5, 0, 0, 16, 16) == 0, "Mask=0: no slot has an extra shift");
  g_mwMaskProbe = 1;
  MW_CHECK(IcMwMask(-6, 0, 0, 0, 0) == -90 && MwSwitchByName("MaskProbe") == 0, "Mask=0: the test probe is refused whatever MaskProbe says");
  MW_CHECK(MwSwitchByName("Mask") == 0 && IcMwMask(1, 0, 0, 16, 16) == -90 && IcMwMask(-1, 0, 0, 0, 0) == 0 && IcMwMask(-2, 0, 0, 0, 0) == 0 && IcMwMask(0, 0, 0, 0, 0) == 0, "Mask=0: an arm is refused before the slide's code, a read answers no slot");
  g_mwMask = 1;
  MW_CHECK(IcMwMask(-4, 0, 0, 0, 0) == 0 && IcMwMask(-5, 0, 0, 0, 0) == 0, "Mask=1: the read reaches the slide's code: nothing armed has no extra shift");
  g_mwMaskProbe = 0;
  MW_CHECK(IcMwMask(-6, 0, 0, 0, 0) == -90 && MwSwitchByName("MaskProbe") == 0, "Mask=1, MaskProbe=0: the test probe is refused before the slide's code");
  MW_CHECK(MwSwitchByName("Mask") == 1 && IcMwMask(-7, 0, 0, 16, 16) == -91 && IcMwMask(-2, 0, 0, 0, 0) == 0, "Mask=1: the call reaches the slide's gate (a bad slot id is refused there, nothing armed)");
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
extern "C" void CALLBACK AtlasSelfCheckMultiWindow(HWND, HINSTANCE, LPSTR, int) { MwIsoSelfCheck(); MwRaySelfCheck(true); MwSelfCheck(); }

// Runs before DllMain; the thread starts after the loader lock is released (as houseboat.cpp). Not a registry boot.
static struct MwStarter {
  MwStarter() {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&MwBoot, &self)) return;
    DWORD n = GetModuleFileNameW(self, g_mwDir, MAX_PATH);
    while (n && g_mwDir[n - 1] != L'\\') n--;
    if (!n) return;
    g_mwDir[n] = 0;
    // MW-6 changes game code, so it goes through the patch registry; only inside the game exe (rundll32 runs the self-check)
    wchar_t exe[MAX_PATH] = L""; GetModuleFileNameW(NULL, exe, MAX_PATH);
    const wchar_t* base = wcsrchr(exe, L'\\'); base = base ? base + 1 : exe;
    if (!_wcsicmp(base, L"TS3W.exe")) { AtlasPatchRegister("multiwindow-isolate", MwIsoInstall); AtlasPatchRegister("multiwindow-rayclip", MwRayInstall); }
    HANDLE t = AtlasIcBoot(MwBoot);
    if (t) CloseHandle(t);
  }
} g_mwStarter;
