// [Rebase] RdLazy task gate (docs/022 §8.8.49): a script task whose owner is a pending (lazy) root resumes only after that
// root is shifted. The script half pushes the pending roots (object pointer + ObjectGuid) after each lazy commit; this
// hook runs before every ScriptHost_RunTask 0xD7F000 call and, on a match, calls the script half's Rebase.LazyTaskHit(owner)
// through mono_runtime_invoke 0xEA1090 before the task's code runs. Never refused, never held: the task then resumes as
// it would have.
//
// Sites [verified: bytes of Steam 1.67 TS3W.exe, E8 rel32 -> 0xD7F000 at all four; docs/308 §2, docs/341 §9.7 in s3]:
// ThreadedObjects resume 0xD7FA74 and first start 0xD7FB53, TaskObjects 0xD7FE01 and 0xD800FC; thiscall(host, &entry, 1, 1),
// ret 0Ch. entry -> map node: +0/+4 the task's ObjectGuid, +8 task state; state [1] the task object [verified s3 docs/166 §1,
// live probe]. Owner: the task object's mTarget (ScriptProxy: the logic object, a Sim's or object's own task), else
// mFunction.m_target (OneShotFunctionTask / FunctionTask: the delegate's target), else mSim / mActor (SimUpdate) [field names
// verified in the decompiled script DLLs and mscorlib Delegate; looked up by name through mono_class_get_field_from_name
// 0xE6F720, which walks parents (ts3native taskseam reads Delegate.method_info the same way, live) [inferred for m_target]].
// The sites are chained, not owned: installed at the first lazy arm (after every ASI booted), each site's current target
// is kept (EA's RunTask, s3's TaskServe or TaskSeam hook); all four must go to one target or nothing is written.
// Sim thread only (the installing thread: the script half arms from its rebase task); nested runs call straight through.
static const DWORD kRgSites[4] = {0x00D7FA74, 0x00D7FB53, 0x00D7FE01, 0x00D800FC};
typedef void(__fastcall* RgRunFn)(void* host, void* edx, void* entry, DWORD a, DWORD b);
typedef DWORD(__cdecl* RgInvokeFn)(DWORD method, DWORD obj, void** params, DWORD* exc);
typedef DWORD(__cdecl* RgFieldFn)(DWORD klass, const char* name);
static RgRunFn g_rgNext;                 // what the four sites called before us
static RgInvokeFn g_rgInvoke = (RgInvokeFn)(DWORD_PTR)0x00EA1090;   // mono_runtime_invoke (jmp [slot]: follows s3's swap)
static RgFieldFn g_rgField = (RgFieldFn)(DWORD_PTR)0x00E6F720;      // mono_class_get_field_from_name
static void (*g_rgCall)(DWORD owner);    // self-check: replaces the invoke
static DWORD g_rgMethod, g_rgTid;
static int g_rgState;                    // 1 in; 0 not installed; -1 a site is not a call; -2 sites differ; -3 write failed; -4 no method; -5 RdLazy=0
static int g_rgDepth;
static const int kRgCap = 16384;
static DWORD g_rgEnt[kRgCap];   // pending roots' object pointers
static int g_rgN;                        // entries pushed (unsorted until op 3)
static volatile LONG g_rgLive;           // entries not yet hit (0: the hook only compares)
static LONG g_rgHits, g_rgCalls, g_rgFaults;
struct RgCls { DWORD klass; int target, function, sim, actor, mtarget; };
static RgCls g_rgCls[512];

static int RgOff(DWORD klass, const char* name) {   // instance field offset, -1 none or static
  const DWORD f = g_rgField(klass, name);
  if (!f || (*(const WORD*)(DWORD_PTR)(*(const DWORD*)(DWORD_PTR)f + 4) & 0x10)) return -1;
  const int off = *(const int*)(DWORD_PTR)(f + 8);
  return off > 0 ? off : -1;
}
static const RgCls* RgClass(DWORD klass) {
  DWORD h = (klass >> 3) * 2654435761u >> 23;   // 512 slots
  for (int i = 0; i < 512; i++, h = (h + 1) & 511) {
    if (g_rgCls[h].klass == klass) return &g_rgCls[h];
    if (!g_rgCls[h].klass) {
      RgCls c = {klass, RgOff(klass, "mTarget"), RgOff(klass, "mFunction"), RgOff(klass, "mSim"), RgOff(klass, "mActor"), RgOff(klass, "m_target")};
      g_rgCls[h] = c;
      return &g_rgCls[h];
    }
  }
  return NULL;   // table full: owner unknown (the key match still runs)
}
static DWORD RgKlass(DWORD obj) { return obj ? *(const DWORD*)(DWORD_PTR)(*(const DWORD*)(DWORD_PTR)obj) : 0; }   // obj->vtable->klass
static DWORD RgField(DWORD obj, int off) { return off > 0 ? *(const DWORD*)(DWORD_PTR)(obj + off) : 0; }
// the task object's owner: ScriptProxy.mTarget, a function task's delegate target, SimUpdate's Sim; 0 unknown
static DWORD RgOwner(DWORD task) {
  const RgCls* c = RgClass(RgKlass(task));
  if (!c) return 0;
  if (c->target > 0) return RgField(task, c->target);
  if (c->function > 0) {
    const DWORD d = RgField(task, c->function);
    const RgCls* dc = d ? RgClass(RgKlass(d)) : NULL;
    return dc ? RgField(d, dc->mtarget) : 0;
  }
  if (c->sim > 0) return RgField(task, c->sim);
  return RgField(task, c->actor);
}
static int RgCmp(const void* a, const void* b) { const DWORD x = *(const DWORD*)a, y = *(const DWORD*)b; return x < y ? -1 : x > y ? 1 : 0; }
// entry -> the pending root its task's owner is (taken out of the set), 0 none. Binary search by pointer; a taken entry is
// made odd (pointers are 4-aligned), which keeps the order and never matches again.
static DWORD RgMatch(void* entry) {
  const DWORD node = *(const DWORD*)entry;
  const DWORD state = node ? *(const DWORD*)(DWORD_PTR)(node + 8) : 0;
  const DWORD task = state ? *(const DWORD*)(DWORD_PTR)(state + 4) : 0;
  const DWORD owner = task ? RgOwner(task) : 0;
  if (!owner) return 0;
  int a = 0, b = g_rgN - 1;
  while (a <= b) {
    const int m = (a + b) >> 1;
    if (g_rgEnt[m] == owner) { g_rgEnt[m] |= 1; InterlockedDecrement(&g_rgLive); return owner; }
    if (g_rgEnt[m] < owner) a = m + 1; else b = m - 1;
  }
  return 0;
}
static void RgCallOwner(DWORD root) {
  InterlockedIncrement(&g_rgCalls);
  if (g_rgCall) { g_rgCall(root); return; }
  void* args[1] = {(void*)(DWORD_PTR)root};
  DWORD exc = 0;
  g_rgInvoke(g_rgMethod, 0, args, &exc);
  if (exc) InterlockedIncrement(&g_rgFaults);
}
static void __fastcall RgRunTask(void* host, void* edx, void* entry, DWORD a, DWORD b) {
  if (g_rgLive > 0 && g_rgDepth == 0 && GetCurrentThreadId() == g_rgTid) {
    DWORD root = 0;
    __try { root = RgMatch(entry); } __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_rgFaults); root = 0; }
    if (root) { InterlockedIncrement(&g_rgHits); g_rgDepth++; __try { RgCallOwner(root); } __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_rgFaults); } g_rgDepth--; }
  }
  g_rgDepth++;
  g_rgNext(host, edx, entry, a, b);
  g_rgDepth--;
}
static int RgInstall(DWORD method) {
  if (g_rgState == 1) { if (method) g_rgMethod = method; return 1; }
  if (!g_rdLazy) return g_rgState = -5;   // RdLazy=0: never written
  if (!method) return g_rgState = -4;
  DWORD t0 = 0;
  for (int i = 0; i < 4; i++) {
    const BYTE* p = (const BYTE*)(DWORD_PTR)kRgSites[i];
    if (IsBadReadPtr(p, 5) || p[0] != 0xE8) { Log("RdLazy task gate: site 0x%06X is not a call: nothing written", kRgSites[i]); return g_rgState = -1; }
    const DWORD t = kRgSites[i] + 5 + *(const LONG*)(p + 1);
    if (i == 0) t0 = t;
    else if (t != t0) { Log("RdLazy task gate: the four RunTask sites call different targets (0x%08X, 0x%08X): nothing written", t0, t); return g_rgState = -2; }
  }
  g_rgNext = (RgRunFn)(DWORD_PTR)t0; g_rgMethod = method; g_rgTid = GetCurrentThreadId();
  for (int i = 0; i < 4; i++) {
    BYTE* p = (BYTE*)(DWORD_PTR)kRgSites[i];
    const LONG rel = (LONG)((DWORD)(DWORD_PTR)&RgRunTask - (kRgSites[i] + 5));
    DWORD old;
    if (!VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &old)) { Log("RdLazy task gate: VirtualProtect 0x%06X failed (%lu)", kRgSites[i], GetLastError()); return g_rgState = -3; }   // earlier sites stay chained: each only calls through
    *(LONG*)(p + 1) = rel; VirtualProtect(p + 1, 4, old, &old);
  }
  FlushInstructionCache(GetCurrentProcess(), NULL, 0);
  Log("RdLazy task gate: in at the four ScriptHost_RunTask sites (chained to 0x%08X)", t0);
  return g_rgState = 1;
}
// op 0 clear, 1 add (o), 3 sort, 2 install (v = MonoMethod* of Rebase.LazyTaskHit), 4 hits, 5 state, 6 live
static int RgOp(int op, DWORD o, long long v) {
  switch (op) {
    case 0: g_rgLive = 0; g_rgN = 0; return 0;
    case 1:
      if (!o || g_rgN >= kRgCap) return -1;
      g_rgEnt[g_rgN++] = o;
      return 1;
    case 3: qsort(g_rgEnt, g_rgN, sizeof(DWORD), RgCmp); g_rgLive = g_rgN; return g_rgN;
    case 2: return RgInstall((DWORD)v);
    case 4: return (int)g_rgHits;
    case 5: return g_rgState;
    case 6: return (int)g_rgLive;
  }
  return -9;
}
static int __cdecl IcTaskGate(int op, const void* o, long long v) { int r = -99; __try { r = RgOp(op, (DWORD)(DWORD_PTR)o, v); } __except (EXCEPTION_EXECUTE_HANDLER) { r = -99; } return r; }

// ---- self-check: fake nodes, task objects and classes; the owner call must run before the task (mutation: drop it)
static DWORD g_rgckOrder[8]; static int g_rgckN;
static void RgCkCall(DWORD root) { g_rgckOrder[g_rgckN++ & 7] = root; }
static void __fastcall RgCkNext(void*, void*, void* entry, DWORD, DWORD) { g_rgckOrder[g_rgckN++ & 7] = 0xF0000000u | (*(const DWORD*)(DWORD_PTR)(*(const DWORD*)entry) & 0xFFF); }   // the node's key: the task ran
struct RgCkKlass { DWORD tag; };
static RgCkKlass g_rgckProxy = {1}, g_rgckFn = {2}, g_rgckDel = {3}, g_rgckUpd = {4};
static DWORD __cdecl RgCkField(DWORD klass, const char* name) {   // fake MonoClassField: [0] -> type (+4 attrs), +8 offset
  static DWORD type0[2] = {0, 0}; static DWORD f[4][3];
  const DWORD tag = ((RgCkKlass*)(DWORD_PTR)klass)->tag;
  int off = (tag == 1 && !strcmp(name, "mTarget")) ? 8 : (tag == 2 && !strcmp(name, "mFunction")) ? 12 : (tag == 3 && !strcmp(name, "m_target")) ? 16 : (tag == 4 && !strcmp(name, "mSim")) ? 8 : 0;
  if (!off) return 0;
  f[tag - 1][0] = (DWORD)(DWORD_PTR)type0; f[tag - 1][2] = (DWORD)off;
  return (DWORD)(DWORD_PTR)f[tag - 1];
}
static void SelfCheckRdGate() {
  RgRunFn n0 = g_rgNext; RgFieldFn f0 = g_rgField; DWORD tid0 = g_rgTid; int st0 = g_rgState;
  RgCls cls0[512]; memcpy(cls0, g_rgCls, sizeof cls0); memset(g_rgCls, 0, sizeof g_rgCls);
  g_rgNext = RgCkNext; g_rgCall = RgCkCall; g_rgField = RgCkField; g_rgTid = GetCurrentThreadId();
  // objects: a pending Sim S (own proxy task with S's guid), a pending object O reached by a function task's delegate,
  // a pending Sim U reached by a SimUpdate-like task, a non-pending Sim X
  static DWORD S[8], O[8], U[8], X[8];
  static DWORD vtP[1] = {(DWORD)(DWORD_PTR)&g_rgckProxy}, vtF[1] = {(DWORD)(DWORD_PTR)&g_rgckFn}, vtD[1] = {(DWORD)(DWORD_PTR)&g_rgckDel}, vtU[1] = {(DWORD)(DWORD_PTR)&g_rgckUpd};
  static DWORD proxyS[4], proxyX[4], fnTask[4], del[6], upd[4], stP[2], stF[2], stU[2], stX[2];
  static DWORD nodeS[3], nodeF[3], nodeU[3], nodeX[3];
  proxyX[0] = (DWORD)(DWORD_PTR)vtP; proxyX[2] = (DWORD)(DWORD_PTR)X;
  fnTask[0] = (DWORD)(DWORD_PTR)vtF; fnTask[3] = (DWORD)(DWORD_PTR)del;
  del[0] = (DWORD)(DWORD_PTR)vtD; del[4] = (DWORD)(DWORD_PTR)O;
  upd[0] = (DWORD)(DWORD_PTR)vtU; upd[2] = (DWORD)(DWORD_PTR)U;
  proxyS[0] = (DWORD)(DWORD_PTR)vtP; proxyS[2] = (DWORD)(DWORD_PTR)S; stP[1] = (DWORD)(DWORD_PTR)proxyS; stF[1] = (DWORD)(DWORD_PTR)fnTask; stU[1] = (DWORD)(DWORD_PTR)upd; stX[1] = (DWORD)(DWORD_PTR)proxyX;
  nodeS[0] = 0x051; nodeS[2] = (DWORD)(DWORD_PTR)stP;
  nodeF[0] = 0x0F2; nodeF[2] = (DWORD)(DWORD_PTR)stF; nodeU[0] = 0x0F3; nodeU[2] = (DWORD)(DWORD_PTR)stU; nodeX[0] = 0x0F4; nodeX[2] = (DWORD)(DWORD_PTR)stX;
  RgOp(0, 0, 0);
  RgOp(1, (DWORD)(DWORD_PTR)S, 0); RgOp(1, (DWORD)(DWORD_PTR)O, 0); RgOp(1, (DWORD)(DWORD_PTR)U, 0);
  Chk(RgOp(3, 0, 0) == 3 && g_rgLive == 3, "rd gate: three pending roots pushed and sorted");
  void* eS = nodeS; void* eF = nodeF; void* eU = nodeU; void* eX = nodeX;
  DWORD* pS = (DWORD*)&eS; DWORD* pF = (DWORD*)&eF; DWORD* pU = (DWORD*)&eU; DWORD* pX = (DWORD*)&eX;
  g_rgckN = 0; RgRunTask(0, 0, pS, 1, 1);
  Chk(g_rgckN == 2 && g_rgckOrder[0] == (DWORD)(DWORD_PTR)S && g_rgckOrder[1] == (0xF0000000u | 0x51), "rd gate: a pending Sim's own task (ScriptProxy.mTarget) shifts it before the task resumes");
  g_rgckN = 0; RgRunTask(0, 0, pF, 1, 1);
  Chk(g_rgckN == 2 && g_rgckOrder[0] == (DWORD)(DWORD_PTR)O && g_rgckOrder[1] == (0xF0000000u | 0x0F2), "rd gate: a function task whose delegate targets a pending object shifts it first");
  g_rgckN = 0; RgRunTask(0, 0, pU, 1, 1);
  Chk(g_rgckN == 2 && g_rgckOrder[0] == (DWORD)(DWORD_PTR)U, "rd gate: a SimUpdate-like task (mSim) of a pending Sim shifts it first");
  g_rgckN = 0; RgRunTask(0, 0, pX, 1, 1); RgRunTask(0, 0, pS, 1, 1);
  Chk(g_rgckN == 2 && g_rgckOrder[0] == (0xF0000000u | 0x0F4) && g_rgLive == 0, "rd gate: a non-pending task and a second resume call straight through (each root once)");
  RgOp(0, 0, 0);
  g_rgNext = n0; g_rgCall = NULL; g_rgField = f0; g_rgTid = tid0; g_rgState = st0; memcpy(g_rgCls, cls0, sizeof cls0); g_rgHits = g_rgCalls = 0;
}
