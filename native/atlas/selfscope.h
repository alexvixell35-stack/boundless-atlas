// SelfCheckScope: one guard for every startup self-check (docs/068). The self-checks run after the ini is read, so any
// global they change stays changed in the live game (PR #36 g_split, #39 g_rFromSim, #53 g_forceFb). A self-check opens
// a scope first, lists the live globals it may touch, and calls Finish() before its verdict:
//   SelfCheckScope sc("rebase"); SC_KEEP(sc, g_split); SC_KEEP(sc, g_forceFb); ...   // snapshot = the ini's values
//   ... checks, with their own restores ...
//   (SC_DRIVEN lists telemetry the checks run through the real paths on purpose: Finish puts it back, no failure.)
//   int leaks = sc.Finish();   // compares every listed global with its snapshot, logs each difference by name,
//                              // restores it, returns the count; the caller fails the self-check on > 0
// So a restore that is missing or wrong fails startup with the global's name instead of leaking a test value into the
// game. The destructor calls Finish() too (early return), so state is restored on every path.
// Covered: live state (switches, counters, tables, caches, hook pointers, sidecar paths, log gates). Not covered, on
// purpose: test bookkeeping (g_checks, g_fails, g_firstFail) and scratch the checks own (g_fake*, static test buffers).
// The meta check (atlas.cpp AtlasSelfCheckMeta, rundll32 atlas.asi,AtlasSelfCheckScope) runs every self-check export
// and fails on any leak; tools/asi-selfcheck.ts runs it.
#pragma once
#include <windows.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

void AtlasLogV(const char* fmt, va_list a);  // atlas.cpp

struct ScsTally { LONG scopes, slots, leaks, driven; const char* firstWho; const char* firstName; };
// one tally for the whole asi: an inline function's static is shared by every file that includes this header
inline ScsTally& ScsGlobal() { static ScsTally t; return t; }

struct SelfCheckScope {
  enum { kMax = 512 };   // rebase alone lists 258 (257 on main 2026-12-04 overflowed 256: g_r9d14 was not guarded and the meta check failed)
  struct Slot { const char* name; void* p; size_t n; BYTE* saved; bool strict; };
  const char* who; Slot s[kMax]; int n; const char* first;
  explicit SelfCheckScope(const char* w) : who(w), n(0), first(NULL) { InterlockedIncrement(&ScsGlobal().scopes); }
  // Snapshot now: call it before the self-check changes anything (the ini has been read by then).
  void Keep(const char* name, void* p, size_t sz, bool strict = true) {
    if (n >= kMax || !sz) { Report("slot table full for", name); return; }
    BYTE* b = (BYTE*)malloc(sz);
    if (!b) { Report("out of memory for", name); return; }
    memcpy(b, p, sz); s[n].name = name; s[n].p = p; s[n].n = sz; s[n].saved = b; s[n].strict = strict; n++;
    InterlockedIncrement(&ScsGlobal().slots);
  }
  // Compare, log and restore every listed global; returns how many differed. Safe to call twice.
  int Finish() {
    int leaks = 0;
    for (int i = 0; i < n; i++) {
      if (memcmp(s[i].p, s[i].saved, s[i].n)) {
        if (s[i].strict) { leaks++; Report("LEAK: the self-check left changed (restored now)", s[i].name); }
        else InterlockedIncrement(&ScsGlobal().driven);   // telemetry the checks drive on purpose: put back here, not a failure
        memcpy(s[i].p, s[i].saved, s[i].n);
      }
      free(s[i].saved); s[i].saved = NULL;
    }
    n = 0; return leaks;
  }
  ~SelfCheckScope() { Finish(); }
private:
  void Report(const char* what, const char* name) {
    if (!first) first = name;
    ScsTally& t = ScsGlobal(); InterlockedIncrement(&t.leaks);
    if (!t.firstName) { t.firstWho = who; t.firstName = name; }
    AtlasLogVf("atlas:selfscope %s %s %s", who, what, name);
  }
  static void AtlasLogVf(const char* fmt, ...) { va_list a; va_start(a, fmt); AtlasLogV(fmt, a); va_end(a); }
  SelfCheckScope(const SelfCheckScope&); SelfCheckScope& operator=(const SelfCheckScope&);
};
#define SC_KEEP(sc, v) (sc).Keep(#v, (void*)&(v), sizeof(v))            // strict: the check restores it itself, a difference fails
#define SC_DRIVEN(sc, v) (sc).Keep(#v, (void*)&(v), sizeof(v), false)   // counters and caches the check drives through the real code: put back by Finish
