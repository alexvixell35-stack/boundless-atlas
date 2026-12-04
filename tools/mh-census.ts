// MH-1 of docs/045: census of every read of the three description roots (Household.sHouseholdList,
// Relationship.sAllRelationships, MiniSimDescription.sMiniSims) and of the wrappers built on them, one CSV row per
// (method, read), with the class of the method: a household-scoped, b random/global pick that can reach the household,
// c global upkeep, u UI/CAS/edit-town/debug/cheat, s save/load/travel/fixup, x other (the note says what).
// Heuristic columns come from the text rules below; the manual decisions (REVIEW) override them per method and are
// marked decidedBy=read. Method and file text of the decompile never enters the CSV: names, paths, lines and counts only.
//
//   node tools/mh-census.ts [--decompiled <dir>] [--out <csv>] [--check] [--review <file>]
//     --decompiled  default $S3M_ROOT/game-copy/decompiled, S3M_ROOT default ../sims-3-modernization next to this repo
//     --out         default docs/data/mh1-enumerators.csv
//     --check       do not write; exit 1 when the regenerated CSV differs from the file at --out or a site has no class
//     --review      write a local digest of the methods still decided by heuristic (for the manual pass; never commit)
// Works on Windows, Linux and macOS (Node >= 22.18, no dependencies). The enclosing-member walk is the one of the s3
// tool tools/world-query-census.ts (docs/356).
import { existsSync, mkdirSync, readFileSync, readdirSync, statSync, writeFileSync } from 'node:fs';
import { dirname, join, relative, resolve, sep } from 'node:path';

const ROOT = resolve(import.meta.dirname, '..');
const ASSEMBLIES = ['Sims3GameplaySystems', 'Sims3GameplayObjects', 'Sims3StoreObjects', 'UI'];

// ---------------------------------------------------------------------------------------------------------------
// Regexes, each with lines that must and must not match (run at start, see selfTest).
type Rx = { re: RegExp; yes: string[]; no: string[] };
const RX: Record<string, Rx> = {
  rootHousehold: { re: /\bsHouseholdList\b/, yes: ['foreach (Household h in Household.sHouseholdList)', 'if (sHouseholdList != null)'], no: ['sHouseholdListX = 1', 'mHouseholdList.Add(h)'] },
  rootRelationship: { re: /\bsAllRelationships\b/, yes: ['Relationship.sAllRelationships.TryGetValue(a, out d)'], no: ['sAllRelationshipsCount', 'AllRelationships()'] },
  rootMini: { re: /\bsMiniSims\b/, yes: ['sMiniSims.TryGetValue(id, out m)', 'MiniSimDescription.sMiniSims.Values'], no: ['sMiniSimsX', 'mMiniSims'] },
  // The root's own declaration line is not a read.
  rootDecl: { re: /^\s*(?:public|private|internal|protected)?\s*static\s+[\w<>, ]+\s+s(?:HouseholdList|AllRelationships|MiniSims)\s*(?:=|;)/, yes: ['\tpublic static List<Household> sHouseholdList = new List<Household>();', '\tprivate static Dictionary<ulong, MiniSimDescription> sMiniSims;'], no: ['\t\tsMiniSims = new Dictionary<ulong, MiniSimDescription>();', '\t\tforeach (Household h in sHouseholdList)'] },
  // A member declaration header (static or not); group 1 = return type, group 2 = name.
  memberDecl: { re: /^\t+(?:(?:public|private|protected|internal|static|override|virtual|sealed|new|abstract|extern|unsafe)\s+)+([\w<>\[\],.? ]+?)\s+(\w+)\s*(?:<[^>()]*>)?\s*\(/, yes: ['\tpublic static List<SimDescription> EverySimDescription()', '\t\tprivate static Relationship[] GetRelationships(Sim s)'], no: ['\t\tforeach (Household h in sHouseholdList)', '\t\treturn GetTownieHouseholds();'] },
  // A return type that is a collection of descriptions, households, relationships or minis.
  poolType: { re: /^(?:List|IEnumerable|ICollection|IList|HashSet|Dictionary)<[\w.<>, ]*\b(?:SimDescription|Household|Relationship|MiniSimDescription|IMiniSimDescription)\b[\w.<>, ]*>$|^(?:SimDescription|Household|Relationship|MiniSimDescription|IMiniSimDescription)\[\]$/, yes: ['List<SimDescription>', 'Relationship[]', 'IEnumerable<Household>', 'Dictionary<ulong, SimDescription>'], no: ['SimDescription', 'List<Sim>', 'bool', 'List<SimDescriptionCore>'] },
  // A random draw.
  draw: { re: /\bRandomUtil\.\w+\(|\bRandomGen\.\w+\(|\bGetRandom\w*\(|\bnew\s+Random\(|\b\w*[Rr]andom\w*\.Next(?:Double)?\(|\b(?:Pick|Choose|Select)Random\w*\(|\bRandom\w*FromList\w*\(/,
    yes: ['SimDescription s = RandomUtil.GetRandomObjectFromList(list);', 'if (RandomUtil.RandomChance01(x))', 'int i = sRandom.Next(n);', 'Household h = SelectRandomHousehold(list);', 'GetRandomNPC()', 'new Random(seed)'],
    no: ['IsRandomized = true;', 'RandomizeName', 'mRandomSeed = 0;', 'list.Next()'] },
  // Methods that run on an alarm or a daily/hourly schedule.
  dailyName: { re: /Daily|OnceADay|DayPassed|Hourly|EveryHour|NewDay|Midnight|Weekly/, yes: ['OnceADayCallback', 'OneDayPassedUniversityUpdates', 'HourlyCallback'], no: ['Today', 'GetDay'] },
  eventName: { re: /^On[A-Z]\w*|Callback$|Handler$|Listener$|Changed$|^Handle[A-Z]/, yes: ['OnSimDied', 'AlarmCallback', 'HandleEvent', 'ProgressChanged'], no: ['Online', 'CallbackX', 'Run'] },
  ui: { re: /Cheat|Debug|\bCommands\b|Dialog|Picker|Model$|EditTown|CASLogic|^CAS[A-Z]?|Tutorial|Hud|HUD|Tooltip|Thumbnail|Window|Panel|Ui$|UI$|Menu/, yes: ['Cheats.Commands', 'EditTownModel', 'CASLogic', 'HudModel', 'SimPickerDialog', 'RelationshipsPanel'], no: ['Household', 'StoryProgression', 'NpcParty'] },
  uiMethod: { re: /Cheat|Debug|^Dump|^LogAll|Picker|Dialog|Tooltip|Thumbnail|^Show[A-Z]|PieMenu|GetInteractionName|^Populate/, yes: ['ShowDialog', 'PopulatePieMenuPicker', 'DebugDump', 'GetInteractionName'], no: ['Run', 'SelectRandomHousehold'] },
  saveName: { re: /Load|Save|Travel|Fixup|FixUp|Import|Export|Startup|StartUp|Restore|Serializ|Persist|WorldChange|Shutdown|^Init|PreWorld|PostWorld|Merge|Upload|Download|Package|Transfer|Migrat|EarlyDepart|Bin|Exported/, yes: ['OnPostLoad', 'PrepareForTravel', 'FixupAfterLoad', 'ImportHousehold', 'Startup', 'InitializeTownies'], no: ['Simulate', 'SelectRandomSimDescription', 'Decay'] },
  upkeepName: { re: /Decay|Aging|Age[A-Z]|Cleanup|CleanUp|Purge|Destroy|Bill|Simulate|Tick|Index|Prune|Remove\w*Without|Update[A-Z]?|Refresh|Recalc|Collect|Census/, yes: ['DecayAll', 'CleanupRelationships', 'PurgeLifeEvents', 'DestroyHouseholdsWithoutGuardians', 'UpdateCelebrities'], no: ['Run', 'GetRelationships'] },
  household: { re: /ActiveHousehold|IsActiveHousehold|IsInActiveHousehold|ActiveActor|SelectedActor|IsSelectable|\bGenealogy\b|\.IsRelated|IsBloodRelated|IsAncestor|IsDescendant/, yes: ['if (h == Household.ActiveHousehold)', 'sim.Genealogy.IsBloodRelated(other)', 'PlumbBob.SelectedActor'], no: ['Household.sHouseholdList', 'GenealogyX'] },
  liveObj: { re: /\.CreatedSim\b|\.LotCurrent\b|\.Position\b|\.InteractionQueue\b|\.IsInRabbitHole|\.SimRoutingComponent|\.RoutingComponent\b/, yes: ['if (s.CreatedSim != null)', 'sim.LotCurrent == lot', 'a.Position'], no: ['CreatedSimX', 'LotHome'] },
  ctorInit: { re: /^\t+:\s*(?:base|this)\(/, yes: ['\t\t: base(tuning)', '\t: this(a, b)'], no: ['\t\t{', '\t\tbase.Run();'] },
  relGet1: { re: /(?<![\w])Relationship\.Get\((?:[^(),]|\([^()]*\))*\)/, yes: ['foreach (Relationship r in Relationship.Get(sim))', 'Relationship.Get(a.SimDescription)', 'Relationship.Get(GetSim(x))'], no: ['Relationship.Get(a, b, false)', 'Relationship.Get(a.SimDescription, b.SimDescription, true)', 'Relationship.GetRelationships(s)'] },
  relGet1Own: { re: /(?<![\w.])Get\((?:[^(),]|\([^()]*\))*\)/, yes: ['foreach (Relationship item in Get(d))'], no: ['x.Get(d)', 'Get(x, y, true)', 'TryGet(d)'] },
  findFirst: { re: /^\s*(?:return|break)\b/, yes: ['\t\t\t\treturn sHousehold;', '\t\tbreak;'], no: ['\t\tlist.Add(x); // return', 'returnValue = 1;'] },
};
// Facet hints: which Sim attributes a candidate test reads (class b rows).
const FACETS: [string, RegExp, string[], string[]][] = [
  ['age', /\.Age\b|Is(?:Adult|Teen|Child|Elder|Toddler|Baby|YoungAdult)\b|\b(?:Teen|Adult|Child|YoungAdult|Elder)(?:OrAbove|OrBelow|OrYounger|OrOlder)\b|CASAgeGenderFlags\.(?:Adult|Teen|Child|Elder|YoungAdult|Toddler|Baby)|AgingState/, ['s.Age == CASAgeGenderFlags.Adult', 'if (s.TeenOrAbove)', 's.IsElder'], ['Agent', 'Stage']],
  ['gender', /\.Gender\b|Is(?:Male|Female)\b|CASAgeGenderFlags\.(?:Male|Female)/, ['s.IsFemale', 's.Gender == g'], ['Gendered']],
  ['species', /\.Species\b|Is(?:Human|Pet|Horse|Cat|Dog|Puppy|Kitten|ADogSpecies|Foal|LittleDog|Unicorn|Deer|Raccoon)\b|CASAgeGenderFlags\.(?:Human|Horse|Cat|Dog|LittleDog)/, ['s.IsHuman', 'd.Species == CASAgeGenderFlags.Horse'], ['IsHumanoid']],
  ['occult', /Occult|Is(?:Vampire|Werewolf|Witch|Fairy|Ghost|Zombie|Mummy|Genie|Mermaid|ImaginaryFriend|Robot|EP11Bot|FrankensteinBot|PlantSim|Alien|Unicorn|Wizard|Fairy)\b|DeathStyle|SupernaturalData/, ['s.IsVampire', 'OccultManager.HasOccultType(x)', 's.IsGhost'], ['IsVamp']],
  ['career', /Occupation|\bCareer\b|CareerManager|CareerLevel|\.Job\b|School|IsRetired|Profession|Moonlight/, ['s.Occupation != null', 's.CareerManager.Occupation'], ['Careers2']],
  ['celebrity', /Celebrity|CelebrityLevel|Fame/, ['s.CelebrityLevel > 2'], ['Celebrate']],
  ['traits', /TraitManager|HasTrait|TraitNames\.|\.Traits\b|LifetimeWish|Zodiac|Favorite/, ['s.TraitManager.HasElement(TraitNames.Evil)'], ['Traitor']],
  ['partner', /Partner|IsMarried|IsSteady|IsPregnant|Pregnancy|Fiance|Romantic|IsEngaged/, ['s.Partner == null', 's.IsPregnant'], ['Departure']],
  ['home lot', /LotHome|\.HomeLot\b|IsHomeless|Household\.LotHome|IsTownie|IsServiceNpc|LotId\b/, ['h.LotHome != null', 'IsTownie'], ['LotCurrent']],
  ['world', /World(?:Name|Type)?\b|GameUtils\.(?:GetCurrentWorld|IsInstalled|IsOnVacation|IsFutureWorld|IsUniversityWorld)|\bHomeWorld\b|IsTouristHousehold|IsPreviousTravelerHousehold|IsAlienHousehold/, ['GameUtils.GetCurrentWorld()', 's.HomeWorld == w', 'h.IsTouristHousehold'], ['Worldly']],
  ['service/role', /IsSpecialHousehold|Service|AssignedRole|\bRole\b|NpcHousehold|IsServicePerson|PetHousehold|MermaidHousehold|IsBurglar|TouristHousehold|ProfessionalHousehold/, ['h.IsSpecialHousehold', 's.AssignedRole != null', 'Household.NpcHousehold'], ['Rolex']],
  ['relationship-to-actor', /Relationship\.Get\b|Relationship\.Get\(|\.GetRelationship|LTR|LongTermRelationship|AreFriends|AreRomantic|IsFriend|Liking|\.Genealogy\b|IsRelated/, ['Relationship.Get(a, b, false)', 'r.LTR.Liking > 10'], ['Relevant']],
];

function selfTestRegexes(): number {
  let fail = 0;
  for (const [name, r] of Object.entries(RX)) {
    for (const s of r.yes) if (!r.re.test(s)) { fail++; console.error(`regex ${name}: must match: ${s}`); }
    for (const s of r.no) if (r.re.test(s)) { fail++; console.error(`regex ${name}: must not match: ${s}`); }
  }
  for (const [name, re, yes, no] of FACETS) {
    for (const s of yes) if (!re.test(s)) { fail++; console.error(`facet ${name}: must match: ${s}`); }
    for (const s of no) if (re.test(s)) { fail++; console.error(`facet ${name}: must not match: ${s}`); }
  }
  // Target call regexes from callRe(): qualified anywhere, unqualified only in the owner's file.
  const q = callRe('Household', 'GetTownieHouseholds');
  const cases: [RegExp, string, boolean][] = [
    [q.qual, 'foreach (Household h in Household.GetTownieHouseholds())', true],
    [q.qual, 'foreach (Household h in Sims3.Gameplay.CAS.Household.GetTownieHouseholds())', true],
    [q.qual, 'x.GetTownieHouseholds()', false],
    [q.unqual, 'foreach (Household h in GetTownieHouseholds())', true],
    [q.unqual, 'foo.GetTownieHouseholds()', false],
    [q.unqual, 'MyGetTownieHouseholds()', false],
    [callRe('SimDescription', 'Find').qual, 'SimDescription d = SimDescription.Find(id);', true],
    [callRe('SimDescription', 'Find').qual, 'MiniSimDescription m = MiniSimDescription.Find(id);', false],
    [callRe('MiniSimDescription', 'Find').qual, 'MiniSimDescription m = MiniSimDescription.Find(id);', true],
  ];
  for (const [re, s, want] of cases) if (re.test(s) !== want) { fail++; console.error(`callRe ${re}: ${want ? 'must' : 'must not'} match: ${s}`); }
  return fail;
}

// ---------------------------------------------------------------------------------------------------------------
// Sources and the enclosing member (ILSpy layout: tabs, the brace on its own line).
type Src = { assembly: string; file: string; base: string; text: string; lines: string[] };
const CONTROL = /^(if|for|foreach|while|switch|using|lock|else|try|catch|finally|do|return|fixed|checked|unchecked|case|default)\b/;
const ARROW = /^\t+(?:(?:public|private|protected|internal|static|override|virtual|sealed|new)\s+)+[\w<>\[\],.? ]+?\s+(\w+)(?:\([^)]*\))?\s*=>/;
const indent = (l: string) => l.length - l.replace(/^\t+/, '').length;
const esc = (x: string) => x.replace(/[^\w]/g, '\\$&');

function enclosing(lines: string[], i: number): { cls: string; method: string; start: number; end: number } {
  let method = ARROW.exec(lines[i])?.[1] ?? '', cls = '', start = method ? i : 0, depth = indent(lines[i]);
  for (let k = i - 1; k >= 0 && depth > 0; k--) {
    const d = indent(lines[k]), t = lines[k].trim();
    const brace = '\t'.repeat(d) + '{', next = lines[k + 1] ?? '';
    // a constructor's `: base(...)` / `: this(...)` line may sit between its header and the brace
    if (!t || d >= depth || (next !== brace && !(RX.ctorInit.re.test(next) && lines[k + 2] === brace))) continue;
    depth = d;
    const c = /\b(?:class|struct|interface)\s+(\w+)/.exec(t);
    if (c) { cls = cls ? c[1] + '.' + cls : c[1]; continue; }
    if (cls || method || CONTROL.test(t) || /^(get|set|add|remove)$/.test(t)) continue;
    const sig = t.replace(/^\[.*?\]\s*/, '');
    method = (sig.includes('(') ? /([\w.]+)\s*(?:<[^>()]*>)?\s*\(/.exec(sig)?.[1] : /(\w+)$/.exec(sig)?.[1]) ?? '?';
    start = k;
  }
  let end = start;
  if (start !== i || !ARROW.test(lines[i])) {
    const md = indent(lines[start]);
    end = start + 1;
    while (end < lines.length - 1 && lines[end] !== '\t'.repeat(md) + '}') end++;
  }
  return { cls: cls || '?', method: method || '?', start, end };
}

function walk(dir: string, out: string[] = []): string[] {
  for (const n of readdirSync(dir).sort()) {
    const p = join(dir, n);
    if (statSync(p).isDirectory()) walk(p, out); else if (n.endsWith('.cs')) out.push(p);
  }
  return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Targets: the roots, the wrappers (declared and discovered), the by-id finders.
type Target = { name: string; owner: string; member: string; kind: 'root' | 'wrapper' | 'by-id' | 'count'; qual: RegExp; unqual?: RegExp; found?: string; declFile?: string; per?: boolean };
function callRe(owner: string, member: string): { qual: RegExp; unqual: RegExp } {
  return { qual: new RegExp(`(?<![\\w])${esc(owner)}\\.${esc(member)}\\(`), unqual: new RegExp(`(?<![\\w.])${esc(member)}\\(`) };
}
const rootT = (name: string, re: RegExp): Target => ({ name, owner: name.split('.')[0], member: name.split('.')[1], kind: 'root', qual: re });
const callT = (owner: string, member: string, kind: Target['kind'], found?: string, declFile?: string): Target => ({ name: `${owner}.${member}`, owner, member, kind, ...callRe(owner, member), found, declFile });
const TARGETS: Target[] = [
  rootT('Household.sHouseholdList', RX.rootHousehold.re),
  rootT('Relationship.sAllRelationships', RX.rootRelationship.re),
  rootT('MiniSimDescription.sMiniSims', RX.rootMini.re),
  ...['EverySimDescription', 'EveryHumanSimDescription', 'EveryPetSimDescription', 'AllSimsLivingInWorld', 'AllTownieSimDescriptions',
    'GetTownieHouseholds', 'GetHouseholdsLivingInWorld'].map(m => callT('Household', m, 'wrapper')),
  callT('SimDescription', 'GetSimDescriptionsInWorld', 'wrapper'),
  callT('Relationship', 'GetRelationships', 'wrapper'),
  // Relationship.Get with one argument (a Sim or a description) enumerates that Sim's relationships; the 3- and 4-argument
  // overloads are pair lookups, not walks.
  { name: 'Relationship.Get(1-arg)', owner: 'Relationship', member: 'Get', kind: 'wrapper', qual: RX.relGet1.re, unqual: RX.relGet1Own.re, per: true },
  callT('MiniSimDescription', 'Find', 'by-id'),
];
const COUNT_ONLY = callT('SimDescription', 'Find', 'count');

type Site = { target: Target; src: Src; line: number; cls: string; method: string; start: number; end: number };
const mkey = (s: { src: Src; cls: string; method: string }) => `${s.cls}.${s.method}`;

function scanTarget(t: Target, srcs: Src[]): Site[] {
  const out: Site[] = [];
  for (const src of srcs) {
    const own = t.declFile ? src.file === t.declFile : src.base === t.owner + '.cs';
    if (!src.text.includes(t.member)) continue;
    src.lines.forEach((l, i) => {
      if (t.kind === 'root' && RX.rootDecl.re.test(l)) return;
      const hit = t.qual.test(l) || (own && !!t.unqual?.test(l));
      if (!hit) return;
      const d = RX.memberDecl.re.exec(l);
      if (d && d[2] === t.member && own) return;                             // the wrapper's own declaration
      const e = enclosing(src.lines, i);
      out.push({ target: t, src, line: i + 1, ...e });
    });
  }
  return out;
}

// A static member of the root's owner family that returns a pool built from a root or wrapper is a wrapper too.
function discoverWrappers(sites: Site[]): Target[] {
  const known = new Set(TARGETS.map(t => `${t.owner}.${t.member}`));
  const found: Target[] = [];
  for (const s of sites) {
    const head = s.src.lines[s.start];
    const d = RX.memberDecl.re.exec(head);
    if (!d || !/\bstatic\b/.test(head) || !RX.poolType.re.test(d[1].trim())) continue;
    const owner = s.cls.split('.').pop()!, name = `${owner}.${d[2]}`;
    if (known.has(name) || s.target.kind === 'by-id') continue;
    known.add(name);
    found.push(callT(owner, d[2], 'wrapper', `returns ${d[1].trim()} built from ${s.target.name}`, s.src.file));
    found[found.length - 1].per = poolOf(s.target) === 'per-sim';
  }
  return found;
}

// ---------------------------------------------------------------------------------------------------------------
// Heuristic class per method.
type Cls = 'a' | 'b' | 'c' | 'u' | 's' | 'x' | '?';
type Heur = { cls: Cls; draws: string; callback: string; facets: string; pool: string; note: string; returnsPool: boolean };

function bodyOf(s: Site): string { return s.src.lines.slice(s.start, s.end + 1).join('\n'); }

function callbackOf(s: Site): string {
  const m = s.method;
  if (m === '?') return 'none';
  if (new RegExp(`AddAlarm\\w*\\([^;]*\\b${esc(m)}\\b`).test(s.src.text)) return RX.dailyName.re.test(m) || new RegExp(`AddAlarm(?:Repeating|Day)\\w*\\([^;]*\\b${esc(m)}\\b`).test(s.src.text) ? 'daily' : 'alarm';
  if (RX.dailyName.re.test(m)) return 'daily';
  if (new RegExp(`(?:AddListener|EventListener|\\+=)[^;]*\\b${esc(m)}\\b`).test(s.src.text) || RX.eventName.re.test(m)) return 'event';
  return 'none';
}

function facetsOf(body: string): string {
  const f = FACETS.filter(([, re]) => re.test(body)).map(([n]) => n);
  if (RX.liveObj.re.test(body)) f.push('live-object');
  return f.join(';') || 'none';
}

function poolOf(t: Target): string {
  if (t.kind === 'by-id' || t.kind === 'count') return 'by-id';
  if (t.member === 'GetRelationships' || t.per) return 'per-sim';
  return 'global';
}

function heuristic(sites: Site[], callerDraw: Map<string, string>, wrapperNames: Set<string>): Heur {
  const s = sites[0], body = bodyOf(s), key = mkey(s);
  const head = s.src.lines[s.start], d = RX.memberDecl.re.exec(head);
  const returnsPool = !!d && RX.poolType.re.test(d[1].trim());
  const draw = RX.draw.re.exec(body)?.[0].replace(/\($/, '') ?? callerDraw.get(key) ?? '';
  const draws = draw ? `y ${draw}` : 'n';
  const callback = callbackOf(s);
  const pools = [...new Set(sites.map(x => poolOf(x.target)))];
  const pool = pools.includes('global') ? 'global' : pools.includes('per-sim') ? 'per-sim' : 'by-id';
  const facets = facetsOf(body);
  const ownerKey = `${s.cls.split('.').pop()}.${s.method}`;
  const base = { draws, callback, facets, pool, returnsPool };
  if (wrapperNames.has(ownerKey)) return { ...base, cls: 'x', note: 'wrapper: classed at its callers' };
  if (s.src.assembly === 'UI' || /[/.]UI[/.]|EditTown|Cheat|Debug/.test(s.src.file) || RX.ui.re.test(s.cls) || RX.uiMethod.re.test(s.method)) return { ...base, cls: 'u', note: '' };
  if (RX.saveName.re.test(s.method)) return { ...base, cls: 's', note: '' };
  if (draw && pool === 'global') return { ...base, cls: 'b', note: '' };
  if (callback === 'alarm' || callback === 'daily' || RX.upkeepName.re.test(s.method)) return { ...base, cls: 'c', note: '' };
  if (pool === 'by-id') return { ...base, cls: 'a', note: 'by-id lookup: store miss path (MH-5)' };
  if (pool === 'per-sim') return { ...base, cls: 'a', note: draw ? 'pick over one Sim\'s relationships: F has none with residents (§3.6 pin), vanilla' : 'walk of one Sim\'s relationships' };
  if (RX.household.re.test(body)) return { ...base, cls: 'a', note: '' };
  return { ...base, cls: '?', note: '' };
}

// One hop up: a method that returns a pool is a draw site when a caller draws over its result.
function callerDraws(methods: Map<string, Site[]>, srcs: Src[]): Map<string, string> {
  const out = new Map<string, string>();
  for (const [key, sites] of methods) {
    const s = sites[0], d = RX.memberDecl.re.exec(s.src.lines[s.start]);
    if (!d || !RX.poolType.re.test(d[1].trim()) || s.method === '?') continue;
    const owner = s.cls.split('.').pop()!;
    for (const c of srcs) {
      const own = c.file === s.src.file;
      if (!c.text.includes(s.method + '(')) continue;
      const re = own ? new RegExp(`(?<![\\w])(?:(?:this|${esc(owner)})\\.)?${esc(s.method)}\\(`) : new RegExp(`\\b${esc(owner)}\\.${esc(s.method)}\\(`);
      c.lines.forEach((l, k) => {
        if (out.has(key) || !re.test(l) || RX.memberDecl.re.test(l)) return;
        const e = enclosing(c.lines, k);
        if (e.method === s.method) return;
        const m = RX.draw.re.exec(c.lines.slice(e.start, e.end + 1).join('\n'));
        if (m) out.set(key, `${m[0].replace(/\($/, '')} in caller ${e.cls}.${e.method}`);
      });
    }
  }
  return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Manual review: method key (Class.Method, nested classes dotted) -> class, facet hint, note. Overrides the heuristic.
type Review = [Cls, string, string];
// Read by hand (2026-11-26, Steam 1.67 decompile): every global-pool method the heuristic put in b, left open, or put in a/c,
// and every u/s method with a draw. The per-Sim, by-id and wrapper rows were read on 2026-12-04 (second block below).
const REVIEW: Record<string, Review> = {
  'AcademicCareer.RefreshProfessors': ['b', 'age;career', "random professor or jobless adult, active household excluded"],
  'AddHorse.AddHorse': ['b', 'species;home lot;world', "random in-world household with a free box stall"],
  'AddPet.AddPet': ['b', 'species;home lot', "random non-active household with pet capacity gets pet"],
  'AddRoommate.AddRoommate': ['b', 'home lot;world', "random apartment household; active not excluded on apartments"],
  'AddServoBot.AddServoBot': ['b', 'species;home lot', "random non-active household with a bot bed gets a servo"],
  'AddSim.AddSim': ['b', 'age;species;partner', "random non-active household gets a new Sim"],
  'AgingManager.AgeVacationWorldSims': ['c', '', "ages every vacation-world mini Sim, random death delay"],
  'Athletic.FindSoccerOpponentAndSetSkill': ['b', 'service/role;relationship-to-actor;live-object', "weighted random tournament opponent from all households"],
  'Autonomy.OnceADayCallback': ['c', '', "daily minimum funds for every household"],
  'Bin.PlaceHousehold': ['u', '', "edit-town bin placement, re-adds merged household to list"],
  'Career.ChooseBoss': ['b', 'age;career', "random boss from unemployed adults of other households"],
  'CharacterImportCommands.GatherSimDescriptionsAndLogHouseholdInformation': ['s', '', "world-builder character import gathering and logging"],
  'CharacterImportCommands.GatherSimDescriptionsInTheWorld': ['s', '', "world-builder import index by id"],
  'CharacterImportOnGameLoad.EnsureRelationshipsBetweenFamilyMembers': ['s', '', "adds missing family relationships on load"],
  'CharacterImportOnGameLoad.GatherHouseholdsAndDisposeCruft': ['s', '', "world-builder import, destroys stale households on load"],
  'CharacterImportOnGameLoad.GatherSimDescriptionsAndDisposeCruft': ['s', '', "world-builder import, disposes in-world descriptions on load"],
  'CharacterImportOnGameLoad.RemapSimDescriptionIds': ['s', '', "new-game id remap map, travelers removed"],
  'Cheats.AddSupernaturalSimsToWorld.Run': ['u', '', "cheat; removal branch strips occult from every other Sim"],
  'Commands.DoBabyBoom': ['u', '', "cheat: babies at every household home"],
  'Commands.OnSpawn': ['u', '', "cheat command spawns Sims into random households"],
  'Daycare.UpdateDaycareChildren': ['b', 'age;home lot', "shuffled households give daycare children, else a new family"],
  'Demographics.Collect': ['b', 'age;gender;species;occult;career;home lot', "population stats drive story progression spawns"],
  'Demographics.ElderDensityDemographic.Value': ['b', 'age', "elder share steers story progression"],
  'Demographics.FairyPopulationDemographic.Value': ['b', 'species;occult', "fairy share of humans drives story progression"],
  'Demographics.MermaidPopulationDemographic.Value': ['b', 'species;occult', "mermaid share of humans steers story progression"],
  'Demographics.PetPopulationDemographic.Value': ['b', 'world', "pet-lot share of in-world households steers story progression"],
  'Demographics.ServoBotPopulationDemographic.Value': ['b', 'species', "servo bot share steers spawn decisions"],
  'Demographics.VampirePopulationDemographic.Value': ['b', 'species;occult', "vampire share of humans drives story progression"],
  'Demographics.WerewolfPopulationDemographic.Value': ['b', 'species;occult', "werewolf share of humans steers spawns"],
  'Demographics.WitchPopulationDemographic.Value': ['b', 'species;occult', "witch share of humans steers story progression"],
  'FireFightingJob.FindSimToTrap': ['b', 'age;service/role;live-object', "random live non-active Sim off active lots"],
  'GameStates.PostTravelingFixUp': ['s', '', "travel return fixup; returns the Sims it fixed (wrapper by shape only)"],
  'GameStates.SwitchWorlds': ['s', '', "travel departure; sends away Sims back home"],
  'Household.Cleanup': ['s', '', "load-time household list fixup, duplicate and empty removal"],
  'Household.DestroyAlienHousehold': ['x', '', "removes the special alien household"],
  'Household.DestroyHouseholdsWithoutGuardians': ['u', '', "edit-town entry deletes households with no teen or older"],
  'Household.DestroyMermaidHousehold': ['c', '', "removes and destroys the mermaid special household"],
  'Household.DestroyPetHousehold': ['x', '', "removes the special pet household from the list"],
  'Household.DestroyServobotHousehold': ['x', '', "removes the special servobot household from the list"],
  'Household.Dispose': ['x', '', "removes the disposed household from the global list"],
  'Household.Find': ['a', '', "by-id household lookup"],
  'Household.FindSuitableServiceAndTownieAccomodations': ['c', '', "assigns virtual homes to every townie household, no pick"],
  'Household.FindSuitableVirtualHome': ['b', 'home lot', "ranks townie households by funds, then weighted random lot"],
  'Household.Household': ['x', '', "constructor registers household in the global list"],
  'Household.OneDayPassedUniversityUpdates': ['c', '', "end of term for every academic career in all households"],
  'ImprovedProtestSituation.ScheduleTodaysprotest': ['b', 'age;service/role;live-object', "daily random protest leader among instantiated NPC adults"],
  'IndustrialOven.HireNewChef': ['b', 'age;service/role', "random eligible townie chef, else new Sim into random townie household"],
  'KillRoommate.SelectTarget': ['b', 'home lot;world', "random dorm or apartment household, then random member"],
  'LifeEventManager.PurgeLifeEvents': ['c', '', "periodic life-event purge for every Sim"],
  'LogicSkill.FindSuitableChessRankOpponent': ['b', 'relationship-to-actor;live-object', "weighted random chess opponent, needs instantiated Sim"],
  'LunarCycleManager.PossiblySpawnZombie': ['b', 'age;occult', "random townie zombified on full moon"],
  'LunarCycleManager.TriggerLunarEvents': ['b', 'occult;traits;live-object', "random full-moon zombies plus a lunacy buff walk over all Sims"],
  'MartialArts.FindSparTournamentOpponent': ['b', 'age;service/role;relationship-to-actor;live-object', "weighted random tournament opponent, needs the live Sim"],
  'MiniSimDescription.AddMiniSim': ['s', '', "adds or updates the mini record of one Sim"],
  'MiniSimDescription.AddMiniSimLite': ['x', '', "registers a mini description by id"],
  'MiniSimDescription.AddMiniSims': ['s', '', "travel return: refresh mini records for every world Sim"],
  'MiniSimDescription.Clear': ['s', '', "nulls mini Sim table on reset"],
  'MiniSimDescription.Find': ['a', '', "by-id lookup"],
  'MiniSimDescription.IsIdUsed': ['x', '', "id uniqueness check"],
  'MiniSimDescription.PackSim': ['s', '', "travel pack of one Sim found by id"],
  'MiniSimDescription.RemoveMSD': ['c', '', "removes one mini Sim and back-references"],
  'MiniSimDescription.UpdateMiniSim': ['x', '', "mini record index insert or refresh for one Sim"],
  'MiniSimDescription.UpdateOtherMiniRelationship': ['x', '', "mini relationship index maintenance for one Sim"],
  'NPCMermaidManager.DEBUG_HowManyMermaidsInWorld.Run': ['u', '', "debug count of mermaids per household group"],
  'NPCShowManager.GetRandomNPC': ['b', 'career;live-object', "random performer from residents, falls back to a random townie"],
  'NpcBonfireParty.StartNpcBonfireParty': ['b', 'age;home lot;relationship-to-actor', "NPC party host and guests from candidate hosts"],
  'NpcCostumeParty.StartNpcCostumeParty': ['b', 'age;home lot;relationship-to-actor', "candidate host pick plus guest selection"],
  'NpcFeastParty.StartNpcFeastParty': ['b', 'age;home lot;relationship-to-actor', "host from known-Sim or all-human candidates"],
  'NpcHouseParty.StartNpcHouseParty': ['b', 'age;species;home lot;service/role;relationship-to-actor;live-object', "random NPC party host from known Sims or all humans"],
  'NpcJuiceKeggerParty.StartNpcJuiceKeggerParty': ['b', 'age;home lot;relationship-to-actor', "candidate host pick plus guest selection"],
  'NpcMasqueradeBallParty.StartNpcMasqueradeBallParty': ['b', 'age;home lot;relationship-to-actor', "host from known-Sim or all-human candidates"],
  'NpcParty.GetCandidateHosts': ['b', 'species;relationship-to-actor', "host pool: Sims known to the household, or all humans (coin flip)"],
  'NpcParty.GetRandomNpcCelebrityGuest': ['b', 'age;species;celebrity;service/role;relationship-to-actor', "random celebrity guest from in-world Sims"],
  'NpcParty.ScheduleUniversityWelcomeParty': ['b', 'age;species;home lot;service/role;live-object', "random host from all humans on dorm move-in"],
  'NpcParty.StartNpcParty': ['b', 'age;home lot;relationship-to-actor', "candidate host pick plus guest selection"],
  'NpcPoolParty.StartNpcPoolParty': ['b', 'age;home lot;relationship-to-actor', "candidate host pick plus guest selection"],
  'NpcTailgatingParty.StartNpcTailgatingParty': ['b', 'age;species;home lot;service/role;relationship-to-actor;live-object', "random NPC party host from known Sims or all humans"],
  'NpcVictoryParty.StartNpcVictoryParty': ['b', 'age;home lot;relationship-to-actor', "NPC party host and guests from candidate hosts"],
  'Occupation.AddCoworker': ['b', 'age;career', "random coworker from unemployed adults outside the owner household"],
  'Occupation.TryGetCandidateResidentialLots': ['b', 'home lot;world', "other households' home lots as job sites"],
  'OnlineDatingManager.OnlineDatingRecord.PopulateMatches': ['b', 'age;species;celebrity;relationship-to-actor', "shuffled world Sims become dating matches, own household skipped"],
  'Opportunity.TryForceRequirements': ['u', '', "only caller is the debug add-opportunity interaction"],
  'OutfitUtils.Simulator.AddObject': ['u', '', "debug broken-outfit report over every world Sim"],
  'PerformanceCareer.OnLevelUp': ['b', 'service/role;live-object', "relationships with all matching venue proprietors (set, not pick)"],
  'PetAdoption.CreatePetInNeighbor': ['b', 'age;gender;species;home lot', "random female adult pet or random household gets litter"],
  'Phone.Call.GetAllValidCallees': ['a', '', "callees filtered by the actor's relationship liking"],
  'Phone.Call.GetAllValidTextees': ['a', '', "text picker limited to Sims related to actor"],
  'Phone.Call.GetAppropriateCallers': ['a', '', "incoming callers filtered by relationship liking to the actor"],
  'Phone.CallProtector.Definition.Test': ['a', '', "picker of protectors the actor knows well"],
  'PrivateEye.FindAndAddFirstCoworker': ['b', 'age;career', "coworkers drawn from unemployed adults across households"],
  'PrivateEyeInteractions.Stakeout.InitiateCrimeToWitness': ['b', 'age;career;live-object', "random live criminal and victim outside the actor household"],
  'PromSituation.PushAllNpcTeensToLocationOneShot': ['b', 'age;partner;live-object', "instantiates and pushes every NPC teen to prom (set, not pick)"],
  'PropertyData.PrivateLot.Dispose': ['b', 'home lot', "yes/no: does any other household own the lot (decides subtype)"],
  'PropertyData.PrivateLot.MoveHomeLot': ['c', '', "every other household sells its share of the moved lot"],
  'RealEstateManager.AlarmCallback': ['c', '', "weekly property payouts per household in home world"],
  'RealEstateManager.AllPropertiesFromAllHouseholds': ['c', '', "property index for sell-off on bulldoze or dispose"],
  'Relationship.ClearStatics': ['s', '', "resets the relationship dictionary on world reset"],
  'Relationship.DecayAll': ['c', '', "daily relationship decay and pruning of empty pairs"],
  'Relationship.Get': ['x', '', "wrapper: one Sim's relationships, creates empty entry"],
  'Relationship.GetInternal': ['a', '', "by-pair relationship lookup or create"],
  'Relationship.GetMiniRelationships': ['a', '', "relationships of one given Sim"],
  'Relationship.LearnInfoAboutHouseholdsAndRelatives': ['s', '', "world-file load: kin learn info about each other"],
  'Relationship.RemoveReferencesToSim': ['c', '', "removes references to a Sim from everyone it knows"],
  'Relationship.RemoveRelationship': ['x', '', "removes one relationship pair from the index"],
  'Relationship.RemoveSimDescriptionRelationships': ['c', '', "removes a dying Sim's relationship entries"],
  'RemoveRoommate.SelectTarget': ['b', 'home lot', "random dorm/apartment household, then random member"],
  'ResortManager.TryHaveWedding': ['b', 'age;partner;relationship-to-actor', "random townie couple and guests for NPC resort wedding"],
  'RoleManagerTask.Simulate': ['b', 'home lot;world;service/role;live-object', "gives role givers and roles to resident or townie Sims"],
  'RomanceVisibilityState.EnsureRomanceVisibilityStatesForRomanticLtrs': ['s', '', "fixup pass over all romantic relationships"],
  'RoommateManager.RoommateValidation': ['b', 'age;gender;species;home lot;service/role', "random townie roommate for the active household"],
  'School.RemoveAllAfterschoolActivitiesInWorld': ['c', '', "clears afterschool activities for everyone without EP4"],
  'Secrets.GetFormatedString': ['b', 'age', "random Sims by age band named in a secret text"],
  'ShowStage.CreateAnNPCPerformer': ['b', 'age;species;service/role', "random townie becomes stage performer, instantiated if needed"],
  'Sim.CallForProtector.Definition.Test': ['a', '', "picker of protectors liked by the actor"],
  'Sim.DEBUG_RemoveBadOutfitCategories.Run': ['u', '', "debug outfit cleanup for every Sim"],
  'Sim.MakeWorldNpcSimsGoInsideHome': ['c', '', "new-game alarm sends every NPC at home indoors"],
  'SimDescription.Find': ['a', '', "by-id lookup"],
  'SimDescription.GenealogyValidation': ['s', '', "genealogy fixup walk over all Sims; no caller found"],
  'SimDescription.IsSimDescriptionIdUnique': ['x', '', "new description id uniqueness check"],
  'SimDescription.PurgeDistantGenealogyRelations': ['c', '', "trims distant family tree links for all living Sims"],
  'SimDescription.SimDescriptionEnumereator.Reset': ['x', '', "enumerator plumbing over households, the bin and urnstones"],
  'SmartphoneModel.UpdateSimsToShow': ['b', 'traits', "random influence-skill Sims; filter is a skill level"],
  'SocialComponent.FindSimsOfRelationshipType': ['b', 'age;world;service/role;relationship-to-actor;live-object', "opportunity targets; the vacation-local case walks all residents"],
  'SpellBook.CastSpell.SpellSummon': ['b', 'relationship-to-actor;live-object', "random summon target from residents passing the summon test"],
  'StoryAction.FindOccultSimDescription': ['b', 'age;occult', "first non-active Sim matching predicate and occult type"],
  'StoryAction.SelectRandomHousehold': ['b', 'none', "uniform random non-active household; filter is the caller's predicate"],
  'StoryAction.SelectRandomSimDescription': ['b', 'age;gender;career;partner;home lot', "story progression random pick; filter is the caller's predicate"],
  'StoryProgressionService.LogAgeDistribution': ['u', '', "debug age histogram, result unused"],
  'TelemetryStats.ReportCumulativeMeasurements': ['a', '', "relationship stats only for the selected Sim's household members"],
  'Terrain.DEBUG_PopulateWorldWithSims.Run': ['u', '', "debug cheat: fills the world and shows population counts"],
  'Terrain.PushRandomNpcToVisitLot.Run': ['u', '', "debug terrain interaction (debug list only)"],
  'TownieMaker.KillEmAll.Definition.AddTownieSimsSpecificIsteractions': ['u', '', "debug kill menu listing townie households"],
  'TownieMaker.KillEmAll.Run': ['u', '', "debug object destroying all townie households"],
  'TownieMaker.Summon.Definition.AddInteractions': ['u', '', "debug summon menu per townie household"],
  'TravelUtil.SpecialStoryProgressionAtUniversity': ['c', '', "simulates academic terms for all non-active Sims"],
  'TrickOrTreatSituation.SendNPCTrickOrTreaters': ['b', 'age;world;live-object', "sends every at-home child/teen of in-world NPC households (no pick, set changes)"],
  'WishingWell.WishForLove.CreateRomanticInterest': ['b', 'none', "new Sim added to a random townie household"],
  // Read by hand (2026-12-04, Steam 1.67 decompile): the per-Sim, by-id and wrapper rows the first pass left to rules.
  'AcademicCourse.SocializeTone.Update': ['b', 'career;relationship-to-actor', "random stranger classmate from all academic Sims; only actor household excluded"],
  'ActiveCareer.FixUpActiveCareers': ['s', '', "load fixup: repairs the work location of every active career"],
  'ActiveNodeBase.NodeSubject.SimDescription': ['a', '', "by-id: the subject of one wish node"],
  'AddSim.FindPartner': ['a', '', "partner for a given parent from that parent's own relationships"],
  'AgeUp.RunNonPersistable': ['a', '', "one Sim's age-up; a teen loses the best-friend-forever flag on own relationships"],
  'AgingState.AgeTransitionCompleted': ['a', '', "one Sim's age change: refreshes its own relationship states"],
  'Bartending.CreateCustomDrinkUi': ['a', '', "by-id: the Sim a custom drink is named after"],
  'BrainEnhancingMachinePro.RemoteViewingSpecificSim.Definition.PopulatePieMenuPicker': ['a', '', "picker of Sims past teen age the actor knows, off this lot"],
  'BrainEnhancingMachinePro.RemoteViewingSpecificSim.Definition.Test': ['a', '', "interaction test: actor knows a Sim past teen age who is off this lot"],
  'BuffBetrayed.BuffInstanceBetrayed.ImportContentSpecial': ['s', '', "load: the buff finds its victim by id"],
  'BuffBetrayed.BuffInstanceBetrayed.OnTimeOutUpdated': ['a', '', "by-id: the buff's own betrayer when the timer runs out"],
  'BuffHeartBroken.BuffInstanceHeartBroken.ImportContentSpecial': ['s', '', "load: the buff finds its missed Sim by id"],
  'BuffJustMarried.BuffInstanceJustMarried.PickSimsToGiveGifts': ['a', '', "wedding gift givers ranked from the couple's own relationships"],
  'BuffMourning.BuffInstanceMourning.ImportContentSpecial': ['s', '', "load: the buff finds its missed Sim by id"],
  'CASLogic.FixSimsFunction': ['u', '', "debug outfit fix tool over every world Sim"],
  'CarUFO.AbductSimA.Definition.GetValidCandidates': ['a', '', "picker of Sims the actor knows outside its own household"],
  'CareerManager.FixUpCareersAndCareerLocations': ['s', '', "load fixup of jobs, schools, boss and coworker links for all humans"],
  'CauseEffectService.BuildTimeStatues': ['a', '', "by-id: the record holder of each time statue"],
  'CauseEffectService.RequestTimeTravelerSimDesc': ['a', '', "by-id: the stored time traveler NPC, unpacked or newly made"],
  'CelebrityManager.GetCelebritiesKnownCount': ['a', '', "counts celebrities the owner knows, in and out of world"],
  'CelebrityManager.GetCelebritiesKnownInThisWorld': ['a', '', "celebrities among the owner's relationships"],
  'CelebrityManager.OnLevelDown': ['a', '', "owner lost all fame: clears impressed flags on own relationships"],
  'ChallengeDelegateFunctions.BeBestFriendsWithASimStartFunction': ['a', '', "owner's human best friends"],
  'ChallengeDelegateFunctions.BeBestFriendsWithCatStartFunction': ['a', '', "cat-loving owner's cat best friends"],
  'ChallengeDelegateFunctions.BeDatingSimSimStartFunction': ['a', '', "the Sim the owner is on a date with"],
  'ChallengeDelegateFunctions.BeEnemiesSimStartFunction': ['a', '', "owner's human enemies"],
  'ChallengeDelegateFunctions.BeFriendsWithASimStartFunction': ['a', '', "owner's human friends"],
  'ChallengeDelegateFunctions.BeInARomanticRelationshipCheckFunction': ['a', '', "does the owner have any romance"],
  'ChallengeDelegateFunctions.CelebrityFriendsCountFunctionHelper': ['a', '', "counts the owner's unrelated celebrity friends"],
  'ChallengeDelegateFunctions.FriendFeedbackHelper': ['a', '', "counts the owner's friends of given ages"],
  'ChallengeDelegateFunctions.HaveDatedNDifferentSimsCheckFunction': ['a', '', "counts Sims the owner has dated"],
  'ChallengeDelegateFunctions.HaveNFriendsCheckFunction': ['a', '', "counts the owner's unrelated friends"],
  'ChallengeDelegateFunctions.HaveNFriendsCountFunction': ['a', '', "progress text: owner's unrelated friends"],
  'ChallengeDelegateFunctions.HaveNFriendsOrBetterCountFunction': ['a', '', "progress text: owner's unrelated friends, in and out of world"],
  'ChallengeDelegateFunctions.HaveNFriendsOrBetterMajorDreamCheckFunction': ['a', '', "counts the owner's unrelated friends, in and out of world"],
  'ChallengeDelegateFunctions.HaveNRichFriendsCheckFunction': ['a', '', "counts the owner's rich unrelated friends"],
  'ChallengeDelegateFunctions.HaveNRichFriendsCountFunction': ['a', '', "progress text: owner's rich unrelated friends"],
  'ChallengeDelegateFunctions.MakeSimSculptureFeedback': ['a', '', "by-id: the Sim a sculpture shows"],
  'ChallengeDelegateFunctions.RomanticRelationshipStartFunction': ['a', '', "owner's human romantic interests"],
  'ChallengeDelegateFunctions.WasFlirtyWithSimInLastNDays': ['a', '', "recent flirt check over the owner's relationships"],
  'CharacterImportCommands.ExportInvisibleSimsToFile': ['s', '', "world-builder export of homeless households to a file"],
  'CharacterImportCommands.ExportVisibleSimsToFile': ['s', '', "world-builder export of live Sims and households to a file"],
  'CharacterImportCommands.GetNonGhostOnlyHouseholds': ['x', '', "wrapper: world-builder pool, households that are not all staged ghosts"],
  'CharacterImportCommands.GetNonGhostSimDescriptions': ['x', '', "wrapper: world-builder pool, every Sim except staged ghosts"],
  'CharacterImportCommands.PreImportCleanup': ['s', '', "world-builder import: disposes every Sim that is not in the import sheet"],
  'CharacterImportOnGameLoad.SetMiscellaneousSimDescriptionAttributes': ['s', '', "world-builder import on load: one Sim's attributes, own protection cleared"],
  'Cheats.MakeMeKnowEveryone.Run': ['u', '', "cheat: active Sim becomes acquainted with every contactable Sim"],
  'Commands.OnCleanHouseholds': ['u', '', "cheat command: disposes non-live Sims of non-active households"],
  'Commands.OnDisplayCelebrityLevelHistogram': ['u', '', "debug histogram of celebrity levels"],
  'Commands.OnDisplayVampireStats': ['u', '', "debug vampire counts"],
  'Commands.OnFamilyFunds': ['u', '', "cheat command: sets funds of the household with a given name"],
  'Commands.OnForceSetCelebrityLevel': ['u', '', "cheat command: sets the celebrity level of every eligible human"],
  'Commands.ShowSimStats': ['u', '', "debug count of live Sims by kind"],
  'Computer.ChatSpecific.Definition.Test': ['a', '', "interaction test: actor knows someone to chat with"],
  'CookingProcess.Preparer': ['a', '', "by-id: the Sim who prepared the food"],
  'CrystalBall.HarmRandomRelationships': ['a', '', "schedules liking hits on one Sim's own relationships"],
  'CrystalBall.RandomLtrHitFunctor.Call': ['a', '', "delayed hit: one random relationship of one Sim loses liking"],
  'Demographics.HighestRomance.Add': ['a', '', "romance-level histogram update for one Sim and its relationships"],
  'Demographics.HighestRomance.GetHighestRomanceFor': ['a', '', "highest romance level among one Sim's relationships"],
  'Demographics.HighestRomance.GetHighestRomanceIgnoringOtherSim': ['a', '', "highest romance level of one Sim, one partner left out"],
  'Demographics.HighestRomance.Remove': ['a', '', "romance-level histogram update when one Sim leaves"],
  'Demographics.NumberBestFriends.Add': ['a', '', "best-friend histogram update for one Sim and its best friends"],
  'Demographics.NumberBestFriends.GetNumFriendsFor': ['a', '', "counts one Sim's best friends"],
  'Demographics.NumberBestFriends.Remove': ['a', '', "best-friend histogram update when one Sim leaves"],
  'Demographics.NumberEnemies.Add': ['a', '', "enemy-count histogram update for one Sim and its enemies"],
  'Demographics.NumberEnemies.GetNumEnemiesFor': ['a', '', "counts one Sim's enemies"],
  'Demographics.NumberEnemies.Remove': ['a', '', "enemy-count histogram update when one Sim leaves"],
  'Demographics.NumberFriends.Add': ['a', '', "friend-count histogram update for one Sim and its friends"],
  'Demographics.NumberFriends.GetNumFriendsFor': ['a', '', "counts one Sim's friends"],
  'Demographics.NumberFriends.Remove': ['a', '', "friend-count histogram update when one Sim leaves"],
  'DreamsAndPromisesDelegateFunctions.BeBestFriendsWithAPetStartFunction': ['a', '', "owner's pet best friends"],
  'DreamsAndPromisesDelegateFunctions.BeBestFriendsWithASimStartFunction': ['a', '', "owner's human best friends"],
  'DreamsAndPromisesDelegateFunctions.BeBestFriendsWithCatStartFunction': ['a', '', "cat-loving owner's cat best friends"],
  'DreamsAndPromisesDelegateFunctions.BeDatingSimSimStartFunction': ['a', '', "the Sim the owner is on a date with"],
  'DreamsAndPromisesDelegateFunctions.BeEnemiesSimStartFunction': ['a', '', "owner's human enemies"],
  'DreamsAndPromisesDelegateFunctions.BeFriendsWithAPetStartFunction': ['a', '', "owner's pet friends"],
  'DreamsAndPromisesDelegateFunctions.BeFriendsWithASimStartFunction': ['a', '', "owner's human friends"],
  'DreamsAndPromisesDelegateFunctions.BeInARomanticRelationshipCheckFunction': ['a', '', "does the owner have any romance"],
  'DreamsAndPromisesDelegateFunctions.CelebrityFriendsCountFunctionHelper': ['a', '', "counts the owner's unrelated celebrity friends"],
  'DreamsAndPromisesDelegateFunctions.HaveDatedNDifferentSimsCheckFunction': ['a', '', "counts Sims the owner has dated"],
  'DreamsAndPromisesDelegateFunctions.HaveNFriendsCheckFunction': ['a', '', "counts the owner's unrelated friends"],
  'DreamsAndPromisesDelegateFunctions.HaveNFriendsCountFunction': ['a', '', "progress text: owner's unrelated friends"],
  'DreamsAndPromisesDelegateFunctions.HaveNFriendsOrBetterCountFunction': ['a', '', "progress text: owner's unrelated friends, in and out of world"],
  'DreamsAndPromisesDelegateFunctions.HaveNFriendsOrBetterMajorDreamCheckFunction': ['a', '', "counts the owner's unrelated friends, in and out of world"],
  'DreamsAndPromisesDelegateFunctions.HaveNRichFriendsCheckFunction': ['a', '', "counts the owner's rich unrelated friends"],
  'DreamsAndPromisesDelegateFunctions.HaveNRichFriendsCountFunction': ['a', '', "progress text: owner's rich unrelated friends"],
  'DreamsAndPromisesDelegateFunctions.KnowADescendantSimStartFunction': ['a', '', "live Sims the owner knows that are its future kin"],
  'DreamsAndPromisesDelegateFunctions.KnowAFutureSimStartFunction': ['a', '', "live future-born Sims the owner knows"],
  'DreamsAndPromisesDelegateFunctions.KnowAServoBotStartFunction': ['a', '', "live bots the owner knows"],
  'DreamsAndPromisesDelegateFunctions.MakeSimSculptureFeedback': ['a', '', "by-id: the Sim a sculpture shows"],
  'DreamsAndPromisesDelegateFunctions.ProjectAHolographicSimCheckFunction': ['a', '', "bot owner knows a foreign teen-or-older Sim, own mini relationships"],
  'DreamsAndPromisesDelegateFunctions.RomanticRelationshipStartFunction': ['a', '', "owner's human romantic interests"],
  'DreamsAndPromisesDelegateFunctions.WasFlirtyWithSimInLastNDays': ['a', '', "recent flirt check over the owner's relationships"],
  'EvilMagicGnomeUtil.ShouldSimGetEvilGnomeInsteadOfRegular': ['a', '', "chance from one Sim's traits and average liking"],
  'EvilMagicGnomeUtil.TryGiveSimEvilGnomeInMail': ['a', '', "given household: member with most enemies sets the mail chance"],
  'FakeMetaAutonomy.CullLeastSignificantSims': ['c', '', "service pool upkeep: destroys idle pool Sims with the weakest relationships"],
  'Flowers.OnView': ['a', '', "by-id: the Sim who gave the flowers"],
  'FutureDescendantService.FutureDescendantHouseholdInfo.ChooseSimToFadeFromTimeLine': ['a', '', "pick inside one descendant household; ancestor by id"],
  'FutureDescendantService.FutureDescendantHouseholdInfo.Instantiate': ['a', '', "by-id: the stored ancestors; makes a new descendant household"],
  'FutureDescendantService.FutureDescendantHouseholdInfo.SortSimDescByAgeAndLTRComparison': ['a', '', "sort helper: by-id ancestor compared with two household members"],
  'FutureTheatre.AttendHoloAdventureWithGroup.getFriendsForPossibleGroup': ['a', '', "live liked Sims the actor knows who can pay for the ticket"],
  'GameStates.GetNumHouseholdMembersSimsAndPetsNotInWorldCountingPregnant': ['a', '', "by-id: same count split into Sims and pets"],
  'GameStates.ImportTravellingHousehold': ['s', '', "travel arrival and return: imports the traveling household"],
  'GameStates.NumHouseholdMembersNotInWorldCountingPregnant': ['a', '', "by-id: counts early-leaving travelers plus household members left at home"],
  'GameStates.PostLoadEditTownFixup': ['s', '', "edit-town load: flags mini records of world Sims and graves as present"],
  'GameplayMovingModel.Apply': ['u', '', "move dialog apply: mini record of each moved Sim flagged, by id"],
  'GameplayMovingModel.BuildForeignHousehold': ['u', '', "move dialog: gathers a foreign Sim's household members by id"],
  'GameplayMovingModel.BuildTravelHousehold': ['u', '', "move dialog: gathers missing members of a travel household by id"],
  'GameplayMovingModel.UpdateHouseholdMemberInMiniSimDescription': ['u', '', "move dialog: refreshes member lists in one household's mini records"],
  'Genealogy.ValidateGenealogy': ['a', '', "by-id self check of one family tree node; no effect"],
  'GenerateOffspring.FindPartner': ['a', '', "partner from the parent's own relationships, else from the caller's dying list"],
  'GenieLamp.AdjustRemainingWishes': ['a', '', "last wish used: removes the genie's own relationships"],
  'HoloComputer.LookUpSim.Definition.Test': ['a', '', "interaction test: actor knows someone to look up"],
  'Household.AllNonGhostSimsLivingInWorld': ['x', '', "wrapper: non-ghost Sims of households with a home lot"],
  'Household.AllSimsLivingInWorld': ['x', '', "wrapper: all Sims of households with a home lot"],
  'Household.AllTownieSimDescriptions': ['x', '', "wrapper: all Sims of homeless households"],
  'Household.EveryHumanSimDescription': ['x', '', "wrapper: all humans of all households except returning travelers"],
  'Household.EveryPetSimDescription': ['x', '', "wrapper: all pets of all households except returning travelers"],
  'Household.EverySimDescription': ['x', '', "wrapper: all Sims of all households except returning travelers"],
  'Household.GetHouseholdsLivingInWorld': ['x', '', "wrapper: non-special households with a home lot, active one included"],
  'Household.GetNumberOfSimsAndPets': ['a', '', "by-id: Sim and pet count of a visiting household from a mini record"],
  'Household.GetTownieHouseholds': ['x', '', "wrapper: homeless non-special households"],
  'Household.NumActorMembersCountingPregnancy': ['a', '', "by-id: size of a visiting household from its first member's mini record"],
  'Household.Shutdown': ['s', '', "world shutdown: destroys every household and clears the list"],
  'Household.Startup': ['s', '', "world start: makes or drops special households, rebuilds a broken service one"],
  'HudModel.CurrentRelationships': ['u', '', "relationship panel of the selected Sim, own relationships only"],
  'HudModel.GetKnownInfo': ['u', '', "known-info panel for one Sim the selected Sim knows"],
  'HudModel.GetKnownInfoAboutSelf': ['u', '', "info panel of one Sim; own mini record by id"],
  'HudModel.GetKnownInfoList': ['u', '', "known-info panel rows; foreign Sim and its partner by id"],
  'HudModel.GetLTRRelationshipString': ['u', '', "relationship label for one pair of Sims"],
  'InWorldState.Startup': ['s', '', "world start: runs the travel import and its fixups"],
  'InfluenceSkillSocialite.SocialiteFriendCount': ['a', '', "counts the owner's friends in the same social group"],
  'InformationLearnedAboutSim.PartnerKnown': ['a', '', "by-id: partner of one foreign Sim for a notice"],
  'Job.RemoveStoryLineProgressionProtection': ['a', '', "by-id: unprotects the Sims this job had protected"],
  'Jumping.SecondaryTabs': ['a', '', "by-id: riders listed in the skill's own journal"],
  'LawEnforcement.BuildCaseTone.OnTimePassed': ['a', '', "failed work task lowers liking with police coworkers the owner knows"],
  'LifeEventManager.TestEvents.GetKnownOutOfWorldMiniSimDescription': ['u', '', "debug interaction: first out-of-world Sim the target knows"],
  'LongTermRelationship.FindAndRemoveBFF': ['a', '', "drops the actor's previous best-friend-forever flag"],
  'LoveLetter.UpdateLTRAndRomanceVisibilityIfNeeded': ['a', '', "by-id: sender and recipient of one letter"],
  'MagicMirror.Conspire.HasEnemies': ['a', '', "does the actor have an enemy"],
  'MagicMirror.Gossip.Run': ['b', 'relationship-to-actor;live-object', "gossip target: top-charisma live Sim on any lot, else random Sim the actor knows"],
  'MiniRelationship.CleanSlate': ['a', '', "by-id: resets both sides of one mini relationship"],
  'MiniRelationship.GetDebugTextForRomanceVisibility': ['u', '', "debug text for one mini relationship"],
  'MiniRelationship.GetKnownInfo': ['a', '', "by-id: partner name for the known-info list of one relationship"],
  'MiniRelationship.SetRomanceToCheating': ['a', '', "by-id: marks one mini relationship pair as cheating"],
  'MiniRelationship.UpdateLTR': ['a', '', "by-id: the other Sim of one mini relationship, to refresh its state"],
  'MiniSimDescription.GenerateCrossWorldThumbnail': ['u', '', "travel thumbnail for one Sim, mini record by id"],
  'MiniSimDescription.GetChildrenNeedFixUp': ['x', '', "wrapper: mini Sims of this world with a recorded mother id (travel births)"],
  'MiniSimDescription.GetKnownInfoOfSelf': ['a', '', "by-id: own partner's name for the info list"],
  'MiniSimDescription.GetVacationWorldSimDescriptions': ['x', '', "wrapper: mini Sims whose home is a vacation or university world"],
  'MiniSimDescription.IsMarried': ['a', '', "by-id: own partner's mini record"],
  'MiniSimDescription.PostVacationWorldFixUp': ['s', '', "new vacation world: unpacks its living mini Sims into new households"],
  'MiniSimDescription.SetMemberFields': ['a', '', "fills one Sim's mini record, own relationships included"],
  'MiniSimDescription.UpdateInWorldRelationships': ['a', '', "by-id: syncs one Sim's mini relationships to Sims present in world"],
  'Notifications.HasSignificantRelationship': ['a', '', "by-id: given household members checked against one Sim"],
  'NpcMasqueradeBallParty.GetCandidateHosts': ['b', 'species;relationship-to-actor', "forwards to the shared party host pool (known Sims or all humans)"],
  'NpcParty.ChooseHostAndGuests': ['b', 'celebrity;relationship-to-actor', "random host from the caller's pool; NPC guests plus one active-household guest"],
  'NpcParty.GetCandidateNpcGuests': ['x', '', "wrapper: Sims the host knows that pass the NPC guest test"],
  'NpcTailgatingParty.GetCandidateHosts': ['b', 'species;relationship-to-actor', "forwards to the shared party host pool (known Sims or all humans)"],
  'NpcVictoryParty.GetCandidateHosts': ['b', 'species;relationship-to-actor', "forwards to the shared party host pool (known Sims or all humans)"],
  'OccultImaginaryFriend.GetValidPartnersForCreatingOffspring': ['a', '', "live romantic partners of the actor"],
  'OccultMermaid.SignalMermaid.SelfDefinition.GetKnownMerms': ['a', '', "homeless grown mermaids the actor knows"],
  'OccultUnicorn.UnicornReturnToWild.ExecuteReturnToWild': ['a', '', "released unicorn: removes its own relationships"],
  'OpportunityManager.CancelAllOpportunities': ['a', '', "by-id: unprotects source and target Sims of the actor's opportunities"],
  'OpportunityManager.TravelFixup': ['s', '', "travel: rebuilds one Sim's opportunities, source and target by id"],
  'ParentsLeavingTownSituation.ParentsAreAway.TryFindTeenFriend': ['a', '', "first live teen friend of the household's own teens"],
  'Party.ChooseGuests': ['a', '', "weighted guests from Sims the host knows plus active household; no caller found"],
  'PerformanceCareer.GetSteadyGigProprietors': ['a', '', "by-id: proprietors of the career's own steady gigs, unpacked if out of world"],
  'PetPregnancy.CreateNewborns': ['a', '', "by-id: the litter's father, unpacked for the birth if out of world"],
  'Phone.Call.GetAllValidForeignCallees': ['a', '', "picker of foreign Sims from the actor's own mini relationships"],
  'Phone.CallChat.DoChat': ['a', '', "phone chat with one given Sim; both mini records by id"],
  'Phone.SendTextBase.BumpLTR': ['a', '', "text to one given Sim; both mini records by id"],
  'PlayDateManager.OnDailyPlayDateCheckAlarm': ['a', '', "random play date among parents the active household's children and parents know"],
  'Pregnancy.CanGetPreggers': ['a', '', "by-id: a tourist's own mini record gives the household size"],
  'Pregnancy.CreateBabyBeforePacking': ['a', '', "by-id: mini records of the mother's household updated after a travel birth"],
  'Pregnancy.CreateNewborns': ['a', '', "by-id: the baby's father, unpacked for the birth if out of world"],
  'Pregnancy.CreateNewbornsBeforePacking': ['a', '', "by-id: the baby's father for a birth forced by travel"],
  'PromSituation.HasAnyRomanticRelationship': ['a', '', "does one Sim have any romance"],
  'Racing.SecondaryTabs': ['a', '', "by-id: riders listed in the skill's own journal"],
  'RealEstateManager.FixupRealEstate': ['s', '', "one-time fixup: deeds become properties, households flagged as fixed"],
  'Relationship.ClearAllRelationShipActionMemory': ['a', '', "clears action memory on one Sim's relationships"],
  'Relationship.GetAllInAndOutOfWorld': ['a', '', "one Sim's relationships plus mini ones to Sims out of world"],
  'Relationship.GetBFFForPet': ['a', '', "one pet's live human best friend forever"],
  'Relationship.GetHighestRelationshipSimForPet': ['a', '', "one pet's best-liked live human; random among ties"],
  'Relationship.GetNumberOfEnemiesOf': ['a', '', "counts one Sim's enemies"],
  'Relationship.GetRelationships': ['x', '', "wrapper: one Sim's relationships as an array"],
  'Relationship.PostWorldInit': ['s', '', "world start: restores anniversary alarms on all relationships"],
  'Relationship.PostWorldShutdown': ['s', '', "world shutdown: disposes attraction controllers on all relationships"],
  'Relationship.RemoveAllPetMateFlags': ['a', '', "clears mate flags on one pet's relationships"],
  'Relationship.ValidateRelationships': ['a', '', "validity check of one Sim's relationships; no effect"],
  'RidingSkill.SecondaryTabs': ['a', '', "by-id: horses listed in the skill's own journal"],
  'RomanceVisibilityState.BreakUpFromBetrayal': ['a', '', "by-id: victim's mini record for a breakup with one given Sim"],
  'RomanceVisibilityState.TryGetAllRomances': ['a', '', "romance states of one Sim's relationships"],
  'RomanceVisibilityState.UpdateSimReputation': ['a', '', "by-id: the one partner named in a reputation notice"],
  'RomanceVisibilityState.UpdateVisibilityPoints': ['a', '', "by-id: one Sim's mini record for a romance with a Sim out of world"],
  'ServoBotPedestal.RouteServoBotToBeSold.DisposeActor': ['a', '', "sold bot: removes its own relationships and family links"],
  'ShowVenue.AttendShowWithGroup.getFriendsForPossibleGroup': ['a', '', "live liked Sims the actor knows who can pay for the show"],
  'Sim.AskToEndorseCoolness.Definition.BuildIntroducableList': ['x', '', "wrapper: the target's friends the actor has not met"],
  'Sim.AskToEndorseCoolness.Definition.PopulatePieMenuPicker': ['a', '', "picker of the target's friends the actor has not met"],
  'Sim.AskToEndorseCoolness.Definition.TargetHasIntroducableFriends': ['a', '', "does the target have a friend the actor has not met"],
  'Sim.OnBecameSelectable': ['a', '', "newly playable Sim: sets impressed flags over its own relationships"],
  'Sim.OnStartup': ['a', '', "Sim object start; a teen restores snub targets from own relationships"],
  'Sim.ProjectHologram.DoesSimExistToProject': ['a', '', "does the Sim know a foreign teen-or-older Sim, own mini relationships"],
  'Sim.ProjectHologram.GetSimsCanCreateProjectionOf': ['a', '', "picker of foreign Sims from the target's own mini relationships"],
  'Sim.ReminiseAbout.CreateSpeechBalloon': ['a', '', "balloon picture: random old friend or romance of the actor, by id"],
  'Sim.UpdateInformationKnownAboutRelationships': ['a', '', "one Sim learns facts about each Sim it already knows"],
  'Sim.XMLExport': ['s', '', "export of one Sim with its own relationships"],
  'SimDescription.Dispose': ['a', '', "by-id: own mini record flagged as not in world"],
  'SimDescription.Fixup': ['s', '', "load fixup of one Sim; own mini record by id"],
  'SimDescription.GetIMiniSimDescription': ['a', '', "by-id lookup, live record first, then mini"],
  'SimDescription.GetLongestRomanceSimName': ['a', '', "by-id: name of one Sim's longest romance"],
  'SimDescription.GetMiniRelationship': ['a', '', "by-id: own mini record"],
  'SimDescription.GetMiniSimDescription': ['a', '', "by-id: own mini record"],
  'SimDescription.GetMiniSimForProtection': ['a', '', "by-id: own mini record, made if missing"],
  'SimDescription.GetMyFamilialDescriptionFor': ['a', '', "by-id: own mini record for a kinship label while traveling"],
  'SimDescription.GetReputationStatistics': ['a', '', "reputation text from one Sim's own romances, partners by id"],
  'SimDescription.GetSimDescriptionsInWorld': ['x', '', "wrapper: every household Sim plus homeless dead from graves"],
  'SimDescription.HouseholdMembers': ['a', '', "by-id: own mini record when away from home world"],
  'SimDescription.ImportContent': ['s', '', "load of one Sim; own mini record by id during travel"],
  'SimDescription.Instantiate': ['a', '', "by-id: own mini record syncs relationships for a visiting Sim"],
  'SimDescription.IsMemberOfMyHousehold': ['a', '', "by-id: own mini record when away from home world"],
  'SimDescription.LotHomeId': ['a', '', "by-id: own mini record"],
  'SimDescription.NullOutPregnancy': ['a', '', "clears the pregnancy-known flag on one Sim's relationships"],
  'SimDescription.NumNonFamilyFriends': ['a', '', "counts one Sim's unrelated friends, in and out of world"],
  'SimDescription.NumNonFamilyRelationships': ['a', '', "counts one Sim's unrelated acquaintances, in and out of world"],
  'SimDescription.OnHouseholdChanged': ['a', '', "by-id: own mini record gets the new home"],
  'SimDescription.OnWorldLoadFinished': ['s', '', "load: disposes loaded Sims left without a household"],
  'SimDescription.PackUpToMiniSimDescription': ['a', '', "by-id: packs this Sim into its own mini record"],
  'SimDescription.PostLoadFixUp': ['s', '', "load fixup of every Sim, then drops relationships of invalid Sims"],
  'SimDescription.PostWorldLoadCleanUpPets': ['s', '', "load without the pets pack: disposes every pet"],
  'SimDescription.PostWorldLoadCleanUpSupernatural': ['s', '', "load without the supernatural pack: strips occult from every Sim"],
  'SimSnapshot.SimSnapshot': ['a', '', "snapshot of one Sim with its own relationships"],
  'SleepingBagUtil.Startup': ['s', '', "world start: drops sleeping bag owners that no longer resolve by id"],
  'SnubManager.OnDailyAlarm': ['a', '', "active household teens: least-liked live teen they know starts a snub"],
  'SnubManager.OnSimAgeTransition': ['a', '', "owner's age-up resets snub timers on own relationships"],
  'SocialCallback.AskToBreakUpWithName': ['a', '', "by-id: the target's partner for a menu label"],
  'SocialCallback.BeAskedToBreakUpWithName': ['a', '', "by-id: the target's partner for a menu label"],
  'SocialCallback.BreakUpCleanUp': ['a', '', "by-id: clears the partner in one Sim's own mini record"],
  'SocialCallback.BreakUpRequestSucceded': ['a', '', "by-id: actor, target and target's partner mini records"],
  'SocialComponent.FindAllFriendsNotInList': ['x', '', "wrapper: one Sim's liked Sims that are not in a given list"],
  'SocialComponent.FindFriendNotInList': ['a', '', "random liked Sim of one given Sim that is not in a given list"],
  'SocialComponent.Relationships': ['a', '', "one Sim's relationships"],
  'SocialTest.CanGetMarried': ['a', '', "by-id: married state in the actor's and target's mini records"],
  'SocialTest.TargetHasBFF': ['a', '', "does the target have a best friend forever"],
  'SocialTest.TestAskIfVampire': ['a', '', "social test: actor's household or close friends include a vampire"],
  'SocialTest.TestAskToBreakUpWith': ['a', '', "by-id: the target's partner from its mini record"],
  'SocialTest.TestCanCancelWedding': ['a', '', "by-id: married state in the actor's and target's mini records"],
  'SocialTest.TestProposeGoingSteady': ['a', '', "by-id: partner state in the actor's and target's mini records"],
  'SpellBook.CastSpell.Definition.PopulatePieMenuPicker': ['a', '', "picker of live Sims the actor knows"],
  'SpellBook.CastSpell.Definition.Test': ['a', '', "summon spell needs the actor to know someone"],
  'StasisChamber.WormholeSim.Definition.GetEligibleSims': ['a', '', "Sims on the actor's lot, plus Sims the actor knows there"],
  'StoryAction.SelectRandomSimDescriptionWithRelationship': ['a', '', "random Sim one given Sim knows; active and special households excluded"],
  'Terrain.AddLastMiniSimDescription.Run': ['u', '', "debug terrain interaction: unpacks the newest mini Sim as a tourist"],
  'ThumbnailHelper.PrepareHouseholdForThumbnail': ['u', '', "thumbnail: finds one household by id"],
  'TimePortal.ResetTimeContinuum.ResetTheFuture': ['a', '', "actor household drops its mini relationships to future-world Sims"],
  'TraitFunctions.MeanTraitMoodPenaltyForEnemies': ['a', '', "counts one Sim's enemies"],
  'Urnstone.FinalizeSimDeath': ['a', '', "death of one Sim; own mini record refreshed by id"],
  'Urnstone.FinalizeSimDeathRelationships': ['a', '', "death of one Sim: grief buffs and partner cleanup over own relationships"],
  'Urnstone.RemoveMourningRelatedBuffs': ['a', '', "removes grief buffs from Sims the dead Sim knew"],
  'Urnstone.UpdateInstantiatedField': ['a', '', "by-id: the grave's own dead Sim flagged as present"],
};

// ---------------------------------------------------------------------------------------------------------------
const cell = (x: string | number) => /[",\n]/.test(String(x)) ? `"${String(x).replace(/"/g, '""')}"` : String(x);
const HEADER = 'root_or_wrapper,kind,assembly,file,line,class,method,class_ab_c,decidedBy,pool,draws,callback_kind,facet_hint,note';
const DOC: Record<string, string> = {   // docs/045 §3.2 sites / methods
  'Household.sHouseholdList': '91 / 72', 'Relationship.sAllRelationships': '28 / 16', 'MiniSimDescription.sMiniSims': '26 / 14',
  'Household.Every*SimDescription': '32 / 26', 'Household.AllSimsLivingInWorld': '16 / 14', 'Household.AllTownieSimDescriptions': '12 / 8',
  'Household.GetTownieHouseholds': '10 / 9', 'Household.GetHouseholdsLivingInWorld': '7 / 7', 'SimDescription.GetSimDescriptionsInWorld': '3 / 3',
  'Relationship.GetRelationships': '77 matches', 'MiniSimDescription.Find': '154 matches', 'SimDescription.Find': '633 sites',
};

function main(): void {
  const fail = selfTestRegexes();
  if (fail) { console.error(`regex self-test: ${fail} FAIL`); process.exit(2); }
  const args = process.argv.slice(2);
  const opt = (n: string) => { const i = args.indexOf(n); return i >= 0 ? args[i + 1] : undefined; };
  const s3m = resolve(process.env.S3M_ROOT ?? join(ROOT, '..', 'sims-3-modernization'));
  const dec = resolve(opt('--decompiled') ?? join(s3m, 'game-copy', 'decompiled'));
  const out = resolve(opt('--out') ?? join(ROOT, 'docs', 'data', 'mh1-enumerators.csv'));
  const check = args.includes('--check'), reviewOut = opt('--review');
  if (!existsSync(dec)) { console.error(`decompile not found: ${dec} (set S3M_ROOT or --decompiled)`); process.exit(2); }

  const srcs: Src[] = [];
  for (const a of ASSEMBLIES) {
    const d = join(dec, a);
    if (!existsSync(d)) { console.error(`missing assembly dir: ${d}`); process.exit(2); }
    for (const f of walk(d)) {
      const text = readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
      const rel = relative(dec, f).split(sep).join('/');
      srcs.push({ assembly: a, file: rel, base: rel.split('/').pop()!, text, lines: text.split('\n') });
    }
  }

  const targets = [...TARGETS];
  const sites: Site[] = targets.flatMap(t => scanTarget(t, srcs));
  for (let round = 0; round < 5; round++) {                       // wrappers of wrappers, to a fixpoint
    const more = discoverWrappers(sites).filter(t => !targets.some(x => x.name === t.name));
    if (!more.length) break;
    targets.push(...more);
    sites.push(...more.flatMap(t => scanTarget(t, srcs)));
  }
  const wrapperNames = new Set(targets.filter(t => t.kind === 'wrapper').map(t => `${t.owner}.${t.member}`));
  const countSites = scanTarget(COUNT_ONLY, srcs);

  const methods = new Map<string, Site[]>();
  for (const s of sites) { const k = mkey(s); if (!methods.has(k)) methods.set(k, []); methods.get(k)!.push(s); }
  const cd = callerDraws(methods, srcs);
  type Dec = { klass: Cls; by: string; h: Heur; facet: string; note: string };
  const decided = new Map<string, Dec>();
  for (const [k, ss] of methods) {
    const h = heuristic(ss, cd, wrapperNames), r = REVIEW[k];
    const klass = r ? r[0] : h.cls;
    decided.set(k, { klass, by: r ? 'read' : 'heuristic', h, facet: r?.[1] || (klass === 'b' ? h.facets : ''), note: r?.[2] ?? h.note });
  }
  sites.sort((x, y) => targets.indexOf(x.target) - targets.indexOf(y.target) || x.src.file.localeCompare(y.src.file) || x.line - y.line);
  const countMethods = new Set(countSites.map(mkey)).size;
  const csv = [HEADER,
    ...sites.map(s => { const d = decided.get(mkey(s))!; return [s.target.name, s.target.kind, s.src.assembly, s.src.file, s.line, s.cls, s.method, d.klass, d.by,
      d.h.pool, d.h.draws, d.h.callback, d.facet, d.note].map(cell).join(','); }),
    [COUNT_ONLY.name, 'count', '', '', '', 'SimDescription', 'Find', '', '', 'by-id', '', '', '',
      `count row only: ${countSites.length} sites / ${countMethods} methods; by-id hook of s3 docs/359`].map(cell).join(','),
  ].join('\n') + '\n';

  // Summary.
  console.log('root/wrapper: sites / methods here (docs/045 §3.2)');
  for (const t of targets) {
    const ss = sites.filter(s => s.target === t);
    const ev = t.member.startsWith('Every') ? DOC['Household.Every*SimDescription'] : DOC[t.name];
    console.log(`  ${t.name} [${t.kind}]: ${ss.length} / ${new Set(ss.map(mkey)).size}${ev ? ` (doc ${ev})` : ' (not in doc)'}${t.found ? ` -- found: ${t.found}` : ''}`);
  }
  const every = sites.filter(s => /^Every\w*SimDescription$/.test(s.target.member));
  console.log(`  Household.Every*SimDescription together: ${every.length} / ${new Set(every.map(mkey)).size} (doc ${DOC['Household.Every*SimDescription']})`);
  console.log(`  ${COUNT_ONLY.name} [count]: ${countSites.length} / ${countMethods} (doc ${DOC[COUNT_ONLY.name]})`);
  const byClass: Record<string, number> = {};
  for (const d of decided.values()) byClass[d.klass] = (byClass[d.klass] ?? 0) + 1;
  console.log(`methods: ${decided.size}; per class: ${Object.entries(byClass).sort().map(([k, v]) => `${k} ${v}`).join(', ')}; decided by read: ${[...decided.values()].filter(d => d.by === 'read').length}`);
  console.log('class b methods (facet hint):');
  for (const [k, d] of [...decided].filter(([, d]) => d.klass === 'b').sort()) console.log(`  ${k} (${d.facet})`);
  const unused = Object.keys(REVIEW).filter(k => !methods.has(k));
  if (unused.length) console.log(`REVIEW keys with no site (stale): ${unused.join(', ')}`);
  const open = [...decided].filter(([, d]) => d.klass === '?').map(([k]) => k);
  if (open.length) console.log(`no class yet (${open.length}): ${open.join(', ')}`);

  if (reviewOut) {   // local digest for the manual pass: heuristic-decided methods with their lines (never commit it)
    const dig: string[] = [];
    for (const [k, ss] of methods) {
      const d = decided.get(k)!;
      if (d.by === 'read') continue;
      const s = ss[0];
      dig.push(`### ${k} [${d.klass}] ${s.src.file}:${s.start + 1}-${s.end + 1} draws=${d.h.draws} cb=${d.h.callback} pool=${d.h.pool} facets=${d.h.facets} reads=${ss.map(x => x.target.member + '@' + x.line).join(' ')}`);
      dig.push(...s.src.lines.slice(s.start, Math.min(s.end + 1, s.start + 200)).map((l, i) => `${s.start + 1 + i}: ${l.replace(/^\t+/, m => ' '.repeat(m.length))}`));
    }
    writeFileSync(reviewOut, dig.join('\n'));
  }

  if (check) {
    const old = existsSync(out) ? readFileSync(out, 'utf8').replace(/\r\n/g, '\n') : '';
    const bad = [old !== csv ? `CSV differs from ${relative(ROOT, out)}` : '', open.length ? `${open.length} methods without class` : ''].filter(Boolean);
    if (bad.length) { console.error(`check FAIL: ${bad.join('; ')}`); process.exit(1); }
    console.log('check PASS');
    return;
  }
  mkdirSync(dirname(out), { recursive: true });
  writeFileSync(out, csv);
  console.log(`${sites.length + 1} rows -> ${relative(ROOT, out).split(sep).join('/')}`);
}

if (import.meta.main) main();
