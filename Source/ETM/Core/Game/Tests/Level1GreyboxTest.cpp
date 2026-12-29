// Automation tests for the Level 1 and Level 2 greyboxes (T-0020, T-0027): the generated maps follow the bible's
// layout rules, and the game mode plays any arena map through the campaign flow.
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Level; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Bosses/Conductor/Conductor.h"
#include "Bosses/Gatebreaker/Gatebreaker.h"
#include "Combat/IntegrityComponent.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/ETMMenuPanel.h"
#include "Core/Game/ETMSandboxGameMode.h"
#include "Enemies/Archetypes/Shardling.h"
#include "Encounters/EncounterDirector.h"
#include "Encounters/Level2Signal.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "UI/HUDPresenterComponent.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Tests/AutomationCommon.h"

namespace
{
	const EAutomationTestFlags ETMLevelTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	const TCHAR* L1MapObject = TEXT("/Game/ETM/Maps/L1_Breach.L1_Breach");
	const TCHAR* L2MapObject = TEXT("/Game/ETM/Maps/L2_Junction.L2_Junction");
	const float Frame72 = 1.f / 72.f;

	/** Actors of a loaded (not playing) map are not registered: their root's relative transform is their world transform. */
	FTransform RootTransform(const AActor* Actor)
	{
		return Actor && Actor->GetRootComponent() ? Actor->GetRootComponent()->GetRelativeTransform() : FTransform::Identity;
	}

	/** Does the segment From -> To pass through this static mesh's bounding box? */
	bool SegmentHitsMesh(const AStaticMeshActor* Actor, const FVector& From, const FVector& To)
	{
		const UStaticMeshComponent* Comp = Actor->GetStaticMeshComponent();
		const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
		if (!Mesh) return false;
		const FTransform T = RootTransform(Actor);
		const FBox Local = Mesh->GetBoundingBox();
		const FVector A = T.InverseTransformPosition(From);
		const FVector B = T.InverseTransformPosition(To);
		FVector HitLocation, HitNormal;
		float HitTime = 0.f;
		return FMath::LineExtentBoxIntersection(Local, A, B, FVector::ZeroVector, HitLocation, HitNormal, HitTime);
	}
}

namespace
{
	/** What a layout check found in a map, for the level-specific checks that follow it. */
	struct FArenaLayout
	{
		FTransform Rig;
		FVector Eye = FVector::ZeroVector;
		FVector Objective = FVector::ZeroVector;
		TArray<AStaticMeshActor*> Meshes;

		/** Greybox meshes whose editor label starts with Prefix (labels come from the generator script). */
		TArray<AStaticMeshActor*> FindMeshes(const TCHAR* Prefix) const
		{
			TArray<AStaticMeshActor*> Found;
#if WITH_EDITOR
			for (AStaticMeshActor* M : Meshes) if (M->GetActorLabel(false).StartsWith(Prefix)) Found.Add(M);
#endif
			return Found;
		}
		/** World-space bounds of a greybox mesh. */
		static FBox Bounds(const AStaticMeshActor* Actor)
		{
			const UStaticMesh* Mesh = Actor->GetStaticMeshComponent()->GetStaticMesh();
			return Mesh ? Mesh->GetBoundingBox().TransformBy(RootTransform(Actor)) : FBox(ForceInit);
		}
		/** First greybox mesh on the line from the eye, or empty when it is clear. Ignore skips the target itself. */
		FString FirstBlocker(const FVector& To, const AStaticMeshActor* Ignore = nullptr) const
		{
			for (const AStaticMeshActor* Mesh : Meshes)
			{
				if (Mesh != Ignore && SegmentHitsMesh(Mesh, Eye, To)) return Mesh->GetName();
			}
			return FString();
		}
	};

	/**
	 * The rules every arena map follows (bible sections 9-10, P-22): one rig start, one objective in front of and
	 * below the rig in the centre lane, three separated lane entrances in front inside the aiming envelope,
	 * clear sight lines to all of them, one shadowless light.
	 */
	bool CheckArenaLayout(FAutomationTestBase& Test, const TCHAR* MapObject, const TCHAR* Generator, FArenaLayout& Out)
	{
		UWorld* Map = LoadObject<UWorld>(nullptr, MapObject);
		Test.TestNotNull(FString::Printf(TEXT("%s exists (%s)"), MapObject, Generator), Map);
		if (!Map || !Map->PersistentLevel) return false;

		TArray<APlayerStart*> Starts;
		TArray<AMissionObjective*> Objectives;
		TArray<AEncounterDirector*> Directors;
		int32 Lights = 0, ShadowLights = 0;
		Out.Meshes.Reset();
		for (AActor* Actor : Map->PersistentLevel->Actors)
		{
			if (!Actor) continue;
			if (APlayerStart* S = Cast<APlayerStart>(Actor)) Starts.Add(S);
			if (AMissionObjective* O = Cast<AMissionObjective>(Actor)) Objectives.Add(O);
			if (AEncounterDirector* D = Cast<AEncounterDirector>(Actor)) Directors.Add(D);
			// Decorations without collision (the sky dome, glow strips, T-0066) are not part of the layout.
			if (AStaticMeshActor* M = Cast<AStaticMeshActor>(Actor))
			{
				if (M->GetStaticMeshComponent()->GetCollisionEnabled() != ECollisionEnabled::NoCollision) Out.Meshes.Add(M);
			}
			if (ADirectionalLight* L = Cast<ADirectionalLight>(Actor))
			{
				++Lights;
				if (L->GetLightComponent()->CastShadows) ++ShadowLights;
			}
		}
		Test.TestEqual(TEXT("One rig start"), Starts.Num(), 1);
		Test.TestEqual(TEXT("One objective"), Objectives.Num(), 1);
		Test.TestEqual(TEXT("One encounter director"), Directors.Num(), 1);
		Test.TestTrue(TEXT("Greybox geometry present"), Out.Meshes.Num() > 30);
		Test.TestEqual(TEXT("One light"), Lights, 1);
		Test.TestEqual(TEXT("No shadow-casting lights (Quest baseline)"), ShadowLights, 0);
		if (Starts.Num() != 1 || Objectives.Num() != 1 || Directors.Num() != 1) return false;

		// The rig frame: the start's location and yaw. The eye is the rig's design eye above it.
		Out.Rig = RootTransform(Starts[0]);
		Out.Eye = Out.Rig.TransformPosition(GetDefault<AXRSeatedRigPawn>()->DesignEyeLocation);
		Out.Objective = RootTransform(Objectives[0]).GetLocation();
		const FTransform& Rig = Out.Rig;
		const auto InRig = [&Rig](const FVector& World) { return Rig.InverseTransformPosition(World); };
		const auto YawOf = [](const FVector& Local) { return FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X)); };

		// P-22: the objective is in front of and below the rig, in the centre lane.
		const FVector Equipment = InRig(Out.Objective);
		Test.TestTrue(TEXT("P-22: objective in front"), Equipment.X > 150.f);
		Test.TestTrue(TEXT("P-22: objective in the centre lane"), FMath::Abs(YawOf(Equipment)) < 10.f);
		Test.TestTrue(TEXT("P-22: objective below the eye"), Out.Objective.Z + 100.f < Out.Eye.Z);

		// Three lane entrances, all in front, inside the cannons' +/-65 degree envelope, and well apart.
		TArray<FVector> Entrances;
		for (const TObjectPtr<AActor>& Entrance : Directors[0]->Entrances)
		{
			Test.TestNotNull(TEXT("Entrance set"), Entrance.Get());
			if (Entrance) Entrances.Add(RootTransform(Entrance).GetLocation());
		}
		Test.TestEqual(TEXT("Three entrances (left, centre, right)"), Entrances.Num(), 3);
		TArray<float> Yaws;
		for (int32 i = 0; i < Entrances.Num(); ++i)
		{
			const FVector Local = InRig(Entrances[i]);
			const float Yaw = YawOf(Local);
			Yaws.Add(Yaw);
			Test.TestTrue(FString::Printf(TEXT("Entrance %d is in front (nothing essential behind)"), i), Local.X > 500.f);
			Test.TestTrue(FString::Printf(TEXT("Entrance %d inside the aiming envelope (yaw %.0f)"), i, Yaw), FMath::Abs(Yaw) <= 60.f);
			Test.TestTrue(FString::Printf(TEXT("Entrance %d within 25 m"), i), Local.Size2D() < 2500.f);
		}
		if (Yaws.Num() == 3)
		{
			Yaws.Sort();
			Test.TestTrue(TEXT("Lanes separated for independent aiming (25 degrees or more)"), Yaws[1] - Yaws[0] >= 25.f && Yaws[2] - Yaws[1] >= 25.f);
			Test.TestTrue(TEXT("Left, centre and right"), Yaws[0] < -20.f && FMath::Abs(Yaws[1]) < 10.f && Yaws[2] > 20.f);
		}

		// Readable entrances: a clear line from the eye to each one (1 m above it) and to the objective.
		TArray<FVector> Targets;
		for (const FVector& E : Entrances) Targets.Add(E + FVector(0.f, 0.f, 100.f));
		Targets.Add(Out.Objective + FVector(0.f, 0.f, 100.f));
		for (int32 i = 0; i < Targets.Num(); ++i)
		{
			const FString Blocker = Out.FirstBlocker(Targets[i]);
			Test.TestTrue(FString::Printf(TEXT("Clear sight line to target %d (blocked by '%s')"), i, *Blocker), Blocker.IsEmpty());
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMLevel1LayoutTest, "ETM.Level1.GreyboxLayout", ETMLevelTestFlags)
bool FETMLevel1LayoutTest::RunTest(const FString&)
{
	FArenaLayout Layout;
	return CheckArenaLayout(*this, L1MapObject, TEXT("Tools/LevelGen/make_l1_greybox.py"), Layout);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMLevel2LayoutTest, "ETM.Level2.GreyboxLayout", ETMLevelTestFlags)
bool FETMLevel2LayoutTest::RunTest(const FString&)
{
	FArenaLayout Layout;
	if (!CheckArenaLayout(*this, L2MapObject, TEXT("Tools/LevelGen/make_l2_greybox.py"), Layout)) return false;
	const auto InRig = [&Layout](const FVector& World) { return Layout.Rig.InverseTransformPosition(World); };

	// Bible section 10: the power junction is in the lower foreground.
	TestTrue(TEXT("Junction in the foreground (within 6 m)"), InRig(Layout.Objective).Size2D() < 600.f);

	// "Train movement visible beyond safety barrier": carriages on the far side of the barrier, taller than it,
	// and the eye can see the upper part of each one over it.
	const TArray<AStaticMeshActor*> Barrier = Layout.FindMeshes(TEXT("SafetyBarrier_Rail"));
	const TArray<AStaticMeshActor*> Carriages = Layout.FindMeshes(TEXT("Train_Carriage"));
	TestEqual(TEXT("One barrier rail"), Barrier.Num(), 1);
	TestTrue(TEXT("Train carriages present"), Carriages.Num() >= 3);
	if (Barrier.Num() != 1) return false;
	const FBox BarrierBox = FArenaLayout::Bounds(Barrier[0]);
	const float BarrierSide = InRig(BarrierBox.GetCenter()).Y;
	TestTrue(TEXT("Barrier on the left"), BarrierSide < -500.f);
	for (const AStaticMeshActor* Carriage : Carriages)
	{
		const FBox Box = FArenaLayout::Bounds(Carriage);
		const FVector Local = InRig(Box.GetCenter());
		TestTrue(FString::Printf(TEXT("%s beyond the barrier"), *Carriage->GetName()), Local.Y < BarrierSide);
		TestTrue(FString::Printf(TEXT("%s in front"), *Carriage->GetName()), Local.X > 0.f);
		TestTrue(FString::Printf(TEXT("%s taller than the barrier"), *Carriage->GetName()), Box.Max.Z > BarrierBox.Max.Z + 100.f);
		const FVector Upper(Box.GetCenter().X, Box.GetCenter().Y, Box.Max.Z - 40.f);
		const FString Blocker = Layout.FirstBlocker(Upper, Carriage);
		TestTrue(FString::Printf(TEXT("%s visible from the seat (blocked by '%s')"), *Carriage->GetName(), *Blocker), Blocker.IsEmpty());
	}

	// The Conductor hangs in the relay shaft, straight ahead and visible.
	const TArray<AStaticMeshActor*> Conductor = Layout.FindMeshes(TEXT("Conductor_Silhouette"));
	TestEqual(TEXT("Conductor silhouette present"), Conductor.Num(), 1);
	if (Conductor.Num() == 1)
	{
		const FBox Box = FArenaLayout::Bounds(Conductor[0]);
		TestTrue(TEXT("Conductor in the centre lane"), FMath::Abs(InRig(Box.GetCenter()).Y) < 200.f);
		const FString Blocker = Layout.FirstBlocker(Box.GetCenter(), Conductor[0]);
		TestTrue(FString::Printf(TEXT("Conductor visible from the seat (blocked by '%s')"), *Blocker), Blocker.IsEmpty());
		// T-0028: the sleeping shape gives way to the boss, which comes from the same place.
		const AConductor* Boss = GetDefault<AConductor>();
		const FTransform Fight(FRotator(0.f, 180.f, 0.f), FVector(2400.f, 0.f, Boss->EntranceHeight));
		TestTrue(TEXT("The boss starts where it slept"), Fight.TransformPosition(Boss->ArrivalOffset).Equals(Box.GetCenter(), 5.f));
		for (const AStaticMeshActor* Shape : Layout.FindMeshes(TEXT("Conductor_"))) TestTrue(TEXT("Hidden when it wakes"), Shape->ActorHasTag(Boss->SilhouetteTag));
		for (int32 i = 0; i < AConductor::PairCount * 2; ++i)
		{
			const FString Hidden = Layout.FirstBlocker(Fight.TransformPosition(AConductor::GetNodeLocation(i / 2, i % 2 == 0)));
			TestTrue(FString::Printf(TEXT("Node %d of pair %d visible from the seat (blocked by '%s')"), i % 2, i / 2, *Hidden), Hidden.IsEmpty());
		}
	}

	// Nothing hides a bomber where the level hangs it (T-0029).
	for (int32 i = 0; i < ETMLevel2::HoverCount; ++i)
	{
		const FString Hidden = Layout.FirstBlocker(Layout.Rig.TransformPosition(ETMLevel2::BomberHover(i)));
		TestTrue(FString::Printf(TEXT("Bomber %d visible from the seat (blocked by '%s')"), i, *Hidden), Hidden.IsEmpty());
	}

	// The campaign plays this map as Level 2.
	TestEqual(TEXT("Level 2 is the greybox map"), GetDefault<UETMCampaignFlow>()->LevelMaps[1], FString(TEXT("/Game/ETM/Maps/L2_Junction")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMArenaModeTest, "ETM.Level1.ArenaModePlaysTheMap", ETMLevelTestFlags)
bool FETMArenaModeTest::RunTest(const FString&)
{
	// A small arena built by hand in a test world: start, objective, director with entrances, one light.
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	AETMSandboxGameMode* Mode = World->GetAuthGameMode<AETMSandboxGameMode>();
	if (!Mode) { AddError(TEXT("No sandbox game mode")); return false; }

	World->SpawnActor<APlayerStart>(FVector(0.f, 0.f, 120.f), FRotator::ZeroRotator);
	World->SpawnActor<AMissionObjective>(FVector(350.f, 0.f, 0.f), FRotator::ZeroRotator);
	AEncounterDirector* Director = World->SpawnActor<AEncounterDirector>();
	for (const float Yaw : { -35.f, 0.f, 35.f })
	{
		Director->Entrances.Add(World->SpawnActor<ATargetPoint>(FRotator(0.f, Yaw, 0.f).RotateVector(FVector(1800.f, 0.f, 0.f)), FRotator(0.f, Yaw + 180.f, 0.f)));
	}
	ADirectionalLight* Light = World->SpawnActor<ADirectionalLight>();
	Light->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Light->GetLightComponent()->SetIntensity(4.f);
	AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector(500.f, 500.f, 0.f), FRotator(0.f, 90.f, 0.f));
	World->GetSubsystem<UMissionStateSubsystem>()->RegisterRig(Rig->RigIntegrity, Rig->Defense);

	// The flow is in Level 1, as after START CAMPAIGN.
	UETMCampaignFlow* Flow = NewObject<UETMCampaignFlow>();
	TestEqual(TEXT("Level 1 is the greybox map"), Flow->LevelMaps[0], FString(TEXT("/Game/ETM/Maps/L1_Breach")));
	Flow->Loader = [Flow](const FString&) { Flow->NotifyWorldReady(nullptr); };
	Flow->StartCampaign();
	for (float T = 0.f; T < 2.f; T += Frame72) Flow->Tick(Frame72);
	TestEqual(TEXT("In Level 1"), Flow->GetStage(), EETMFlowStage::Level);

	Mode->SetFlow(Flow);
	TestTrue(TEXT("The map is an arena"), Mode->HasArena());
	TestFalse(TEXT("Not the Entry map: no generated range"), Mode->ShouldBuildSandbox());
	Mode->SetupArena();
	TestTrue(TEXT("Arena mode"), Mode->IsArena());
	TestTrue(TEXT("Rig placed on the map's start"), Rig->GetActorLocation().Equals(FVector(0.f, 0.f, 120.f), 0.1f) && Rig->GetActorRotation().IsNearlyZero(0.01f));
	TestTrue(TEXT("The map's director is used"), Mode->GetSandboxDirector() == Director);
	TestEqual(TEXT("The schedule from code while the map has none"), Director->Phases.Num(), AETMSandboxGameMode::MakeLevelPhases(0).Num());
	TestEqual(TEXT("Encounter running"), Director->GetState(), EEncounterState::Running);
	TestTrue(TEXT("Fades use the map's light at its own intensity"), FMath::IsNearlyEqual(Mode->GetCurrentLightIntensity(), 4.f));
	TestTrue(TEXT("Nothing generated: the map is used as it is"), Mode->GetSandboxActors().Num() == 0);

	Director->CompletePhase(); // the weapons check
	for (float T = 0.f; T < 60.f && Director->GetLiveCount() == 0; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestTrue(TEXT("Enemies arrive"), Director->GetLiveCount() > 0);
	Director->OnEncounterComplete.Broadcast();
	TestEqual(TEXT("Completing the arena reports to the flow"), Flow->GetStage(), EETMFlowStage::LevelResults);
	TestNotNull(TEXT("Results panel in the arena"), Mode->GetPanel());
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMLevel1BossTest, "ETM.Level1.GatebreakerEndsTheLevel", ETMLevelTestFlags)
bool FETMLevel1BossTest::RunTest(const FString&)
{
	// T-0074: clear Level 1's waves, meet the Gatebreaker at the centre entrance, fail once, beat it, see the results.
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	AETMSandboxGameMode* Mode = World->GetAuthGameMode<AETMSandboxGameMode>();
	if (!Mode) { AddError(TEXT("No sandbox game mode")); return false; }
	World->SpawnActor<APlayerStart>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	World->SpawnActor<AMissionObjective>(FVector(350.f, 0.f, 0.f), FRotator::ZeroRotator);
	AEncounterDirector* Director = World->SpawnActor<AEncounterDirector>();
	for (const float Yaw : { -35.f, 0.f, 35.f })
	{
		Director->Entrances.Add(World->SpawnActor<ATargetPoint>(FRotator(0.f, Yaw, 0.f).RotateVector(FVector(2300.f, 0.f, 0.f)), FRotator(0.f, Yaw + 180.f, 0.f)));
	}
	AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	UMissionStateSubsystem* Mission = World->GetSubsystem<UMissionStateSubsystem>();
	Mission->RegisterRig(Rig->RigIntegrity, Rig->Defense);
	UETMCampaignFlow* Flow = NewObject<UETMCampaignFlow>();
	Flow->Loader = [Flow](const FString&) { Flow->NotifyWorldReady(nullptr); };
	Flow->StartCampaign();
	for (float T = 0.f; T < 2.f; T += Frame72) Flow->Tick(Frame72);
	Mode->SetFlow(Flow);
	Mode->SetupArena();

	AGatebreaker* Boss = Cast<AGatebreaker>(Mode->GetBoss());
	TestNotNull(TEXT("Level 1 has a boss"), Boss);
	if (!Boss) return false;
	TestFalse(TEXT("The boss waits, out of play, during the waves"), Boss->IsActive());

	// Clear the waves as they come.
	const int32 BossPhase = Director->Phases.IndexOfByPredicate([](const FEncounterPhase& P) { return P.bBossPhase; });
	Director->CompletePhase(); // the weapons check
	for (float T = 0.f; T < 400.f && Director->GetPhaseIndex() < BossPhase; T += Frame72)
	{
		Wrapper.TickTestWorld(Frame72);
		for (AEnemyBase* Enemy : Director->GetLiveEnemies()) Enemy->Kill();
	}
	TestEqual(TEXT("The waves lead to the boss phase"), Director->GetPhaseIndex(), BossPhase);
	TestTrue(TEXT("The boss comes into play"), Boss->IsActive());
	TestTrue(TEXT("At the centre entrance"), Boss->GetActorLocation().Equals(FVector(2300.f, 0.f, 0.f), 1.f));
	TestTrue(TEXT("Facing the rig"), Boss->GetActorForwardVector().X < -0.99f);
	TestEqual(TEXT("Not complete until it dies"), Flow->GetStage(), EETMFlowStage::Level);

	// Failing here retries the boss, not the waves.
	Rig->RigIntegrity->ApplyIntegrityDamage(10000.f);
	for (float T = 0.f; T < Mode->FailurePanelSeconds + 1.f; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestTrue(TEXT("RETRY"), Mode->GetPanel() && Mode->GetPanel()->Press(TEXT("Retry")));
	for (int32 i = 0; i < 3; ++i) Wrapper.TickTestWorld(Frame72);
	TestEqual(TEXT("Retry starts at the boss"), Director->GetPhaseIndex(), BossPhase);
	TestTrue(TEXT("The boss is back"), Boss->IsActive() && Director->GetState() == EEncounterState::Running);

	// Adds arrive; the boss's death ends the level and takes them with it.
	for (float T = 0.f; T < 20.f && Director->GetLiveCount() == 0; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestTrue(TEXT("Adds support the boss"), Director->GetLiveCount() > 0 && Director->GetLiveCount() <= 3);
	Boss->Kill();
	for (float T = 0.f; T < 4.f; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestNull(TEXT("The results wait while he explodes and the railway gets its power"), Mode->GetPanel());
	TestEqual(TEXT("No adds left"), Director->GetLiveCount(), 0);
	for (float T = 0.f; T < 40.f && Flow->GetStage() == EETMFlowStage::Level; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestEqual(TEXT("Then Level 1 is complete"), Flow->GetStage(), EETMFlowStage::LevelResults);
	TestNotNull(TEXT("And the results appear"), Mode->GetPanel());
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMLevel2BossTest, "ETM.Level2.ConductorEndsTheCampaign", ETMLevelTestFlags)
bool FETMLevel2BossTest::RunTest(const FString&)
{
	// T-0028: clear Level 2's waves, meet the Conductor over the centre entrance, fail once, beat it, see the ending.
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	AETMSandboxGameMode* Mode = World->GetAuthGameMode<AETMSandboxGameMode>();
	if (!Mode) { AddError(TEXT("No sandbox game mode")); return false; }
	World->SpawnActor<APlayerStart>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	World->SpawnActor<AMissionObjective>(FVector(350.f, 0.f, 0.f), FRotator::ZeroRotator);
	AEncounterDirector* Director = World->SpawnActor<AEncounterDirector>();
	for (const float Yaw : { -35.f, 0.f, 35.f })
	{
		Director->Entrances.Add(World->SpawnActor<ATargetPoint>(FRotator(0.f, Yaw, 0.f).RotateVector(FVector(2400.f, 0.f, 0.f)), FRotator(0.f, Yaw + 180.f, 0.f)));
	}
	AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	World->GetSubsystem<UMissionStateSubsystem>()->RegisterRig(Rig->RigIntegrity, Rig->Defense);
	UETMCampaignFlow* Flow = NewObject<UETMCampaignFlow>();
	Flow->Loader = [Flow](const FString&) { Flow->NotifyWorldReady(nullptr); };
	const auto RunFlow = [Flow] { for (float T = 0.f; T < 3.f; T += Frame72) Flow->Tick(Frame72); };
	Flow->StartCampaign();
	RunFlow();
	Flow->NotifyLevelComplete(nullptr);
	Flow->Continue();
	RunFlow();
	TestEqual(TEXT("In Level 2"), Flow->GetLevelIndex(), 1);
	Mode->SetFlow(Flow);
	Mode->SetupArena();

	AConductor* Boss = Cast<AConductor>(Mode->GetBoss());
	TestNotNull(TEXT("Level 2's boss is the Conductor"), Boss);
	if (!Boss) return false;
	TestFalse(TEXT("It waits, out of play, during the waves"), Boss->IsActive());
	const int32 BossPhase = Director->Phases.IndexOfByPredicate([](const FEncounterPhase& P) { return P.bBossPhase; });
	int32 Adds = 0;
	for (const FEncounterSpawnGroup& G : Director->Phases[BossPhase].Groups) Adds += G.Count;
	TestEqual(TEXT("Four drones and up to 12 reinforcements"), Adds, 16);
	for (float T = 0.f; T < 400.f && Director->GetPhaseIndex() < BossPhase; T += Frame72)
	{
		Wrapper.TickTestWorld(Frame72);
		for (AEnemyBase* Enemy : Director->GetLiveEnemies()) Enemy->Kill();
	}
	TestTrue(TEXT("The waves lead to the boss"), Director->GetPhaseIndex() == BossPhase && Boss->IsActive());

	Rig->RigIntegrity->ApplyIntegrityDamage(10000.f);
	for (float T = 0.f; T < Mode->FailurePanelSeconds + 1.f; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestTrue(TEXT("RETRY"), Mode->GetPanel() && Mode->GetPanel()->Press(TEXT("Retry")));
	for (int32 i = 0; i < 3; ++i) Wrapper.TickTestWorld(Frame72);
	TestTrue(TEXT("Retry starts at the boss"), Director->GetPhaseIndex() == BossPhase && Boss->IsActive() && Director->GetState() == EEncounterState::Running);
	for (float T = 0.f; T < 5.f && !Boss->HasOpenTarget(); T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestTrue(TEXT("Hanging over the centre entrance"), Boss->GetActorLocation().Equals(FVector(2400.f, 0.f, 650.f), 1.f));

	// The HUD marks both nodes, with no countdown until one is broken.
	Wrapper.TickTestWorld(Frame72);
	TestEqual(TEXT("Two targets marked"), Rig->HUD->GetShownBossMarkerCount(), 2);
	FVector At;
	FString Text;
	TestTrue(TEXT("Marked open"), Rig->HUD->GetBossMarker(0, At, Text) && Text == TEXT("[ OPEN ]"));

	for (float T = 0.f; T < 20.f && Director->GetLiveCount() == 0; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestTrue(TEXT("Adds support it"), Director->GetLiveCount() > 0 && Director->GetLiveCount() <= 4);
	Boss->Kill();
	for (float T = 0.f; T < 4.f; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestNull(TEXT("The ending waits while it falls"), Mode->GetPanel());
	TestEqual(TEXT("No adds left"), Director->GetLiveCount(), 0);
	for (float T = 0.f; T < 20.f && Flow->GetStage() == EETMFlowStage::Level; T += Frame72) Wrapper.TickTestWorld(Frame72);
	TestEqual(TEXT("Then the ending"), Flow->GetStage(), EETMFlowStage::Ending);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMGroundFollowTest, "ETM.Level1.EnemiesClimbOverLowCover", ETMLevelTestFlags)
bool FETMGroundFollowTest::RunTest(const FString&)
{
	// Owner headset test: Shardlings walked straight through the pipe cover. A floor, a pipe lying across the
	// lane, and a Shardling walking over it to the objective.
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	const auto Shape = [World](const TCHAR* Name, const FVector& At, const FVector& Size, const FRotator& Rot)
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(At, Rot);
		Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Actor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Name, Name)));
		Actor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
		Actor->SetActorScale3D(Size / 100.f);
		return Actor;
	};
	Shape(TEXT("Cube"), FVector(500.f, 0.f, -5.f), FVector(4000.f, 1000.f, 10.f), FRotator::ZeroRotator);
	Shape(TEXT("Cylinder"), FVector(600.f, 0.f, 30.f), FVector(60.f, 60.f, 420.f), FRotator(0.f, 0.f, 90.f)); // pipe across the lane, top at 60

	AMissionObjective* Objective = World->SpawnActor<AMissionObjective>(FVector(1400.f, 0.f, 0.f), FRotator::ZeroRotator);
	World->GetSubsystem<UMissionStateSubsystem>()->RegisterObjective(Objective);
	AShardling* Shardling = World->SpawnActor<AShardling>(FVector(-500.f, 0.f, 0.f), FRotator::ZeroRotator);
	Shardling->Activate(FTransform(FVector(0.f, 0.f, 0.f)));

	float ZOverPipe = -1.f, MaxZ = 0.f;
	for (float T = 0.f; T < 20.f && Shardling->GetState() != EEnemyState::Attacking; T += Frame72)
	{
		Shardling->SimulateStep(Frame72);
		const FVector At = Shardling->GetActorLocation();
		if (FMath::Abs(At.X - 600.f) < 10.f) ZOverPipe = At.Z;
		MaxZ = FMath::Max(MaxZ, At.Z);
	}
	TestTrue(TEXT("Reached the objective"), Shardling->GetActorLocation().X > 1000.f);
	TestTrue(FString::Printf(TEXT("On top of the pipe while crossing it (z %.0f)"), ZOverPipe), ZOverPipe >= 50.f);
	TestTrue(FString::Printf(TEXT("Back on the floor after it (z %.1f)"), Shardling->GetActorLocation().Z), FMath::Abs(Shardling->GetActorLocation().Z) < 1.f);
	TestTrue(TEXT("Did not fly off"), MaxZ < 100.f);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
