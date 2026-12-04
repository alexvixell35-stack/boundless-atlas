// Decode core: the page read and decode that loader A runs off the sim thread (docs/022 §8.8.29 step 7b), and the per-tick
// budget pick of step 7a. Included by pagedlots.cpp (loadera.inl, streamreader.inl) and by the offline self-check
// tools/selftest/decodeahead (bit-for-bit compare of the worker decode with the inline one).
// No game address, no game state: Win32 file calls, malloc and the pure checks of pagecore.h only, so a worker thread
// may run every function here except where a comment says "sim thread".
#pragma once
#include "pagecore.h"
#include <stdlib.h>

// RefPack (EA QFS) as DBPF 2.0 stores a compressed resource, malloc'd. NULL on any inconsistency. (Moved unchanged from
// streamreader.inl; pagecore.h's RefPack is the hashed x86/x64 copy and stays apart.)
static BYTE* DcRefPack(const BYTE* s, DWORD n, DWORD* outLen) {
  DWORD p = 0;
  if (n < 5 || s[1] != 0xFB) return NULL;
  BYTE flags = s[0]; p = 2;
  int sb = flags & 0x80 ? 4 : 3;
  if (flags & 0x01) p += sb;
  if (p + sb > n) return NULL;
  DWORD size = 0; for (int i = 0; i < sb; i++) size = size << 8 | s[p++];
  if (!size || size > 0x10000000) return NULL;
  BYTE* o = (BYTE*)malloc(size); if (!o) return NULL;
  DWORD w = 0;
  for (;;) {
    if (p >= n) break;
    DWORD b0 = s[p++], plain, copy = 0, off = 0;
    if (b0 < 0x80) { if (p + 1 > n) break; DWORD b1 = s[p++]; plain = b0 & 3; copy = ((b0 & 0x1C) >> 2) + 3; off = ((b0 & 0x60) << 3) + b1 + 1; }
    else if (b0 < 0xC0) { if (p + 2 > n) break; DWORD b1 = s[p++], b2 = s[p++]; plain = b1 >> 6; copy = (b0 & 0x3F) + 4; off = ((b1 & 0x3F) << 8) + b2 + 1; }
    else if (b0 < 0xE0) { if (p + 3 > n) break; DWORD b1 = s[p++], b2 = s[p++], b3 = s[p++]; plain = b0 & 3; copy = ((b0 & 0x0C) << 6) + b3 + 5; off = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1; }
    else if (b0 < 0xFC) plain = ((b0 & 0x1F) << 2) + 4;
    else { plain = b0 & 3; if (p + plain > n || w + plain > size) break; memcpy(o + w, s + p, plain); w += plain; *outLen = w; if (w == size) return o; break; }
    if (p + plain > n || w + plain + copy > size || off > w + plain) break;
    memcpy(o + w, s + p, plain); w += plain; p += plain;
    for (DWORD i = 0; i < copy; i++, w++) o[w] = o[w - off]; // byte by byte: the ranges may overlap
  }
  free(o); return NULL;
}

// The script stream (0x06B981ED, instance 1) of a package in memory, unpacked into a malloc'd *out.
// 0, or 1 missing, 2 entry outside the file, 3 compression not RefPack or damaged, 4 out of memory.
static const int kDcMissing = 1, kDcFile = 2, kDcPack = 3, kDcCopy = 4;
static int DcScript(const BYTE* f, DWORD n, BYTE** out, DWORD* outLen) {
  *out = NULL; *outLen = 0;
  int r = kDcMissing;
  if (n >= 96 && !memcmp(f, "DBPF", 4) && *(const DWORD*)(f + 4) == 2) {
    DWORD count = *(const DWORD*)(f + 36), isize = *(const DWORD*)(f + 44), ioff = *(const DWORD*)(f + 64);
    if (ioff >= 96 && (u64)ioff + isize <= n && isize >= 4) {
      const DWORD* q = (const DWORD*)(f + ioff), * end = (const DWORD*)(f + ioff + (isize & ~3u));
      DWORD flags = *q++, k[4] = { 0, 0, 0, 0 };
      bool bad = false;
      for (int i = 0; i < 4 && !bad; i++) if (flags & (1u << i)) { if (q >= end) bad = true; else k[i] = *q++; }
      for (DWORD e = 0; e < count && !bad && r == kDcMissing; e++) {
        DWORD v[4];
        for (int i = 0; i < 4; i++) if (flags & (1u << i)) v[i] = k[i]; else { if (q >= end) { bad = true; break; } v[i] = *q++; }
        if (bad || q + 4 > end) { bad = true; break; }
        DWORD off = q[0], fsz = q[1] & 0x7FFFFFFF, csz = q[2]; WORD comp = (WORD)q[3]; q += 4;
        if (v[0] != kTypeScript || v[2] != 0 || v[3] != 1) continue;   // (type, instance 1); group not checked, as EA's open
        if ((u64)off + fsz > n) { r = kDcFile; break; }
        if (comp == 0) { *out = (BYTE*)malloc(fsz ? fsz : 1); if (*out) { memcpy(*out, f + off, fsz); *outLen = fsz; r = 0; } else r = kDcCopy; }
        else if (comp == 0xFFFF) { DWORD got = 0; *out = DcRefPack(f + off, fsz, &got); if (*out && got == csz) { *outLen = got; r = 0; } else { free(*out); *out = NULL; r = kDcPack; } }
        else r = kDcPack;
      }
    }
  }
  return r;
}

static BYTE* DcRead(const wchar_t* path, DWORD* len) {   // as pagedlots.cpp ReadAll
  *len = 0;
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return NULL;
  DWORD n = GetFileSize(f, NULL), got = 0;
  BYTE* p = n && n < 0x10000000 ? (BYTE*)malloc(n) : NULL;
  if (p && (!ReadFile(f, p, n, &got, NULL) || got != n)) { free(p); p = NULL; }
  CloseHandle(f);
  if (p) *len = n;
  return p;
}

struct DcStamp { DWORD sizeLo, sizeHi; FILETIME write; };
static bool DcStat(const wchar_t* path, DcStamp* s) {
  WIN32_FILE_ATTRIBUTE_DATA a;
  if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a)) { memset(s, 0, sizeof *s); return false; }
  s->sizeLo = a.nFileSizeLow; s->sizeHi = a.nFileSizeHigh; s->write = a.ftLastWriteTime;
  return true;
}
static bool DcSameStamp(const DcStamp& a, const DcStamp& b) { return a.sizeLo == b.sizeLo && a.sizeHi == b.sizeHi && !memcmp(&a.write, &b.write, sizeof a.write); }

// One decoded page: what W1 checks (header, length, CRC-32, index, object list) plus the script stream unpacked.
struct DcPage {
  PageHeader h; wchar_t hdr[MAX_PATH], page[MAX_PATH];
  DcStamp hdrStamp, pageStamp;     // taken before the reads: a file written after them never matches
  DWORD list, scriptSize;          // stored sizes of the object list and script stream (W1's g_lastList / g_lastScript)
  BYTE* script; DWORD scriptLen; int scriptCode;   // unpacked script stream, or the DcScript code why not
  const char* why;                 // NULL = the page is good (as LastPage)
  double ms;
};
static void DcFree(DcPage* d) { free(d->script); d->script = NULL; d->scriptLen = 0; }

static double DcNow() { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return c.QuadPart * 1000.0 / f.QuadPart; }

// The whole decode of the page whose header file is hdr ("<page>.hdr"). The checks and their reasons are LastPage's.
static void DcDecode(const wchar_t* hdr, DWORD linkStamp, DcPage* d) {
  double t = DcNow();
  memset(d, 0, sizeof *d);
  size_t len = wcslen(hdr);
  if (len < 5 || len >= MAX_PATH) { d->why = "header path"; d->ms = DcNow() - t; return; }
  wcscpy(d->hdr, hdr); wcscpy(d->page, hdr); d->page[len - 4] = 0; // drop ".hdr"
  DcStat(d->hdr, &d->hdrStamp); DcStat(d->page, &d->pageStamp);
  DWORD n = 0; BYTE* p = DcRead(d->hdr, &n);
  d->why = p ? HeaderCheck((const PageHeader*)p, n, linkStamp) : "header missing";
  if (!d->why) memcpy(&d->h, p, sizeof d->h);
  free(p);
  if (!d->why) {
    p = DcRead(d->page, &n);
    if (!p) d->why = "page missing";
    else {
      if (n != d->h.pkgLength || Crc32(p, n) != d->h.pkgCrc) d->why = "page length or crc";
      else if (Dbpf(p, n, kTypeObjects, d->h.lotId, &d->list, NULL) < 0 || !d->list) d->why = "page has no object list for the lot";
      else if (Dbpf(p, n, kTypeScript, 1, &d->scriptSize, NULL) < 0 || !d->scriptSize) d->why = "page has no script stream";
      if (!d->why) d->scriptCode = DcScript(p, n, &d->script, &d->scriptLen); // a bad stream only costs OwnReader its ahead bytes
      free(p);
    }
  }
  d->ms = DcNow() - t;
}

// Sim thread, before a decoded page is used: both files still have the size and write time seen before the reads, and
// the header on disk is the one decoded (it holds the page's length and CRC-32). Else the page is decoded inline.
static const char* DcStillSame(const DcPage* d) {
  DcStamp a, b;
  if (!DcStat(d->hdr, &a) || !DcStat(d->page, &b)) return "page or header gone";
  if (!DcSameStamp(a, d->hdrStamp) || !DcSameStamp(b, d->pageStamp)) return "page or header size or write time changed";
  DWORD n = 0; BYTE* p = DcRead(d->hdr, &n);
  bool same = p && n == sizeof d->h && !memcmp(p, &d->h, sizeof d->h);
  free(p);
  return same ? NULL : "header bytes changed";
}

// The hand-over: one slot (P1 has one last page at a time). Only the sim thread moves it 0 -> 1 (start) and 2 -> 0
// (take or drop); only the worker moves it 1 -> 2, with InterlockedExchange after every field is written.
struct DcSlot { volatile LONG state; u64 lotId; DWORD linkStamp; HANDLE thread; DcPage d; };
static DWORD WINAPI DcWorker(LPVOID arg) {
  DcSlot* s = (DcSlot*)arg;
  wchar_t hdr[MAX_PATH]; wcscpy(hdr, s->d.hdr);      // DcDecode clears s->d first
  DcDecode(hdr, s->linkStamp, &s->d);
  if (!s->d.why && s->d.h.lotId != s->lotId) s->d.why = "the last page is of another lot";
  InterlockedExchange(&s->state, 2);
  return 0;
}
static void DcDrop(DcSlot* s) {                // sim thread; a running worker is left alone
  if (s->state != 2) return;
  if (s->thread) { WaitForSingleObject(s->thread, INFINITE); CloseHandle(s->thread); s->thread = NULL; } // it has set 2: ends at once
  DcFree(&s->d); InterlockedExchange(&s->state, 0);
}
// Sim thread. 1 started, 2 already decoded for this lot and page, 0 a worker is running, -1 no thread.
static int DcStart(DcSlot* s, u64 lotId, const wchar_t* hdr, DWORD linkStamp) {
  if (s->state == 1) return 0;
  if (s->state == 2 && s->lotId == lotId && !wcscmp(s->d.hdr, hdr) && !s->d.why) return 2;
  DcDrop(s);
  memset(&s->d, 0, sizeof s->d);
  if (wcslen(hdr) >= MAX_PATH) return -1;
  wcscpy(s->d.hdr, hdr); s->lotId = lotId; s->linkStamp = linkStamp;
  InterlockedExchange(&s->state, 1);
  s->thread = CreateThread(NULL, 0, DcWorker, s, 0, NULL);
  if (!s->thread) { InterlockedExchange(&s->state, 0); return -1; }
  return 1;
}
// Sim thread: take the decoded page of header file hdr. NULL = taken (*out owns the script bytes); else why not (the slot
// is dropped unless its worker is still running). kDcNone: nothing was asked for.
static const char* const kDcNone = "no decode ahead";
static const char* DcTake(DcSlot* s, const wchar_t* hdr, DcPage* out) {
  if (s->state == 0) return kDcNone;
  if (s->state == 1) return "decode ahead still running";
  const char* why = s->d.why ? s->d.why : wcscmp(s->d.hdr, hdr) ? "decoded page is not the last page" : DcStillSame(&s->d);
  if (why) { DcDrop(s); return why; }
  if (s->thread) { WaitForSingleObject(s->thread, INFINITE); CloseHandle(s->thread); s->thread = NULL; }
  *out = s->d; s->d.script = NULL; s->d.scriptLen = 0;   // the bytes move to *out
  InterlockedExchange(&s->state, 0);
  return NULL;
}

// Step 7a: loader A's init budget for this tick. clouded: 1 the lot is clouded (not visible), 0 visible, -1 unknown;
// simsOnLot: count, -1 unknown. Only a clouded lot with no Sim on it gets cloudedMs; cloudedMs 0 = off.
static int DcBudget(int cloudedMs, int visibleMs, int clouded, int simsOnLot) {
  return cloudedMs > 0 && clouded == 1 && simsOnLot == 0 ? cloudedMs : visibleMs;
}
