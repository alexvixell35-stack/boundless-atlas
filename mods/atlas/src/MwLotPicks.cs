// MW-10 H1, first piece (docs/049 §3.5, LotManager picks): LotManager.GetNearestLot(Vector3, List<Lot>, bool) and
// GetFarthestLot(Lot, Sim, bool), the bodies every shorter overload calls, take only lots in the reference's slot.
// Farthest lot has 22 callers (abduction, travel, boarding school, police drive-off) and in a multi-window world picks a
// lot of another slot almost every time; nearest lot (12 callers) does when its own slot has none closer in EA space.
// [MultiWindow] SameSlot=1 (default 0) installs both swaps at app startup (PagedLots: World.OnStartupApp), after every
// script-load swap: s3 ts3fixes swaps both methods from its Instantiator constructor (nearestlotlazy, default on, never
// calls EA's body; farthestsorted), and FreezeSwap's last swap is the outer body. Atlas outer filters in every state and
// calls ts3fixes' body as its "Orig"; ts3fixes outer would bypass the filter. They pick as EA does, by calling that body,
// while MultiWindowSlots has no table, fewer than two slots, or no masked slide has moved content (MwSameSlotCore rules),
// so a one-window town is unchanged. Otherwise the same loop as EA's runs over the lots for which
// MwSameSlotCore.InSameSlot(reference, lot centre) holds (a lot belongs to the slot of its centre, as the pager says).
// shortcut: with no candidate in the reference's slot EA's own pick is returned (another slot, as today); give these
// callers the Atlas distance of docs/046 LR-4 once the long-route graph is in game.
// GetNearestLot(Vector3, out Vector3, bool, bool, TerrainType, sbyte[]) (a position on the lot) has its own loop and is
// swapped too; every other overload calls one of the two hooked bodies.
// H2 first piece, same switch and rules: Service.FindLotForServiceNPCToDisappearInto (4 callers, a service NPC's random
// residential lot to walk to and vanish) draws from the lots in the slot of the lot it leaves. The world-quit counts
// (lotPicks, lotPicksNone) add up all the hooks.
// H6 first piece, same switch and rules: Career.FindClosestCareerLocation(SimDescription, OccupationNames) (25 callers,
// the place a Sim's job or school is at) takes the nearest location in the home lot's slot. NPCAnimal.GetRandomLotToVisit
// (raccoons, deer) keeps the inner pick when it is in the animal's slot, else draws again over the slot (MwAnimalVisitHook);
// WildHorses.FindGoodLot draws the inner body again until the lot is in the horse's slot. SimArrestSituation's
// CreateCopAndRoute.Init (private nested) draws the police station the arrested Sim is taken to: after the inner body, a
// station outside the arrest place's slot is drawn again over that slot's stations (MwArrestHook).
// GrimReaperSituation.AddGraveToRandomMausoleum puts a non-household Sim's grave into a mausoleum of the slot it died in;
// the daily NPC protest (ImprovedProtestSituation.ScheduleTodaysprotest) gets an organizer from its lot's slot (MwProtestHook).
// H5: the day's location opportunities (OpportunityManager.GetLotTarget) land in the active household's home slot; an
// active career's job house lots (Occupation.TryGetCandidateResidentialLots) keep to the owner's home slot (MwJobLotsHook);
// scavenger items (ScavengerOpportunity.OnAdded) land near community lots of the Sim's home slot (MwScavengerHook).
// H3: footpath and sidewalk road-search points (World.FindPlaceOnRoadOffScreen) keep to the search centre's slot (MwRoadHook).
// H2: a spawn with no lot (Service.GetPositionInRandomLot(null)) draws its lot from the active home's slot (MwRandomLotHook).
// H2: a service job prefers pool Sims whose virtual home is in the job lot's slot (MwServiceSimHook).
// G-578 Q6: the teen hangout is drawn in the active home's slot (MwHangoutHook).
// G-578 Q4': the subway's travel menus list the stations of the actor's slot (MwSubwayHook).
// G-578 Q4': a teleport gone wrong lands in the actor's slot (MwTeleportHook).
// G-578 Q4': the Routine Machine's random community lot keeps to the actor's slot (MwRoutineHook).
// G-578 Q4' (Store): the random wormhole, the hot-spring exit, the dragon's summons and the autonomous balloon flight
// keep to the slot (MwWormholeHook, MwHotSpringHook, MwDragonPickHook, MwBalloonHook); the spell summons draw over it (MwSpellSummonHook).
// G-578 Q5: the ghost cap counts the ghosts of the urn's slot (MwGhostCapHook); the dragon haunting's, of the asking
// Sim's slot (MwDragonGhostHook).
// G-578 Q5: the marine life cap counts the marine life of the spawner's slot (MwMarineCapHook).
// G-578 Q1: each slot draws the day's hot spots and dead zones as a vanilla town would (MwHotSpotHook).
// MW-10 line of sight: no object is seen from another slot (MwCanSeeHook).
// MW-10: an interaction step's drawn targets (OpportunityManager.FindValidTargets) keep to the actor's home slot (MwOppTargetsHook).
// Household rule: none needed (docs/049 §3.5): with one window the lists and the result are EA's for everyone.
using System;
using System.Collections.Generic;
using System.Reflection;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Careers;
using Sims3.Gameplay.Interfaces;
using Sims3.Gameplay.PetSystems;
using Sims3.Gameplay.Routing;
using Sims3.Gameplay.Roles;
using Sims3.Gameplay.Services;
using Sims3.Gameplay.Situations;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;

namespace Atlas
{
    public static class MwLotPicks
    {
        static bool sBooted;
        internal static string sState = "not booted";
        internal static int sPicks, sNone;   // picks made with the slot filter; of them, no lot in the slot (EA's pick kept)
        internal static MethodInfo sScoreLot;   // NPCAnimal.ScoreLot(Lot), protected virtual

        public static void Boot()
        {
            if (sBooted) return;
            if (!AtlasNative.Decided("mwpicks", AtlasNative.kMultiWindow, BootLate)) return;   // not known yet (docs/031 §16.2): retried
            if (!AtlasNative.Has(AtlasNative.kMultiWindow)) { sBooted = true; return; }       // never call a missing internal call
            int on;
            try { on = MultiWindowNative.Switch("SameSlot"); } catch (Exception) { return; }
            sBooted = true;
            if (on != 1) { sState = "off"; return; }
            string a = FreezeSwap.Patch(typeof(LotManager), "GetNearestLot", new Type[] { typeof(Vector3), typeof(List<Lot>), typeof(bool) },
                                        typeof(MwLotPicksHook), "NearestHook", "NearestOrig");
            string b = FreezeSwap.Patch(typeof(LotManager), "GetFarthestLot", new Type[] { typeof(Lot), typeof(Sim), typeof(bool) },
                                        typeof(MwLotPicksHook), "FarthestHook", "FarthestOrig");
            string d = FreezeSwap.Patch(typeof(Service), "FindLotForServiceNPCToDisappearInto", new Type[] { typeof(Lot) },
                                        typeof(MwLotPicksHook), "DisappearHook", "DisappearOrig");
            string e = FreezeSwap.Patch(typeof(LotManager), "GetNearestLot", new Type[] { typeof(Vector3), typeof(Vector3).MakeByRefType(), typeof(bool),
                                        typeof(bool), typeof(TerrainType), typeof(sbyte[]) }, typeof(MwLotPicksHook), "NearestPosHook", "NearestPosOrig");
            string f = FreezeSwap.Patch(typeof(Career), "FindClosestCareerLocation", new Type[] { typeof(SimDescription), typeof(OccupationNames) },
                                        typeof(MwLotPicksHook), "CareerHook", "CareerOrig");
            sScoreLot = typeof(NPCAnimal).GetMethod("ScoreLot", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null,
                                                    new Type[] { typeof(Lot) }, null);
            string g = sScoreLot == null ? "no ScoreLot(Lot)"
                : FreezeSwap.Patch(typeof(NPCAnimal), "GetRandomLotToVisit", Type.EmptyTypes, typeof(MwAnimalVisitHook), "VisitHook", "VisitOrig");
            Type cop = typeof(SimArrestSituation).GetNestedType("CreateCopAndRoute", BindingFlags.NonPublic);
            string h = cop == null ? "no CreateCopAndRoute"
                : FreezeSwap.Patch(cop, "Init", new Type[] { typeof(SimArrestSituation) }, typeof(MwArrestHook), "InitHook", "InitOrig");
            sState = "nearest " + In(a) + ", nearest with a position " + In(e) + ", farthest " + In(b) + ", service leaving " + In(d)
                + ", career place " + In(f) + ", animal visit " + In(g)
                + ", horse lot " + In(FreezeSwap.Patch(typeof(WildHorses), "FindGoodLot", new Type[] { typeof(SimDescription) },
                                                       typeof(MwLotPicksHook), "HorseHook", "HorseOrig"))
                + ", arrest station " + In(h)
                + ", grave mausoleum " + In(FreezeSwap.Patch(typeof(GrimReaperSituation), "AddGraveToRandomMausoleum",
                                                             new Type[] { typeof(Sims3.Gameplay.Objects.Urnstone) }, typeof(MwLotPicksHook), "GraveHook", "GraveOrig"))
                + ", protest organizer " + In(Protest())
                + ", location opportunity " + In(FreezeSwap.Patch(typeof(Sims3.Gameplay.Opportunities.OpportunityManager), "GetLotTarget",
                                                   new Type[] { typeof(Sims3.Gameplay.Opportunities.Opportunity), typeof(List<Lot>) },
                                                   typeof(MwLotPicksHook), "OppLotHook", "OppLotOrig"))
                + ", opportunity targets " + In(OppTargets())
                + ", job house lots " + In(FreezeSwap.Patch(typeof(Occupation), "TryGetCandidateResidentialLots",
                                                   new Type[] { typeof(JobId), typeof(List<Lot>).MakeByRefType() }, typeof(MwJobLotsHook), "LotsHook", "LotsOrig"))
                + ", scavenger lots " + In(Scavenger())
                + ", road search " + In(FreezeSwap.Patch(typeof(Sims3.SimIFace.World), "FindPlaceOnRoadOffScreen",
                                        new Type[] { typeof(IScriptProxy), typeof(Vector3), typeof(FindPlaceOnRoadOption), typeof(float),
                                                     typeof(Vector3[]).MakeByRefType(), typeof(Quaternion[]).MakeByRefType() },
                                        typeof(MwRoadHook), "RoadHook", "RoadOrig"))
                + ", null-lot spawn " + In(FreezeSwap.Patch(typeof(Service), "GetPositionInRandomLot", new Type[] { typeof(Lot) },
                                                            typeof(MwRandomLotHook), "PosHook", "PosOrig"))
                + ", service virtual home " + In(ServiceSim())
                + ", teen hangout " + In(FreezeSwap.Patch(typeof(LotManager), "ChooseNewTeenHangout", Type.EmptyTypes,
                                                          typeof(MwHangoutHook), "HangHook", "HangOrig"))
                + ", subway menus " + In(SubwayMenus())
                + ", teleport mishap " + In(FreezeSwap.Patch(typeof(Sims3.Gameplay.Objects.Rewards.Teleporter), "TeleportToRandomLot",
                                                             new Type[] { typeof(Sim) }, typeof(MwTeleportHook), "RandHook", "RandOrig"))
                + ", routine machine " + In(RoutineMachine())
                + ", wormhole " + In(Wormhole())
                + ", hot spring exit " + In(HotSprings())
                + ", dragon summons " + In(Dragon())
                + ", balloon flight " + In(Balloon())
                + ", spell summons " + In(SpellSummons())
                + ", dragon ghost cap " + In(DragonGhosts())
                + ", ghost cap " + In(FreezeSwap.Patch(typeof(Sims3.Gameplay.Objects.Urnstone), "GhostsInWorld", new Type[] { typeof(bool) },
                                                       typeof(MwGhostCapHook), "CountHook", "CountOrig"))
                + ", marine cap " + In(MarineCap())
                + ", hot spots " + In(HotSpots())
                + ", line of sight " + In(FreezeSwap.Patch(typeof(Sims3.SimIFace.World), "CanSeeObject", new Type[] { typeof(Vector3), typeof(ObjectGuid), typeof(bool) }, typeof(MwCanSeeHook), "SeeHook", "SeeOrig"));
            AtlasNative.Say("atlas:mw picks hooks " + sState);
        }
        public static void BootLate() { if (!sBooted) Boot(); }
        static string In(string refused) { return refused == null ? "in" : "REFUSED " + refused; }
        // the two Routine Machine draws (private sealed nested classes); each hook stands alone
        static string RoutineMachine()
        {
            Type m = typeof(Sims3.Store.Objects.RoutineMachine);
            Type c = m.GetNestedType("TeleportToCommunityLot", BindingFlags.NonPublic), p = m.GetNestedType("TeleportToPointDestination", BindingFlags.NonPublic);
            MwRoutineHook.sSuccess = p == null ? null : p.GetField("locationSuccess", BindingFlags.Instance | BindingFlags.NonPublic);
            if (c == null || MwRoutineHook.sSuccess == null || MwRoutineHook.sSuccess.FieldType != typeof(bool)) return "no Routine Machine teleports";
            Type[] a = { typeof(IGameObject).MakeByRefType(), typeof(Lot).MakeByRefType() };
            return FreezeSwap.Patch(c, "PreTeleport", a, typeof(MwRoutineHook), "CommHook", "CommOrig")
                ?? FreezeSwap.Patch(p, "PreTeleport", a, typeof(MwRoutineHook), "PointHook", "PointOrig");
        }
        static Type Nested(Type outer, string name) { return outer.GetNestedType(name, BindingFlags.Public | BindingFlags.NonPublic); }
        // the type test first: without the FindValidTargets flag it is inert
        static string OppTargets()
        {
            Type i = typeof(Sims3.Gameplay.Opportunities.Opportunity.OpportunitySharedData.InteractionCompleteEventInfo);
            return FreezeSwap.Patch(i, "IsObjectOfTypeForInteraction", new Type[] { typeof(Type), typeof(Sims3.Gameplay.Abstracts.GameObject) },
                                    typeof(MwOppTargetsHook), "TypeHook", "TypeOrig")
                ?? FreezeSwap.Patch(typeof(Sims3.Gameplay.Opportunities.OpportunityManager), "FindValidTargets",
                                    new Type[] { typeof(Sim), typeof(Sims3.Gameplay.Opportunities.Opportunity), i, typeof(int), typeof(List<IGameObject>), typeof(bool) },
                                    typeof(MwOppTargetsHook), "FindHook", "FindOrig");
        }
        // the list hook first: without the exit hook's flag it is inert, a flag without the list hook does nothing
        static string Wormhole()
        {
            Type c = typeof(Sims3.Store.Objects.StasisChamber);
            return FreezeSwap.Patch(c, "GetEligibleWormholeLots", new Type[] { typeof(bool) }, typeof(MwWormholeHook), "ListHook", "ListOrig")
                ?? FreezeSwap.Patch(c, "GetRandomWormholeExit", new Type[] { typeof(Sim), typeof(bool), typeof(Vector3).MakeByRefType(), typeof(Vector3).MakeByRefType() },
                                    typeof(MwWormholeHook), "ExitHook", "ExitOrig");
        }
        static string HotSprings()
        {
            Type e = Nested(typeof(Sims3.Store.Objects.WishingWell), "ExploreUndergroundCaves");
            return e == null ? "no WishingWell.ExploreUndergroundCaves"
                : FreezeSwap.Patch(e, "GetHotSprings", new Type[] { typeof(IGameObject) }, typeof(MwHotSpringHook), "SpringHook", "SpringOrig");
        }
        static string Dragon()
        {
            Type d = typeof(Sims3.Store.Objects.BabyDragon), f = Nested(d, "Friend"), n = Nested(d, "SomeoneNew");
            // each class declares its own private mTargetSim (Sims3StoreObjects: no shared base field)
            MwDragonPickHook.sFriendT = DragonTarget(f); MwDragonPickHook.sNewT = DragonTarget(n);
            if (MwDragonPickHook.sFriendT == null || MwDragonPickHook.sNewT == null) return "no dragon summons";
            return FreezeSwap.Patch(f, "InitialSetup", Type.EmptyTypes, typeof(MwDragonPickHook), "FriendHook", "FriendOrig")
                ?? FreezeSwap.Patch(n, "InitialSetup", Type.EmptyTypes, typeof(MwDragonPickHook), "NewHook", "NewOrig");
        }
        static FieldInfo DragonTarget(Type c)
        {
            FieldInfo fi = c == null ? null : c.GetField("mTargetSim", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly);
            return fi != null && fi.FieldType == typeof(Sim) ? fi : null;
        }
        static string DragonGhosts()
        {
            Type h = Nested(typeof(Sims3.Store.Objects.BabyDragon), "Haunting");
            return h == null ? "no BabyDragon.Haunting"
                : FreezeSwap.Patch(h, "GhostsInWorld", new Type[] { typeof(bool) }, typeof(MwDragonGhostHook), "CountHook", "CountOrig");
        }
        static string SpellSummons()
        {
            Type c = Nested(typeof(Sims3.Store.Objects.SpellBook), "CastSpell");
            return c == null ? "no SpellBook.CastSpell"
                : FreezeSwap.Patch(c, "CanSummonSim", new Type[] { typeof(SimDescription), typeof(Sims3.UI.CAS.IMiniSimDescription) },
                                   typeof(MwSpellSummonHook), "CanHook", "CanOrig");
        }
        static string Balloon()
        {
            Type b = typeof(Sims3.Store.Objects.HotairBalloon);
            MwBalloonHook.sFlyTo = Nested(b, "FlyTo");
            if (MwBalloonHook.sFlyTo == null) return "no HotairBalloon.FlyTo";
            return FreezeSwap.Patch(b, "GetValidFlyToLots", new Type[] { typeof(Sim) }, typeof(MwBalloonHook), "LotsHook", "LotsOrig");
        }
        // Create first: a Create hook without the schedule flag is inert, a flag without the Create hook does nothing
        static string Protest()
        {
            Type p = typeof(ImprovedProtestSituation);
            string c = FreezeSwap.Patch(p, "Create", new Type[] { typeof(Sim), typeof(Lot), typeof(DateAndTime), typeof(int),
                                        typeof(Sims3.SimIFace.Enums.ImprovedProtestSituationType), typeof(Sims3.SimIFace.Enums.ImprovedProtestCauses) }, typeof(MwProtestHook), "CreateHook", "CreateOrig");
            return c ?? FreezeSwap.Patch(p, "ScheduleTodaysprotest", Type.EmptyTypes, typeof(MwProtestHook), "ScheduleHook", "ScheduleOrig");
        }
        // the list hook first, as for the protest: without the OnAdded flag it is inert
        static string Scavenger()
        {
            string c = FreezeSwap.Patch(typeof(LotManager), "GetAllCommunityLots", Type.EmptyTypes, typeof(MwScavengerHook), "CommunityHook", "CommunityOrig");
            return c ?? FreezeSwap.Patch(typeof(Sims3.Gameplay.Opportunities.ScavengerOpportunity), "OnAdded", Type.EmptyTypes,
                                         typeof(MwScavengerHook), "AddedHook", "AddedOrig");
        }

        static string HotSpots()
        {
            Type m = typeof(Sims3.Gameplay.Autonomy.MetaAutonomyManager);
            Type[] args = { typeof(List<IMetaObject>), typeof(int) };
            return FreezeSwap.Patch(m, "SelectHotSpots", args, typeof(MwHotSpotHook), "HotHook", "HotOrig")
                ?? FreezeSwap.Patch(m, "SelectDeadZones", args, typeof(MwHotSpotHook), "DeadHook", "DeadOrig");
        }
        // the cap first: without the lot seam it answers EA's cap
        static string MarineCap()
        {
            Type m = typeof(Sims3.Gameplay.Objects.Spawners.MarineLifeSpawner);
            return FreezeSwap.Patch(m, "GetMarineLifeCapInWorld", new Type[] { typeof(DeviceConfig.ProcessorLevel) }, typeof(MwMarineCapHook), "CapHook", "CapOrig")
                ?? FreezeSwap.Patch(m, "IsSelectableSimOnLot", new Type[] { typeof(Lot) }, typeof(MwMarineCapHook), "OnLotHook", "OnLotOrig");
        }
        static string SubwayMenus()
        {
            Type s = typeof(Sims3.Gameplay.Objects.RabbitHoles.Subway);
            Type a = Def(s, "TravelTo"), b = Def(s, "TravelToWith");
            if (a == null || b == null) return "no TravelTo / TravelToWith definition";
            Type[] args = { typeof(Sims3.Gameplay.Autonomy.InteractionObjectPair), typeof(Sim), s,
                            typeof(List<Sims3.Gameplay.Autonomy.InteractionObjectPair>) };
            return FreezeSwap.Patch(a, "AddInteractions", args, typeof(MwSubwayHook), "AddHookA", "AddOrigA")
                ?? FreezeSwap.Patch(b, "AddInteractions", args, typeof(MwSubwayHook), "AddHookB", "AddOrigB");
        }
        static Type Def(Type owner, string name)
        {
            Type i = owner.GetNestedType(name, BindingFlags.NonPublic);
            return i != null ? i.GetNestedType("Definition", BindingFlags.NonPublic) : null;
        }

        // the two seams first: without the FindSimForAssignment flag they are inert
        static string ServiceSim()
        {
            string c = FreezeSwap.Patch(typeof(Service), "IsSimAssignedTask", new Type[] { typeof(SimDescription) }, typeof(MwServiceSimHook), "BusyHook", "BusyOrig")
                    ?? FreezeSwap.Patch(typeof(Service), "CreateNewNPCForPool", new Type[] { typeof(Lot) }, typeof(MwServiceSimHook), "NewHook", "NewOrig");
            return c ?? FreezeSwap.Patch(typeof(Service), "FindSimForAssignment", new Type[] { typeof(Lot) }, typeof(MwServiceSimHook), "FindHook", "FindOrig");
        }

        // the table when it separates slots, else null (EA's own pick)
        internal static MwSameSlotCore.Table Live()
        {
            MwSameSlotCore.Table t = MultiWindowSlots.sTable;
            return t != null && t.N >= 2 && t.Moved ? t : null;
        }
        internal static bool Same(MwSameSlotCore.Table t, float ax, float az, Lot l)
        {
            Vector3 c = l.GetCenterPosition();
            return MwSameSlotCore.InSameSlot(t, ax, az, c.x, c.z);
        }
        // the lots of `all` in the slot of `at`, counted as a pick; none: `all` itself (counted in sNone)
        internal static List<Lot> InSlot(MwSameSlotCore.Table t, Vector3 at, List<Lot> all)
        {
            sPicks++;
            List<Lot> inSlot = new List<Lot>();
            foreach (Lot l in all)
                if (l != null && Same(t, at.x, at.z, l)) inSlot.Add(l);
            if (inSlot.Count > 0) return inSlot;
            sNone++;
            return all;
        }

        // TEST ONLY (harness reflect_call, docs/handoff/mw2-mask-1204.md §58): the H1 and H2 picks through EA's own entry
        // points under a stand-in table, inside this call only. The table has two slots, split at the median lot centre (x),
        // as if a masked slide had moved content. For up to kProbeLots lots, each with another lot in its half:
        // GetFarthestLot(lot) must be the farthest lot of its half, GetNearestLot(its centre) and
        // Service.FindLotForServiceNPCToDisappearInto(lot) a lot of its half (the latter may fall back to EA's draw when
        // the half has no eligible lot: lotPicksNone). EA's bodies (the Orig stubs) are asked too, to show the leak.
        // The real table is put back before the call returns. No game state changes.
        const int kProbeLots = 16;
        public static Dictionary<string, object> PickProbe()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            List<Lot> lots = new List<Lot>();
            foreach (Lot l in LotManager.AllLotsWithoutCommonExceptions) if (!l.IsWorldLot) lots.Add(l);
            bool hooks = sState.StartsWith("nearest in, nearest with a position in, farthest in, service leaving in");
            r["hooks"] = hooks; r["lots"] = lots.Count; r["ok"] = false;
            if (!hooks || lots.Count < 4)
            {
                AtlasNative.Say("atlas:mw pickprobe skipped: " + (hooks ? "fewer than 4 lots" : "hooks " + sState));
                return r;
            }
            float[] xs = new float[lots.Count];
            for (int i = 0; i < xs.Length; i++) xs[i] = lots[i].GetCenterPosition().x;
            Array.Sort(xs);
            float split = xs[xs.Length / 2];
            MwSameSlotCore.Entry[] e = {
                new MwSameSlotCore.Entry { Id = 1, X0 = -1e7f, Z0 = -1e7f, X1 = split, Z1 = 1e7f },
                new MwSameSlotCore.Entry { Id = 2, X0 = split, Z0 = -1e7f, X1 = 1e7f, Z1 = 1e7f } };
            int p0 = sPicks, n0 = sNone, asked = 0, far = 0, farBest = 0, farEa = 0, near = 0, nearEa = 0, gone = 0, goneAsked = 0, goneEa = 0;
            MwSameSlotCore.Table saved = MultiWindowSlots.sTable;
            MultiWindowSlots.sTable = new MwSameSlotCore.Table(e, 2, true);
            try
            {
                MwSameSlotCore.Table t = Live();
                int stride = Math.Max(1, lots.Count / kProbeLots);
                for (int i = 0; i < lots.Count && asked < kProbeLots; i += stride)
                {
                    Lot a = lots[i];
                    Vector3 c = a.GetCenterPosition();
                    float best = -1f;
                    foreach (Lot b in lots)
                        if (b != a && Same(t, c.x, c.z, b)) best = Math.Max(best, (a.Position - b.Position).LengthSqr());
                    if (best < 0f) continue;   // alone in its half: the hooks give EA's pick (lotPicksNone)
                    asked++;
                    Lot f = LotManager.GetFarthestLot(a);
                    if (f != null && Same(t, c.x, c.z, f)) { far++; if ((a.Position - f.Position).LengthSqr() == best) farBest++; }
                    Lot fe = MwLotPicksHook.FarthestOrig(a, null, false);
                    if (fe != null && Same(t, c.x, c.z, fe)) farEa++;
                    Lot n = LotManager.GetNearestLot(c);
                    if (n != null && Same(t, c.x, c.z, n)) near++;
                    Lot ne = MwLotPicksHook.NearestOrig(c, null, false);
                    if (ne != null && Same(t, c.x, c.z, ne)) nearEa++;
                    Lot g = Service.FindLotForServiceNPCToDisappearInto(a);
                    if (g == null) continue;
                    goneAsked++;
                    if (Same(t, c.x, c.z, g)) gone++;
                    Lot ge = MwLotPicksHook.DisappearOrig(a);
                    if (ge != null && Same(t, c.x, c.z, ge)) goneEa++;
                }
            }
            finally { MultiWindowSlots.sTable = saved; }
            int none = sNone - n0;
            bool ok = asked > 0 && far == asked && farBest == asked && near == asked && gone + none >= goneAsked;
            r["asked"] = asked; r["farthest"] = far; r["farthestBest"] = farBest; r["farthestEa"] = farEa;
            r["nearest"] = near; r["nearestEa"] = nearEa; r["leaving"] = gone; r["leavingAsked"] = goneAsked; r["leavingEa"] = goneEa;
            r["picks"] = sPicks - p0; r["none"] = none; r["ok"] = ok;
            AtlasNative.Say("atlas:mw pickprobe split x=" + split.ToString("0") + ", lots " + lots.Count + ", asked " + asked + ": farthest "
                + far + "/" + asked + " in the half, " + farBest + " the half's farthest (EA's body " + farEa + "), nearest " + near + "/" + asked
                + " (EA's body " + nearEa + "), service leaving " + gone + "/" + goneAsked + " (EA's body " + goneEa + "), picks +" + (sPicks - p0)
                + ", none +" + none + "; ok " + ok);
            return r;
        }
    }

    public static class MwLotPicksHook
    {
        // EA's answer over the slot's lots: the nearest that passes, first in EA's order on a tie. The street-parking test
        // (up to ten ArePointsConnectedByLand calls a lot, s3 docs/677) runs from the nearest out, as s3's nearestlotlazy does
        public static Lot NearestHook(Vector3 point, List<Lot> ignoreList, bool requireStreetParking)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null) return NearestOrig(point, ignoreList, requireStreetParking);
            MwLotPicks.sPicks++;
            List<Lot> lots = new List<Lot>();
            List<float> ds = new List<float>();
            foreach (Lot l in LotManager.AllLotsWithoutCommonExceptions)
            {
                if (l.IsWorldLot || (ignoreList != null && ignoreList.Contains(l)) || !MwLotPicks.Same(t, point.x, point.z, l)) continue;
                float d = (point - l.Position).LengthSqr();
                if (!float.IsNaN(d)) { lots.Add(l); ds.Add(d); }   // EA's compares never take a NaN
            }
            int[] order = MwSameSlotCore.Order(ds.ToArray(), false);
            foreach (int i in order)
                if (!requireStreetParking || lots[i].HasValidStreetParking()) return lots[i];
            MwLotPicks.sNone++;
            return NearestOrig(point, ignoreList, requireStreetParking);
        }
        public static Lot NearestOrig(Vector3 point, List<Lot> ignoreList, bool requireStreetParking) { return null; }  // stub: receives EA's body

        // The overload with a position on the lot has a loop of its own (not through the body above): EA's loop over the
        // slot's lots in EA's order, so GetRandomPosition draws as EA's loop would on that list
        public static Lot NearestPosHook(Vector3 point, out Vector3 pos, bool insideValid, bool outsideValid, TerrainType type, params sbyte[] validFloors)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null) return NearestPosOrig(point, out pos, insideValid, outsideValid, type, validFloors);
            MwLotPicks.sPicks++;
            Lot result = null;
            pos = Vector3.Invalid;
            float best = float.MaxValue;
            foreach (Lot l in LotManager.AllLotsWithoutCommonExceptions)
            {
                if (l.IsWorldLot || !MwLotPicks.Same(t, point.x, point.z, l)) continue;
                float d = (point - l.Position).LengthSqr();
                if (!(d < best)) continue;
                Vector3 p = l.GetRandomPosition(insideValid, outsideValid, type, validFloors);
                if (p != Vector3.Invalid) { pos = p; result = l; best = d; }
            }
            if (result != null) return result;
            MwLotPicks.sNone++;
            return NearestPosOrig(point, out pos, insideValid, outsideValid, type, validFloors);
        }
        public static Lot NearestPosOrig(Vector3 point, out Vector3 pos, bool insideValid, bool outsideValid, TerrainType type, params sbyte[] validFloors)
        { pos = Vector3.Invalid; return null; }  // stub: receives EA's body

        // EA's loop keeps the farthest lot whose plan succeeds (a plan is tried only on a lot farther than the best so far),
        // so its answer is the farthest routable lot: the same here over the slot's lots, plans tried from the farthest in
        // (as s3's farthestsorted), first in EA's order on a tie
        public static Lot FarthestHook(Lot inputLot, Sim actor, bool bSimCanRoute)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null || inputLot == null || inputLot.IsWorldLot) return FarthestOrig(inputLot, actor, bSimCanRoute);
            MwLotPicks.sPicks++;
            Vector3 c = inputLot.GetCenterPosition();
            List<Lot> lots = new List<Lot>();
            List<float> ds = new List<float>();
            foreach (Lot l in LotManager.AllLotsWithoutCommonExceptions)
            {
                if (l == inputLot || !MwLotPicks.Same(t, c.x, c.z, l)) continue;
                float d = (inputLot.Position - l.Position).LengthSqr();
                if (!float.IsNaN(d)) { lots.Add(l); ds.Add(d); }
            }
            int[] order = MwSameSlotCore.Order(ds.ToArray(), true);
            foreach (int i in order)
            {
                if (actor == null || !bSimCanRoute) return lots[i];
                Route route = actor.CreateRoute();
                if (lots[i].PlanToLot(route).Succeeded()) return lots[i];
            }
            MwLotPicks.sNone++;
            return FarthestOrig(inputLot, actor, bSimCanRoute);
        }
        public static Lot FarthestOrig(Lot inputLot, Sim actor, bool bSimCanRoute) { return null; }  // stub: receives EA's body

        // H2 (services leaving): EA's random residential lot for a service NPC to walk to and vanish, drawn from the lots in
        // the slot of the lot it leaves (EA's tests, one random draw as EA's)
        public static Lot DisappearHook(Lot current)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null || current == null || current.IsWorldLot) return DisappearOrig(current);   // the world lot spans every slot: no reference
            MwLotPicks.sPicks++;
            Vector3 c = current.GetCenterPosition();
            List<Lot> list = new List<Lot>();
            foreach (Lot l in LotManager.AllLots)
                if (l != current && !l.IsWorldLot && l.IsResidentialLot && !l.IsNeighborOfPlayer() && !l.IsActive && !l.IsPlayerHomeLot
                    && MwLotPicks.Same(t, c.x, c.z, l)) list.Add(l);
            if (list.Count > 0) return RandomUtil.GetRandomObjectFromList(list);
            MwLotPicks.sNone++;
            return DisappearOrig(current);
        }
        public static Lot DisappearOrig(Lot current) { return null; }  // stub: receives EA's body

        // H6 (career place, 25 callers): EA's nearest career location to the home lot (its distance, strict compare, first
        // on a tie), over the locations whose rabbit hole stands in the home's slot. No home or no career: EA's body (its
        // random pick); no location in the slot: EA's body
        public static CareerLocation CareerHook(SimDescription s, OccupationNames careerName)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            Lot home = t != null && s != null && s.Household != null ? s.Household.LotHome : null;
            Career c = home != null ? CareerManager.GetStaticCareer(careerName) : null;
            if (c == null) return CareerOrig(s, careerName);
            MwLotPicks.sPicks++;
            Vector3 h = home.GetCenterPosition();
            CareerLocation result = null;
            float best = float.MaxValue;
            foreach (CareerLocation l in c.Locations)
            {
                Vector3 p = l.Owner.RabbitHoleProxy.Position;
                if (!MwSameSlotCore.InSameSlot(t, h.x, h.z, p.x, p.z)) continue;
                float d = home.GetDistanceToObject(l.Owner.RabbitHoleProxy);
                if (d < best) { result = l; best = d; }
            }
            if (result != null) return result;
            MwLotPicks.sNone++;
            return CareerOrig(s, careerName);
        }
        public static CareerLocation CareerOrig(SimDescription s, OccupationNames careerName) { return null; }  // stub: receives EA's body

        // H6 sibling (wild horses: WildHorses.FindGoodLot, the herd's walk and the spawn): one weighted draw over the town.
        // The inner body (EA's, or ts3fixes' wildhorselot / wildlotskip hook) is drawn again until its lot stands in the
        // horse's slot: each draw is independent, so an accepted lot x comes out with w_x/W_in, EA's draw restricted to the
        // slot, without copying its weights. No Sim (the spawn) or no separating table: the first draw.
        // shortcut: after kHorseTries draws outside the slot the first stays (a slot with little weight); draw over the slot
        // with the inner body's weights if horses still leave their slot in game.
        const int kHorseTries = 8;
        public static Lot HorseHook(SimDescription horse)
        {
            Lot first = HorseOrig(horse);
            MwSameSlotCore.Table t = MwLotPicks.Live();
            Sim s = t != null && first != null && horse != null ? horse.CreatedSim : null;
            if (s == null) return first;
            MwLotPicks.sPicks++;
            Vector3 p = s.Position;
            Lot pick = first;
            for (int i = 1; pick != null && !MwLotPicks.Same(t, p.x, p.z, pick); i++)
            {
                if (i >= kHorseTries) { MwLotPicks.sNone++; return first; }
                pick = HorseOrig(horse);
            }
            return pick ?? first;
        }
        public static Lot HorseOrig(SimDescription horse) { return null; }  // stub: receives EA's body (or ts3fixes' hook)

        // H6: GrimReaperSituation.AddGraveToRandomMausoleum moves a grave into a mausoleum drawn uniformly over the world.
        // Callers: ReapSoul.HandleNPCGrave (the grave of a Sim who was not in the active household, fading out where it died,
        // off the active household's home lot, kept when the household cared about the Sim) and LastSimCleanup (the
        // household's own graves, travel worlds only). A grave standing in the world goes to a mausoleum of its own slot,
        // drawn uniformly over that slot's mausoleums: EA's draw restricted to the slot. EA's body runs as is in a travel
        // world, for a grave not in the world, when every mausoleum is in the slot (one window: same list, same draw) and
        // when the slot has none (counted in lotPicksNone).
        public static void GraveHook(Sims3.Gameplay.Objects.Urnstone urn)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null || urn == null || !urn.InWorld || urn.InInventory || GameUtils.IsAnyTravelBasedWorld()) { GraveOrig(urn); return; }
            MwLotPicks.sPicks++;
            Vector3 p = urn.Position;
            List<IMausoleum> all = new List<IMausoleum>(Sims3.Gameplay.Queries.GetObjects<IMausoleum>());
            List<IMausoleum> inSlot = new List<IMausoleum>();
            foreach (IMausoleum m in all)
            {
                Vector3 q = m.Position;
                if (MwSameSlotCore.InSameSlot(t, p.x, p.z, q.x, q.z)) inSlot.Add(m);
            }
            if (inSlot.Count == 0) MwLotPicks.sNone++;
            if (inSlot.Count == 0 || inSlot.Count == all.Count) { GraveOrig(urn); return; }
            IMausoleum pick = RandomUtil.GetRandomObjectFromList(inSlot);
            foreach (Sim s in new List<Sim>(urn.ReferenceList)) s.InteractionQueue.PurgeInteractions(urn);   // as EA, before the move
            pick.Inventory.TryToAdd(urn);
        }
        public static void GraveOrig(Sims3.Gameplay.Objects.Urnstone urn) { }  // stub: receives EA's body

        // H5 (location opportunities): LotManager.ChooseNewLocationBasedOpportunities puts each day's special opportunities on
        // lots drawn uniformly over the world (GetLotTarget), for the active household to pick up there. The draw keeps to
        // the slot of the active household's home. GetLotTarget has no effect but its draw, so an out-of-slot pick joins a copy
        // of alreadyChosenLots and EA's body draws again: the first slot lot drawn is uniform over EA's candidates in the slot,
        // without copying its filters, and EA's own draw whenever the first pick is in the slot. None in the slot (the body
        // returns null) or kOppTries draws out of it: EA's first pick stays. No active household or no home: EA's body.
        const int kOppTries = 64;
        public static Lot OppLotHook(Sims3.Gameplay.Opportunities.Opportunity op, List<Lot> alreadyChosenLots)
        {
            Lot first = OppLotOrig(op, alreadyChosenLots);
            MwSameSlotCore.Table t = MwLotPicks.Live();
            Household h = t != null && first != null ? Household.ActiveHousehold : null;
            Lot home = h != null ? h.LotHome : null;
            if (home == null) return first;
            MwLotPicks.sPicks++;
            Vector3 c = home.GetCenterPosition();
            List<Lot> skip = alreadyChosenLots != null ? new List<Lot>(alreadyChosenLots) : new List<Lot>();
            Lot pick = first;
            for (int i = 0; pick != null && !MwLotPicks.Same(t, c.x, c.z, pick); i++)
            {
                if (i >= kOppTries) { pick = null; break; }
                skip.Add(pick);
                pick = OppLotOrig(op, skip);
            }
            if (pick != null) return pick;
            MwLotPicks.sNone++;
            return first;
        }
        public static Lot OppLotOrig(Sims3.Gameplay.Opportunities.Opportunity op, List<Lot> alreadyChosenLots) { return null; }  // stub: receives EA's body
    }

    // MW-10 (opportunity targets): OpportunityManager.FindValidTargets fills an interaction step's targets (repair N objects,
    // the Investigator's snoop) from the opportunity's own target first (its lot, the target Sim's homes, a rabbit hole's
    // lot), then with lots drawn uniformly over LotManager.AllLots or objects on them. EA tags and lights each target in the
    // same call, so a filter afterwards comes too late. Inside that call only,
    // InteractionCompleteEventInfo.IsObjectOfTypeForInteraction answers false for a lot (by its centre) or an object (by
    // its position) outside the slot of the actor's home (the actor's position when homeless), unless it is the target or
    // stands on one of the target's lots above (the world lot excepted). An out-of-slot lot is drawn, yields nothing and
    // leaves EA's list, so each lot of the slot keeps EA's chance. ts3fixes' comboopp FindHook runs inside the call and
    // tests only the target's building and its pieces (exempt). get_AllLots, the seam without exemptions, is on ts3fixes'
    // autonomy worker list (handoff §51): not swapped; IsObjectOfTypeForInteraction is not on it.
    // shortcut: a slot with too few targets leaves the step short where EA would fill it from another slot (as a small
    // town); such calls count as lotPicksNone, fall back to EA's draw if a run shows them.
    public static class MwOppTargetsHook
    {
        static bool sOn;
        static MwSameSlotCore.Table sT;
        static float sX, sZ;
        static Sims3.Gameplay.Abstracts.GameObject sTarget;
        static Lot sL1, sL2, sL3, sL4;   // the target's lots EA searches before its draw
        static int sRefused;

        public static void FindHook(Sim actor, Sims3.Gameplay.Opportunities.Opportunity toAdd,
                                    Sims3.Gameplay.Opportunities.Opportunity.OpportunitySharedData.InteractionCompleteEventInfo intei,
                                    int numTimesRequired, List<IGameObject> targets, bool lotsOnly)
        {
            MwSameSlotCore.Table t = sOn || actor == null || toAdd == null ? null : MwLotPicks.Live();
            if (t == null) { FindOrig(actor, toAdd, intei, numTimesRequired, targets, lotsOnly); return; }
            Lot home = actor.LotHome;
            Vector3 at = home != null ? home.GetCenterPosition() : actor.Position;
            Sims3.Gameplay.Abstracts.GameObject g = toAdd.TargetObject;
            Sim sim = g as Sim;
            sT = t; sX = at.x; sZ = at.z; sTarget = g; sRefused = 0;
            sL1 = g as Lot; sL2 = g != null ? g.LotCurrent : null;
            sL3 = sim != null ? sim.LotHome : null; sL4 = sim != null && sim.Household != null ? sim.Household.LotHome : null;
            MwLotPicks.sPicks++;
            sOn = true;
            try { FindOrig(actor, toAdd, intei, numTimesRequired, targets, lotsOnly); }
            finally { sOn = false; sT = null; sTarget = null; sL1 = sL2 = sL3 = sL4 = null; }
            if (sRefused > 0 && targets != null && targets.Count < numTimesRequired) MwLotPicks.sNone++;
        }
        public static void FindOrig(Sim actor, Sims3.Gameplay.Opportunities.Opportunity toAdd,
                                    Sims3.Gameplay.Opportunities.Opportunity.OpportunitySharedData.InteractionCompleteEventInfo intei,
                                    int numTimesRequired, List<IGameObject> targets, bool lotsOnly) { }  // stub: receives the body below Atlas

        public static bool TypeHook(Type interactionDefinitionType, Sims3.Gameplay.Abstracts.GameObject obj)
        {
            bool ok = TypeOrig(interactionDefinitionType, obj);
            if (!ok || !sOn || obj == null || obj == sTarget) return ok;
            Lot l = obj as Lot, on = l ?? obj.LotCurrent;
            if (on != null && !on.IsWorldLot && (on == sL1 || on == sL2 || on == sL3 || on == sL4)) return true;
            Vector3 p = l != null ? l.GetCenterPosition() : obj.Position;
            if (MwSameSlotCore.InSameSlot(sT, sX, sZ, p.x, p.z)) return true;
            sRefused++;
            return false;
        }
        public static bool TypeOrig(Type interactionDefinitionType, Sims3.Gameplay.Abstracts.GameObject obj) { return false; }  // stub: receives EA's body
    }

    // H5 (job house lots): Occupation.TryGetCandidateResidentialLots lists the home lot of every other household in the world
    // that passes AddLotIfValidForNewJob, for an active career's next job (Stylist, InteriorDesigner and
    // InitializeBaseJobCreationSpec draw from it). The list keeps the lots in the slot of the career owner's home; with none
    // in the slot, EA's list stays (lotPicksNone). No owner home: EA's list.
    public class MwJobLotsHook
    {
        public bool LotsHook(JobId jobId, out List<Lot> lots)
        {
            bool ok = LotsOrig(jobId, out lots);
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null || !ok || lots == null || lots.Count == 0) return ok;
            Occupation o = (Occupation)(object)this;
            SimDescription owner = o.OwnerDescription;
            Lot home = owner != null && owner.Household != null ? owner.Household.LotHome : null;
            if (home == null) return ok;
            MwLotPicks.sPicks++;
            Vector3 c = home.GetCenterPosition();
            List<Lot> inSlot = new List<Lot>();
            foreach (Lot l in lots)
                if (l != null && MwLotPicks.Same(t, c.x, c.z, l)) inSlot.Add(l);
            if (inSlot.Count == 0) { MwLotPicks.sNone++; return ok; }
            lots = inSlot;
            return true;
        }
        public bool LotsOrig(JobId jobId, out List<Lot> lots) { lots = null; return false; }  // stub: receives EA's body
    }

    // H5 (scavenger opportunities): ScavengerOpportunity.OnAdded places the missing metals, gems or insects near lots drawn
    // uniformly from LotManager.GetAllCommunityLots(). Inside OnAdded only, that list keeps the community lots in the slot
    // of the opportunity Sim's home (its position when it has no home), so each item is drawn over the slot: EA's draw
    // restricted to it. No community lot in the slot: EA's list (lotPicksNone). Every other GetAllCommunityLots caller
    // gets EA's list. s3 ts3fixes swaps OnAdded too (scavengernolot: no community lot at all, it skips the placing);
    // both bodies call their orig, and its count reads this list.
    public class MwScavengerHook
    {
        static Sim sActor;   // the opportunity Sim while its OnAdded runs (sim thread only)
        public void AddedHook()
        {
            Sim prev = sActor;
            sActor = ((Sims3.Gameplay.Opportunities.Opportunity)(object)this).Actor;
            try { AddedOrig(); } finally { sActor = prev; }
        }
        public void AddedOrig() { }  // stub: receives EA's body (or ts3fixes' hook)
        public static List<Lot> CommunityHook()
        {
            List<Lot> all = CommunityOrig();
            Sim a = sActor;
            MwSameSlotCore.Table t = a != null && all != null ? MwLotPicks.Live() : null;
            if (t == null) return all;
            MwLotPicks.sPicks++;
            Vector3 c = a.LotHome != null ? a.LotHome.GetCenterPosition() : a.Position;
            List<Lot> inSlot = new List<Lot>();
            foreach (Lot l in all)
                if (l != null && MwLotPicks.Same(t, c.x, c.z, l)) inSlot.Add(l);
            if (inSlot.Count > 0) return inSlot;
            MwLotPicks.sNone++;
            return all;
        }
        public static List<Lot> CommunityOrig() { return null; }  // stub: receives EA's body
    }

    // H2 (services and visitors, null lot): Service.GetPositionInRandomLot(null) draws a lot over the whole world but
    // searches the road around (0, 0, 0) (EA bug: the drawn lot only feeds its FindPlaceOutsideLot fallback). No caller
    // passes a literal null; the lot is null when a caller's home or LotManager.GetFarthestLot gives none. With a live
    // table, EA's body runs with a lot drawn uniformly among the non-world lots whose centre is in the active household
    // home's slot, so the search centres on that lot's entry. No active home or no such lot: EA's body (lotPicksNone).
    public static class MwRandomLotHook
    {
        public static Vector3 PosHook(Lot lot)
        {
            MwSameSlotCore.Table t = lot == null ? MwLotPicks.Live() : null;
            Household h = t != null ? Household.ActiveHousehold : null;
            Lot home = h != null ? h.LotHome : null;
            if (home == null) return PosOrig(lot);
            MwLotPicks.sPicks++;
            Vector3 c = home.GetCenterPosition();
            List<Lot> inSlot = new List<Lot>();
            foreach (Lot l in LotManager.AllLots)
                if (l != null && !l.IsWorldLot && MwLotPicks.Same(t, c.x, c.z, l)) inSlot.Add(l);
            if (inSlot.Count > 0) return PosOrig(RandomUtil.GetRandomObjectFromList(inSlot));
            MwLotPicks.sNone++;
            return PosOrig(lot);
        }
        public static Vector3 PosOrig(Lot lot) { return Vector3.Origin; }  // stub: receives EA's body
    }

    // H2 (services, virtual home): Service.CreateSim starts a service Sim that has a virtual home (an apartment or a
    // virtual-resident lot: Household.FindSuitableServiceAndTownieAccomodations) at that lot's NPC door, elevator or road
    // search instead of the job lot's, so it walks in from the home's slot. Service.FindSimForAssignment (the base body;
    // GrimReaper, TimeTraveler and ResortMaintenance override it) first runs with the pool Sims whose virtual home is in
    // another slot than the job lot counted as busy (IsSimAssignedTask) and no new pool NPC (CreateNewNPCForPool gives
    // null): EA's filters, draw and preferred-Sim rule over the rest. Nothing left: EA's body as it is (lotPicksNone).
    // ResortWorker (CreateSim ignores its virtual home), no lot, the world lot, one window: EA's body.
    public class MwServiceSimHook
    {
        static MwSameSlotCore.Table sT;   // set only inside the first FindOrig call
        static float sX, sZ;
        public SimDescription FindHook(Lot lot)
        {
            MwSameSlotCore.Table t = lot != null && !lot.IsWorldLot && !((object)this is ResortWorker) ? MwLotPicks.Live() : null;
            if (t == null || sT != null) return FindOrig(lot);
            MwLotPicks.sPicks++;
            Vector3 c = lot.GetCenterPosition();
            SimDescription pick;
            sT = t; sX = c.x; sZ = c.z;
            try { pick = FindOrig(lot); }
            finally { sT = null; }
            if (pick != null) return pick;
            MwLotPicks.sNone++;
            return FindOrig(lot);
        }
        public SimDescription FindOrig(Lot lot) { return null; }  // stub: receives EA's body

        public bool BusyHook(SimDescription sim)
        {
            Lot v = sT != null && sim != null ? sim.VirtualLotHome : null;
            if (v != null && !MwLotPicks.Same(sT, sX, sZ, v)) return true;
            return BusyOrig(sim);
        }
        public bool BusyOrig(SimDescription sim) { return false; }  // stub: receives EA's body

        public SimDescription NewHook(Lot lot) { return sT != null ? null : NewOrig(lot); }
        public SimDescription NewOrig(Lot lot) { return null; }  // stub: receives EA's body
    }

    // G-578 Q6 (docs/049 §3.5, one per world): LotManager.ChooseNewTeenHangout (at load when none is stored, then every
    // kNumDaysToChangeTeenHangout days by alarm) draws the teen hangout from every commercial lot of the world. The
    // high-school TNS names it to the household's teens; ScoreTeenHangoutForLot / ForRabbitHole draw teens' autonomy to
    // it. The draw keeps to the active household home's slot: while EA's pick is out of the slot, EA's body draws again
    // (each call leaves out the last pick, as it leaves out the old hangout), up to kHangTries. No commercial lot in the
    // slot (EA's filter, LotType.Commercial): EA's pick stays (lotPicksNone). No active home, or one window: EA's body.
    public static class MwHangoutHook
    {
        const int kHangTries = 64;
        public static void HangHook()
        {
            HangOrig();
            MwSameSlotCore.Table t = MwLotPicks.Live();
            Household h = t != null ? Household.ActiveHousehold : null;
            Lot home = h != null ? h.LotHome : null;
            Lot pick = home != null ? LotManager.TeenHangout : null;
            if (pick == null) return;
            MwLotPicks.sPicks++;
            Vector3 c = home.GetCenterPosition();
            if (MwLotPicks.Same(t, c.x, c.z, pick)) return;
            bool any = false;
            foreach (Lot l in LotManager.AllLots)
                if (l != null && l.LotType == LotType.Commercial && MwLotPicks.Same(t, c.x, c.z, l)) { any = true; break; }
            for (int i = 0; any && i < kHangTries; i++)
            {
                HangOrig();
                pick = LotManager.TeenHangout;
                if (pick == null || MwLotPicks.Same(t, c.x, c.z, pick)) return;
            }
            MwLotPicks.sNone++;
        }
        public static void HangOrig() { }  // stub: receives EA's body
    }

    // G-578 Q4' (docs/049 §3.5, travel destinations): the subway's "Travel To" and "Travel To With" menus list every
    // subway of the world (Queries.GetObjects<Subway>), and the ride sets the Sim down at the chosen station's exit: with
    // slots, a jump into another slot. The menus keep the stations in the actor's slot: a post-filter of the items EA's
    // call added (the results list is shared with the object's other interactions); "travel here" is the actor's nearest
    // station, so it stays. One window: EA's menu.
    public class MwSubwayHook
    {
        static System.Reflection.FieldInfo sDest;   // ItemDefinition.mDestination of the type last read
        static void Keep(Sim actor, List<Sims3.Gameplay.Autonomy.InteractionObjectPair> results, int from)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null || actor == null || results == null) return;
            Vector3 a = actor.Position;
            for (int i = results.Count - 1; i >= from; i--)
            {
                object d = results[i] != null ? results[i].InteractionDefinition : null;
                if (d == null) continue;
                System.Reflection.FieldInfo f = sDest;
                if (f == null || f.DeclaringType != d.GetType()) sDest = f = d.GetType().GetField("mDestination");
                Sims3.Gameplay.Abstracts.GameObject s = f != null ? f.GetValue(d) as Sims3.Gameplay.Abstracts.GameObject : null;
                if (s == null) continue;
                MwLotPicks.sPicks++;
                Vector3 p = s.Position;
                if (!MwSameSlotCore.InSameSlot(t, a.x, a.z, p.x, p.z)) results.RemoveAt(i);
            }
        }
        public void AddHookA(Sims3.Gameplay.Autonomy.InteractionObjectPair iop, Sim actor, Sims3.Gameplay.Objects.RabbitHoles.Subway target,
                             List<Sims3.Gameplay.Autonomy.InteractionObjectPair> results)
        {
            int n = results != null ? results.Count : 0;
            AddOrigA(iop, actor, target, results);
            Keep(actor, results, n);
        }
        public void AddOrigA(Sims3.Gameplay.Autonomy.InteractionObjectPair iop, Sim actor, Sims3.Gameplay.Objects.RabbitHoles.Subway target,
                             List<Sims3.Gameplay.Autonomy.InteractionObjectPair> results) { }  // stub: receives EA's body
        public void AddHookB(Sims3.Gameplay.Autonomy.InteractionObjectPair iop, Sim actor, Sims3.Gameplay.Objects.RabbitHoles.Subway target,
                             List<Sims3.Gameplay.Autonomy.InteractionObjectPair> results)
        {
            int n = results != null ? results.Count : 0;
            AddOrigB(iop, actor, target, results);
            Keep(actor, results, n);
        }
        public void AddOrigB(Sims3.Gameplay.Autonomy.InteractionObjectPair iop, Sim actor, Sims3.Gameplay.Objects.RabbitHoles.Subway target,
                             List<Sims3.Gameplay.Autonomy.InteractionObjectPair> results) { }  // stub: receives EA's body
    }

    // G-578 Q4' (teleporter): a teleport gone wrong (Teleporter.TeleportToRandomLot) sets the Sim down at a random point
    // of any lot of the world (not a tutorial lot, not the Sim's home): with slots, a jump into another slot. EA's body
    // has no effect but its draw and a location query, so it draws again while its point is out of the actor's slot, up
    // to kTeleTries. None in the slot: EA's first point (lotPicksNone). One window: EA's body.
    public class MwTeleportHook
    {
        const int kTeleTries = 64;
        public Vector3 RandHook(Sim actor)
        {
            Vector3 first = RandOrig(actor);
            MwSameSlotCore.Table t = actor != null && first != Vector3.Invalid ? MwLotPicks.Live() : null;
            if (t == null) return first;
            MwLotPicks.sPicks++;
            Vector3 a = actor.Position, p = first;
            for (int i = 0; ; i++)
            {
                if (p != Vector3.Invalid && MwSameSlotCore.InSameSlot(t, a.x, a.z, p.x, p.z)) return p;
                if (i >= kTeleTries) break;
                p = RandOrig(actor);
            }
            MwLotPicks.sNone++;
            return first;
        }
        public Vector3 RandOrig(Sim actor) { return Vector3.Invalid; }  // stub: receives EA's body
    }

    // G-578 Q4' (docs/049 §3.5, travel destinations): the Store Routine Machine draws a community lot uniformly over
    // CarOwnable.GetValidCommunityLots(actor) in two places: TeleportToCommunityLot.PreTeleport when autonomous (the
    // player's own pick, ChooseLot, is left as it is) and TeleportToPointDestination.PreTeleport when the teleport goes
    // wrong (locationSuccess false: not upgraded and the success roll failed). With slots that is a jump into another
    // slot. With a live table a pick outside the actor's slot is drawn again over the valid lots in the slot, so the draw
    // stays uniform over the slot; none in the slot keeps EA's pick (lotPicksNone). One window: EA's pick.
    public class MwRoutineHook
    {
        internal static FieldInfo sSuccess;   // TeleportToPointDestination.locationSuccess, private
        public bool CommHook(out IGameObject destinationObject, out Lot targetLot)
        {
            bool ok = CommOrig(out destinationObject, out targetLot);
            Sims3.Gameplay.Interactions.InteractionInstance ii = (Sims3.Gameplay.Interactions.InteractionInstance)(object)this;
            if (ok && ii.Autonomous) InSlot(ii.InstanceActor, ref destinationObject, ref targetLot);
            return ok;
        }
        public bool PointHook(out IGameObject destinationObject, out Lot targetLot)
        {
            bool ok = PointOrig(out destinationObject, out targetLot);
            if (ok && !(bool)sSuccess.GetValue(this))
                InSlot(((Sims3.Gameplay.Interactions.InteractionInstance)(object)this).InstanceActor, ref destinationObject, ref targetLot);
            return ok;
        }
        static void InSlot(Sim actor, ref IGameObject destination, ref Lot lot)
        {
            Lot pick = destination as Lot;
            MwSameSlotCore.Table t = actor != null && pick != null ? MwLotPicks.Live() : null;
            if (t == null) return;
            MwLotPicks.sPicks++;
            Vector3 a = actor.Position;
            if (MwLotPicks.Same(t, a.x, a.z, pick)) return;
            List<Lot> inSlot = new List<Lot>();
            foreach (Lot l in Sims3.Gameplay.Objects.Vehicles.CarOwnable.GetValidCommunityLots(actor))
                if (l != null && MwLotPicks.Same(t, a.x, a.z, l)) inSlot.Add(l);
            if (inSlot.Count == 0) { MwLotPicks.sNone++; return; }
            pick = RandomUtil.GetRandomObjectFromList(inSlot);
            destination = pick;
            lot = pick.LotCurrent;
        }
        public bool CommOrig(out IGameObject destinationObject, out Lot targetLot) { destinationObject = null; targetLot = null; return false; }  // stub: receives EA's body
        public bool PointOrig(out IGameObject destinationObject, out Lot targetLot) { destinationObject = null; targetLot = null; return false; }  // stub: receives EA's body
    }

    // G-578 Q4' (Store objects): the Stasis Chamber's random wormhole, GetRandomWormholeExit(actor), draws a community
    // lot (or park) uniformly over GetEligibleWormholeLots and drops the lots without a landing spot. A flag pair: the
    // exit hook sets the actor's position, and the list hook keeps the lots in its slot only while that flag is up, so the
    // draw runs over the slot as EA's does over the town. The player's own wormhole (ChooseLocation, a map-tag picker)
    // and the menu tests read the whole list. No eligible lot in the slot: EA's list (lotPicksNone). One window: EA's.
    public static class MwWormholeHook
    {
        static bool sOn;
        static Vector3 sAt;
        public static bool ExitHook(Sim actor, bool bJustParks, out Vector3 pos, out Vector3 forward)
        {
            if (actor == null || MwLotPicks.Live() == null) return ExitOrig(actor, bJustParks, out pos, out forward);
            sAt = actor.Position;
            sOn = true;
            try { return ExitOrig(actor, bJustParks, out pos, out forward); }
            finally { sOn = false; }
        }
        public static bool ExitOrig(Sim actor, bool bJustParks, out Vector3 pos, out Vector3 forward) { pos = forward = Vector3.Zero; return false; }  // stub: receives EA's body
        public static List<Lot> ListHook(bool bJustParks)
        {
            List<Lot> all = ListOrig(bJustParks);
            MwSameSlotCore.Table t = sOn && all != null ? MwLotPicks.Live() : null;
            return t == null ? all : MwLotPicks.InSlot(t, sAt, all);
        }
        public static List<Lot> ListOrig(bool bJustParks) { return null; }  // stub: receives EA's body
    }

    // G-578 Q4' (Store objects): the Wishing Well's "explore underground caves" sends the Sim out of a hot spring drawn
    // uniformly from every hot spring of the town (ExploreUndergroundCaves.GetHotSprings(well), read by its Run and its
    // menu test). With a live table the list keeps the hot springs in the well's slot; none there: EA's list
    // (lotPicksNone). One window: EA's list.
    public static class MwHotSpringHook
    {
        public static List<Sims3.Gameplay.Abstracts.GameObject> SpringHook(IGameObject target)
        {
            List<Sims3.Gameplay.Abstracts.GameObject> all = SpringOrig(target);
            MwSameSlotCore.Table t = target != null && all != null && all.Count > 0 ? MwLotPicks.Live() : null;
            if (t == null) return all;
            MwLotPicks.sPicks++;
            Vector3 c = target.Position;
            List<Sims3.Gameplay.Abstracts.GameObject> inSlot = new List<Sims3.Gameplay.Abstracts.GameObject>();
            foreach (Sims3.Gameplay.Abstracts.GameObject o in all)
            {
                Vector3 p = o.Position;
                if (MwSameSlotCore.InSameSlot(t, c.x, c.z, p.x, p.z)) inSlot.Add(o);
            }
            if (inSlot.Count == 0) { MwLotPicks.sNone++; return all; }
            return inSlot;
        }
        public static List<Sims3.Gameplay.Abstracts.GameObject> SpringOrig(IGameObject target) { return null; }  // stub: receives EA's body
    }

    // G-578 Q4' (Store objects): the Baby Dragon's "summon a friend" and "summon someone new" (InitialSetup of
    // BabyDragon.Friend and .SomeoneNew) draw the target Sim uniformly from the actors of every lot; RunFromInventory then
    // cancels the target's queue and routes it to the actor. With a live table a target outside the actor's slot is drawn
    // again (EA's body, up to 64 times), so the draw runs over the slot; none: EA's first pick (lotPicksNone). One
    // window: EA's body.
    public class MwDragonPickHook
    {
        const int kTries = 64;
        internal static FieldInfo sFriendT, sNewT;   // mTargetSim of Friend and of SomeoneNew (each declares its own)
        public bool FriendHook() { bool ok = FriendOrig(); if (ok) Again(true); return ok; }
        public bool FriendOrig() { return false; }  // stub: receives EA's body
        public bool NewHook() { bool ok = NewOrig(); if (ok) Again(false); return ok; }
        public bool NewOrig() { return false; }  // stub: receives EA's body
        void Again(bool friend)
        {
            Sim actor = ((Sims3.Gameplay.Interactions.InteractionInstance)(object)this).InstanceActor;
            FieldInfo tf = friend ? sFriendT : sNewT;
            Sim first = tf.GetValue(this) as Sim;
            MwSameSlotCore.Table t = actor != null && first != null ? MwLotPicks.Live() : null;
            if (t == null) return;
            MwLotPicks.sPicks++;
            Vector3 a = actor.Position;
            Sim s = first;
            for (int i = 0; ; i++)
            {
                if (s != null) { Vector3 p = s.Position; if (MwSameSlotCore.InSameSlot(t, a.x, a.z, p.x, p.z)) return; }
                if (i >= kTries || !(friend ? FriendOrig() : NewOrig())) break;
                s = tf.GetValue(this) as Sim;
            }
            tf.SetValue(this, first);
            MwLotPicks.sNone++;
        }
    }

    // G-578 Q4' (Store objects): the hot-air balloon's FlyTo, when autonomous, lands on a lot drawn uniformly from
    // HotairBalloon.GetValidFlyToLots(actor) (every lot but the current one), a flight into another slot. Its Run yields,
    // so the list is the seam: while the actor's running interaction is an autonomous FlyTo, the list keeps the lots in
    // the actor's slot. The player's own flight (ChooseLot) and the menu test read the whole list. None in the slot: EA's
    // list (lotPicksNone). One window: EA's list.
    public static class MwBalloonHook
    {
        internal static Type sFlyTo;
        public static List<Lot> LotsHook(Sim actor)
        {
            List<Lot> all = LotsOrig(actor);
            Sims3.Gameplay.Interactions.InteractionInstance cur = actor != null && all != null ? actor.CurrentInteraction : null;
            MwSameSlotCore.Table t = cur != null && cur.Autonomous && cur.GetType() == sFlyTo ? MwLotPicks.Live() : null;
            return t == null ? all : MwLotPicks.InSlot(t, actor.Position, all);
        }
        public static List<Lot> LotsOrig(Sim actor) { return null; }  // stub: receives EA's body
    }

    // G-578 Q5 (Store objects): the Baby Dragon's haunting refuses once BabyDragon.Haunting.GhostsInWorld, a count of the
    // ghosts among every instantiated Sim (as Urnstone.GhostsInWorld, MwGhostCapHook), reaches kGhostMaxGhostsInWorld.
    // It is static with no position; its callers (Run, RunFromInventory, the menu test) run on the actor's task. With a
    // live table and the running task a Sim's (Simulator.CurrentTask, as EA's Sim.LoopIdle reads it), the count keeps to
    // that Sim's slot. Another task (the pie menu's): EA's count. One window: EA's body.
    public static class MwDragonGhostHook
    {
        public static int CountHook(bool excludePlayableGhosts)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            Sim me = t != null ? Sims3.Gameplay.Abstracts.GameObject.GetObject<Sim>(Simulator.CurrentTask) : null;
            if (me == null || Sim.VisibleActors == null) return CountOrig(excludePlayableGhosts);
            Vector3 c = me.Position;
            int n = 0;
            foreach (Sim s in Sim.VisibleActors)
            {
                if ((excludePlayableGhosts && s.SimDescription.IsPlayableGhost) || !s.SimDescription.IsGhost) continue;
                Vector3 p = s.Position;
                if (MwSameSlotCore.InSameSlot(t, c.x, c.z, p.x, p.z)) n++;
            }
            return n;
        }
        public static int CountOrig(bool excludePlayableGhosts) { return 0; }  // stub: receives EA's body
    }

    // G-578 Q4' (Store objects): the Spell Book's summon spells (CastSpell.SpellSummon: a random living Sim of the town;
    // SpellSummonRelation: a random relative) teleport the drawn Sim to the caster. Both build their candidate list with
    // the predicate CastSpell.CanSummonSim(caster, candidate), its only callers. With a live table the predicate also
    // needs the candidate's Sim in the caster's slot, so each spell draws over the slot. Unlike the lot picks there is no
    // fallback to EA's draw: a slot with no candidate fails the spell as a town with none does. Each candidate refused
    // for its slot counts in lotPicks. A candidate with no Sim, or a caster with none: EA's answer. One window: EA's.
    public static class MwSpellSummonHook
    {
        public static bool CanHook(SimDescription actor, Sims3.UI.CAS.IMiniSimDescription teleported)
        {
            if (!CanOrig(actor, teleported)) return false;
            SimDescription d = teleported as SimDescription;
            Sim a = actor != null ? actor.CreatedSim : null, s = d != null ? d.CreatedSim : null;
            MwSameSlotCore.Table t = a != null && s != null ? MwLotPicks.Live() : null;
            if (t == null) return true;
            Vector3 p = a.Position, q = s.Position;
            if (MwSameSlotCore.InSameSlot(t, p.x, p.z, q.x, q.z)) return true;
            MwLotPicks.sPicks++;
            return false;
        }
        public static bool CanOrig(SimDescription actor, Sims3.UI.CAS.IMiniSimDescription teleported) { return false; }  // stub: receives EA's body
    }

    // G-578 Q5 (docs/049 §3.5, object caps): Urnstone.GhostsInWorld counts the ghosts among every instantiated Sim, and its
    // one caller GhostSpawn makes no ghost at kGhostMaxGhostsInWorld: other slots' ghosts use up the town's cap. With a
    // live table the count keeps to the urn's slot (EA's test per Sim, then InSameSlot at the urn's and the Sim's
    // positions), so each slot has the cap of a vanilla town. An urn out of the world (the Ghost Hunter's angry-ghost
    // urns): EA's count. One window: EA's body. Not counted in lotPicks (a count, not a pick).
    public class MwGhostCapHook
    {
        public int CountHook(bool excludePlayableGhosts)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            Sims3.Gameplay.Objects.Urnstone u = (Sims3.Gameplay.Objects.Urnstone)(object)this;
            if (t == null || !u.InWorld || Sim.VisibleActors == null) return CountOrig(excludePlayableGhosts);
            Vector3 c = u.Position;
            int n = 0;
            foreach (Sim s in Sim.VisibleActors)
            {
                if ((excludePlayableGhosts && s.SimDescription.IsPlayableGhost) || !s.SimDescription.IsGhost) continue;
                Vector3 p = s.Position;
                if (MwSameSlotCore.InSameSlot(t, c.x, c.z, p.x, p.z)) n++;
            }
            return n;
        }
        public int CountOrig(bool excludePlayableGhosts) { return 0; }  // stub: receives EA's body
    }

    // G-578 Q5 (marine life): MarineLifeSpawner.SpawnObject (a diving lot with a selectable Sim on it) spawns nothing once
    // the world's marine life (Queries.CountObjects<MarineLifeBase>(), inline) reaches GetMarineLifeCapInWorld: other
    // slots' fish use up the cap. SpawnObject is not wrapped (ts3fixes jobyieldspawn may sleep in its
    // TryPlaceSpawnedObjectInWorld). Two private statics of its own, called only from it, back to back with no yield
    // between: IsSelectableSimOnLot keeps the spawner's lot when it answers true, and the next GetMarineLifeCapInWorld
    // raises the cap by the marine life outside that lot's slot, so the world count reaches it exactly when the slot's
    // count reaches EA's cap. One window or no kept lot: EA's cap. Not counted in lotPicks (a count, not a pick).
    public static class MwMarineCapHook
    {
        static Lot sLot;
        public static bool OnLotHook(Lot currentLot)
        {
            bool r = OnLotOrig(currentLot);
            sLot = r ? currentLot : null;
            return r;
        }
        public static bool OnLotOrig(Lot currentLot) { return false; }  // stub: receives EA's body
        public static int CapHook(DeviceConfig.ProcessorLevel level)
        {
            int cap = CapOrig(level);
            Lot lot = sLot;
            sLot = null;
            MwSameSlotCore.Table t = lot != null ? MwLotPicks.Live() : null;
            if (t == null) return cap;
            Vector3 c = lot.GetCenterPosition();
            int outside = 0;
            foreach (Sims3.Gameplay.Abstracts.MarineLifeBase m in Sims3.Gameplay.Queries.GetObjects<Sims3.Gameplay.Abstracts.MarineLifeBase>())
            {
                Vector3 p = m.Position;
                if (!MwSameSlotCore.InSameSlot(t, c.x, c.z, p.x, p.z)) outside++;
            }
            return cap + outside;
        }
        public static int CapOrig(DeviceConfig.ProcessorLevel level) { return 0; }  // stub: receives EA's body
    }

    // G-578 Q1 (docs/049 §3.5, venue crowds): MetaAutonomyManager.DecideTodaysHotSpotsAndDeadZones (daily, EP3) nulls the
    // day's lists, then draws N hot spots (SelectHotSpots) and N dead zones (SelectDeadZones, on what is left of the same
    // list) over every candidate venue of the world; each Select draws until its list holds the target. With slots the N
    // are spread over the slots, fewer per slot than in a vanilla town. Both run EA's body once per slot over that slot's
    // candidates (by the venue's position; venues in no slot form one more group), the target raised by N each time, so
    // every slot draws N as a vanilla town would. The picks leave the caller's list as EA's do. EA halves N when the
    // world has fewer than 2N candidates; per slot the hot spots come first. One window: EA's body.
    public static class MwHotSpotHook
    {
        public static void HotHook(List<IMetaObject> candidates, int targetHotSpots) { PerSlot(candidates, targetHotSpots, true); }
        public static void HotOrig(List<IMetaObject> candidates, int targetHotSpots) { }  // stub: receives EA's body
        public static void DeadHook(List<IMetaObject> candidates, int targetDeadZones) { PerSlot(candidates, targetDeadZones, false); }
        public static void DeadOrig(List<IMetaObject> candidates, int targetDeadZones) { }  // stub: receives EA's body

        static void PerSlot(List<IMetaObject> candidates, int target, bool hot)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null || candidates == null || candidates.Count == 0)
            {
                if (hot) HotOrig(candidates, target); else DeadOrig(candidates, target);
                return;
            }
            MwLotPicks.sPicks++;
            Dictionary<int, List<IMetaObject>> groups = new Dictionary<int, List<IMetaObject>>();
            List<int> order = new List<int>();
            foreach (IMetaObject m in candidates)
            {
                int k = Group(t, m);
                List<IMetaObject> g;
                if (!groups.TryGetValue(k, out g)) { groups[k] = g = new List<IMetaObject>(); order.Add(k); }
                g.Add(m);
            }
            int picked = 0;   // the caller nulled the day's list, so the list holds exactly our picks
            foreach (int k in order)
            {
                List<IMetaObject> g = groups[k], before = new List<IMetaObject>(g);
                if (hot) HotOrig(g, picked + target); else DeadOrig(g, picked + target);
                foreach (IMetaObject m in before)
                    if (!g.Contains(m)) { candidates.Remove(m); picked++; }
            }
        }
        // the slot index of a venue's position, -1 for none or no position
        static int Group(MwSameSlotCore.Table t, IMetaObject m)
        {
            Vector3 p;
            Lot l = m as Lot;
            if (l != null) p = l.GetCenterPosition();
            else if (m is IGameObject) p = ((IGameObject)m).Position;
            else return -1;
            for (int i = 0; i < t.N; i++) if (t[i].Has(p.x, p.z)) return i;
            return -1;
        }
    }

    // MW-10 line of sight (docs/049 §3.4 ray census, G-565): World.CanSeeObject, the script wrapper of World_CanSeeObject
    // 0x789DD0, casts a ray from start to the target. Across slots the ray crosses the empty guard, finds no blocker and
    // answers "can see". With a live table the hook answers false when start and the target stand in two different slots.
    // Either end in no slot, a target in an inventory or with no object: EA's answer. Callers: Sim.CanSeeObject (after its
    // vision cone; a false tries the target's parent), Sim.CouldSeeObject, FirePit.ChairSlotCanSeeFirePit. The native
    // caller in route goal building (0x75AC22) does not pass here; a route stays in its slot. ts3fixes swaps neither this
    // nor the ScriptCore method; its shadow worker has no CanSeeObject on the allow-list, so a worker path here aborts on
    // EA's call already.
    public static class MwCanSeeHook
    {
        public static bool SeeHook(Vector3 start, ObjectGuid target, bool bIgnoreWindows)
        {
            MwSameSlotCore.Table t = MwLotPicks.Live();
            int a = t == null ? 0 : MwSameSlotCore.SlotOf(t, start.x, start.z);
            if (a != 0)
            {
                Sims3.Gameplay.Abstracts.GameObject o = Sims3.Gameplay.Abstracts.GameObject.GetObject<Sims3.Gameplay.Abstracts.GameObject>(target);
                if (o != null && !o.InInventory)
                {
                    Vector3 p = o.Position;
                    int b = MwSameSlotCore.SlotOf(t, p.x, p.z);
                    if (b != 0 && b != a) { MwLotPicks.sPicks++; return false; }
                }
            }
            return SeeOrig(start, target, bIgnoreWindows);
        }
        public static bool SeeOrig(Vector3 start, ObjectGuid target, bool bIgnoreWindows) { return false; }  // stub: receives EA's body
    }

    // H3 (docs/049 §3.5, V-049-10): World.FindPlaceOnRoadOffScreen, the script wrapper of the native road search, returns the
    // road points found around pos, off screen first. A footpath ring reaches sqrt(3) r: 346 m at GetPositionInRandomLot's
    // r = 200 m, past a slot's guard. Non-Road results keep the points in pos's slot, in EA's order. None left: false with
    // empty arrays, which each caller handles on its own path: GetPositionInRandomLot (service and visitor spawns) falls back
    // to FindPlaceOutsideLot next to its lot, CheckOutUFO (reads [0] after true) ends, LearnToDrive plans no extra stop.
    // The Road option is not filtered: the native search route-checks its candidates, and a plan fails across the guard.
    // s3 ts3fixes jobyieldroad swaps ScriptCore.World.FindPlaceOnRoadOffScreen, the native-side method this wrapper calls.
    public static class MwRoadHook
    {
        public static bool RoadHook(IScriptProxy scriptHandle, Vector3 pos, FindPlaceOnRoadOption option, float distance,
                                    out Vector3[] posResults, out Quaternion[] orientResults)
        {
            bool ok = RoadOrig(scriptHandle, pos, option, distance, out posResults, out orientResults);
            MwSameSlotCore.Table t = ok && option != FindPlaceOnRoadOption.Road ? MwLotPicks.Live() : null;
            if (t == null || posResults == null || orientResults == null || posResults.Length == 0 || orientResults.Length != posResults.Length) return ok;
            MwLotPicks.sPicks++;
            bool[] keep = new bool[posResults.Length];
            int n = 0;
            for (int i = 0; i < posResults.Length; i++)
                if (keep[i] = MwSameSlotCore.InSameSlot(t, pos.x, pos.z, posResults[i].x, posResults[i].z)) n++;
            if (n == posResults.Length) return true;
            Vector3[] p = new Vector3[n];
            Quaternion[] q = new Quaternion[n];
            for (int i = 0, k = 0; i < keep.Length; i++)
                if (keep[i]) { p[k] = posResults[i]; q[k] = orientResults[i]; k++; }
            posResults = p;
            orientResults = q;
            if (n > 0) return true;
            MwLotPicks.sNone++;
            return false;
        }
        public static bool RoadOrig(IScriptProxy scriptHandle, Vector3 pos, FindPlaceOnRoadOption option, float distance,
                                    out Vector3[] posResults, out Quaternion[] orientResults)
        { posResults = null; orientResults = null; return false; }  // stub: receives EA's body
    }

    // H6 (wild animals: NPCAnimal.GetRandomLotToVisit, private, called by ChooseAndVisitNewRandomLot for raccoons, deer and the
    // other NPCAnimal roles): EA draws one lot over every lot, weight ScoreLot. The hook runs the inner body first (EA's, or
    // ts3fixes' wildlotskip hook, which re-draws a lot the animal could not reach) and keeps its pick when it stands in the
    // animal's slot; otherwise it draws again over the slot's lots with EA's ScoreLot weights. With W the total weight and
    // W_in the slot's, a slot lot x comes out with w_x/W + (W_out/W) * (w_x/W_in) = w_x/W_in: exactly EA's draw restricted
    // to the slot, and EA's own random sequence whenever the first pick is in the slot. No slot lot of weight > 0: the
    // first pick stays.
    public class MwAnimalVisitHook
    {
        public Lot VisitHook()
        {
            Lot first = VisitOrig();
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null || first == null || MwLotPicks.sScoreLot == null) return first;
            NPCAnimal a = (NPCAnimal)(object)this;
            Sim s = a.SimInRole;
            if (s == null) return first;
            MwLotPicks.sPicks++;
            Vector3 p = s.Position;
            if (MwLotPicks.Same(t, p.x, p.z, first)) return first;
            List<float> w = new List<float>();
            List<Lot> lots = new List<Lot>();
            float sum = 0f;
            object[] arg = new object[1];
            foreach (Lot l in LotManager.AllLotsWithoutCommonExceptions)
            {
                if (!MwLotPicks.Same(t, p.x, p.z, l)) continue;
                arg[0] = l;
                float x = (float)MwLotPicks.sScoreLot.Invoke(a, arg);   // virtual: Raccoon's override doubles lots with food out
                if (x <= 0f) continue;
                w.Add(x); lots.Add(l); sum += x;
            }
            if (lots.Count == 0) { MwLotPicks.sNone++; return first; }
            return RandomUtil.GetWeightedRandomObjectFromList(w, lots);
        }
        public Lot VisitOrig() { return null; }  // stub: receives EA's body (or ts3fixes' hook)
    }

    // H6: CreateCopAndRoute.Init draws parent.Station uniformly over every police station and does not read it again; the
    // cop takes the Sim there later (MakeArrest, GoToJail). A station outside the slot of the arrest place (the rabbit hole
    // the Sim is in, else the Sim) is drawn again uniformly over that slot's stations, so each comes out with 1/N_in: EA's
    // draw restricted to the slot. The kegger and teen-party busts store a station nothing reads; the bar brawl drops its draw.
    public class MwArrestHook
    {
        public void InitHook(SimArrestSituation parent)
        {
            InitOrig(parent);
            MwSameSlotCore.Table t = MwLotPicks.Live();
            if (t == null || parent == null || parent.Station == null) return;
            IGameObject at = parent.SimsLocation != null ? (IGameObject)parent.SimsLocation : parent.SimToArrest;
            if (at == null) return;
            MwLotPicks.sPicks++;
            Vector3 p = at.Position;
            if (InSlot(t, p, parent.Station)) return;
            List<IPoliceStation> inSlot = new List<IPoliceStation>();
            foreach (IPoliceStation x in Sims3.Gameplay.Queries.GetObjects<IPoliceStation>())
                if (InSlot(t, p, x)) inSlot.Add(x);
            if (inSlot.Count == 0) { MwLotPicks.sNone++; return; }
            parent.Station = RandomUtil.GetRandomObjectFromList(inSlot);
        }
        static bool InSlot(MwSameSlotCore.Table t, Vector3 p, IPoliceStation x)
        {
            Vector3 q = x.Position;
            return MwSameSlotCore.InSameSlot(t, p.x, p.z, q.x, q.z);
        }
        public void InitOrig(SimArrestSituation parent) { }  // stub: receives EA's body
    }

    // H6: ImprovedProtestSituation.ScheduleTodaysprotest (the daily NPC protest) draws the lot over the parks and the first
    // city hall, and the organizer over every instantiated, non-selectable adult who is not a service Sim, each over the
    // world. Inside that call only, Create gets an organizer from the lot's slot: kept when it already stands there, else
    // drawn again uniformly over the Sims of the same filter in that slot (1/N_in each: EA's draw restricted to the slot).
    // No such Sim: EA's organizer stays (lotPicksNone). Megaphone and Podium announcements (a protest the player starts)
    // and the debug trigger call Create directly and are untouched.
    public static class MwProtestHook
    {
        static bool sInSchedule;
        public static void ScheduleHook()
        {
            sInSchedule = true;
            try { ScheduleOrig(); } finally { sInSchedule = false; }
        }
        public static void ScheduleOrig() { }  // stub: receives EA's body
        public static ImprovedProtestSituation CreateHook(Sim organizer, Lot lot, DateAndTime toStart, int initialScore,
                                                          Sims3.SimIFace.Enums.ImprovedProtestSituationType protestType, Sims3.SimIFace.Enums.ImprovedProtestCauses cause)
        {
            MwSameSlotCore.Table t = sInSchedule ? MwLotPicks.Live() : null;
            // the world lot spans every slot (a City Hall placed as a world-lot piece; ts3fixes comboprotestlot moves such a
            // protest to the combo City Hall's lot inside CreateOrig): no reference, EA's organizer stays
            if (t != null && organizer != null && lot != null && !lot.IsWorldLot)
            {
                MwLotPicks.sPicks++;
                Vector3 c = lot.GetCenterPosition(), p = organizer.Position;
                if (!MwSameSlotCore.InSameSlot(t, c.x, c.z, p.x, p.z))
                {
                    List<Sim> inSlot = new List<Sim>();
                    foreach (SimDescription d in Household.AllSimsLivingInWorld())
                    {
                        Sim s = d.CreatedSim;
                        if (d.IsServicePerson || !d.YoungAdultOrAbove || s == null || s.IsSelectable) continue;   // EA's filter
                        Vector3 q = s.Position;
                        if (MwSameSlotCore.InSameSlot(t, c.x, c.z, q.x, q.z)) inSlot.Add(s);
                    }
                    if (inSlot.Count == 0) MwLotPicks.sNone++;
                    else organizer = RandomUtil.GetRandomObjectFromList(inSlot);
                }
            }
            return CreateOrig(organizer, lot, toStart, initialScore, protestType, cause);
        }
        public static ImprovedProtestSituation CreateOrig(Sim organizer, Lot lot, DateAndTime toStart, int initialScore,
                                                          Sims3.SimIFace.Enums.ImprovedProtestSituationType protestType, Sims3.SimIFace.Enums.ImprovedProtestCauses cause)
        { return null; }  // stub: receives EA's body
    }
}
