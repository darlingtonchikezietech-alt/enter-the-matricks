// Level 2's schedule against the bible's storyboard, the train's 90% cap, and a play through it (T-0029).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Level2; Quit" -unattended -nullrhi
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Encounters/Level2Signal.h"
#include "Bosses/Conductor/Conductor.h"
#include "Combat/IntegrityComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Game/ETMSandboxGameMode.h"
#include "Dialogue/DialogueModel.h"
#include "Encounters/EncounterDirector.h"
#include "Enemies/Archetypes/Bulwark.h"
#include "Enemies/Archetypes/CradleBomber.h"
#include "Enemies/Archetypes/LanceWalker.h"
#include "Enemies/Archetypes/NeedleDrone.h"
#include "Enemies/Archetypes/Shardling.h"
#include "Enemies/Archetypes/Siphon.h"
#include "Engine/Level.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "Weapons/CannonAimModel.h"
#include "Tests/AutomationCommon.h"

namespace
{
	const EAutomationTestFlags ETMSignalTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	constexpr int32 Midpoint = 2, BossPhase = 3, ExitPhase = 4;

	struct FSignalRow { float Slot; int32 MaxActive, Shardlings, Drones, Bulwarks, Siphons, Lances, Bombers; };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSignalScheduleTest, "ETM.Level2.ScheduleMatchesStoryboard", ETMSignalTestFlags)
bool FETMSignalScheduleTest::RunTest(const FString&)
{
	// Bible section 10, row by row, with six more Cradle Bombers (owner, 29 Dec 2026). The arrival is part of the first row, and the Conductor's three rows are one phase.
	const FSignalRow Rows[] = {
		{ 120.f, 7, 8, 0, 0, 6, 0, 0 }, { 90.f, 7, 0, 4, 2, 0, 0, 8 }, { 90.f, 8, 6, 0, 0, 2, 3, 2 },
		{ 270.f, 4, 8, 4, 0, 4, 0, 0 }, { 30.f, 0, 0, 0, 0, 0, 0, 0 },
	};
	const TArray<FEncounterPhase> Phases = ETMLevel2::MakeSchedule();
	if (!TestEqual(TEXT("Phases"), Phases.Num(), static_cast<int32>(UE_ARRAY_COUNT(Rows)))) return false;
	int32 Waves = 0, Reinforcements = 0;
	float Length = 0.f;
	for (int32 i = 0; i < Phases.Num(); ++i)
	{
		const FEncounterPhase& P = Phases[i];
		const FString Name = P.Name.ToString();
		TMap<UClass*, int32> Count;
		for (const FEncounterSpawnGroup& G : P.Groups)
		{
			Count.FindOrAdd(G.EnemyClass) += G.Count;
			// The storyboard's count includes the drones that open the boss fight.
			if (!P.bBossPhase || G.EnemyClass == ANeedleDrone::StaticClass()) Waves += G.Count; else Reinforcements += G.Count;
		}
		if (P.Name != ETMLevel2::ExitPhase) TestTrue(Name + TEXT(": moves on when cleared"), P.bNoMinimumTime);
		if (P.Groups.Num() > 0 && !P.bBossPhase) TestEqual(Name + TEXT(": quiet at most"), P.MaxQuietSeconds, 1.f);
		Length += P.SlotSeconds;
		TestEqual(Name + TEXT(": slot"), P.SlotSeconds, Rows[i].Slot);
		if (Rows[i].MaxActive > 0) TestEqual(Name + TEXT(": maximum active"), P.MaxActive, Rows[i].MaxActive);
		TestEqual(Name + TEXT(": Shardlings"), Count.FindRef(AShardling::StaticClass()), Rows[i].Shardlings);
		TestEqual(Name + TEXT(": Needle Drones"), Count.FindRef(ANeedleDrone::StaticClass()), Rows[i].Drones);
		TestEqual(Name + TEXT(": Bulwarks"), Count.FindRef(ABulwark::StaticClass()), Rows[i].Bulwarks);
		TestEqual(Name + TEXT(": Siphons"), Count.FindRef(ASiphon::StaticClass()), Rows[i].Siphons);
		TestEqual(Name + TEXT(": Lance Walkers"), Count.FindRef(ALanceWalker::StaticClass()), Rows[i].Lances);
		TestEqual(Name + TEXT(": Cradle Bombers"), Count.FindRef(ACradleBomber::StaticClass()), Rows[i].Bombers);
		if (!P.StartLine.IsNone()) TestNotNull(Name + TEXT(": its line exists"), ETMDialogue::Find(P.StartLine));
	}
	TestEqual(TEXT("39 enemies and six more bombers"), Waves, 45);
	TestEqual(TEXT("Up to 12 reinforcements"), Reinforcements, 12);
	TestEqual(TEXT("Ten minutes on the storyboard"), Length, 600.f);
	TestTrue(TEXT("Start"), Phases[0].bCheckpointOnStart);
	TestTrue(TEXT("Midpoint, with 60 repaired"), Phases[Midpoint].bCheckpointOnStart && Phases[Midpoint].RigRepairOnStart == 60.f);
	TestTrue(TEXT("Boss"), Phases[BossPhase].bBossPhase && Phases[BossPhase].bBossCheckpoint && Phases[BossPhase].bCheckpointOnStart);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMTrainProgressTest, "ETM.Level2.TrainWaitsForTheBoss", ETMSignalTestFlags)
bool FETMTrainProgressTest::RunTest(const FString&)
{
	const TArray<FEncounterPhase> Phases = ETMLevel2::MakeSchedule();
	const auto At = [&Phases](int32 Phase, float Fraction) { return ETMLevel2::TrainProgress(Phases, Phase, Fraction); };
	float Before = -1.f;
	for (int32 i = 0; i < Phases.Num(); ++i)
	{
		for (float F = 0.f; F <= 1.f; F += 0.1f)
		{
			TestTrue(TEXT("Only goes up"), At(i, F) >= Before);
			Before = At(i, F);
		}
	}
	TestEqual(TEXT("Starts at the platform"), At(0, 0.f), 0.f);
	TestTrue(TEXT("Mara: half the carriages are clear"), FMath::IsNearlyEqual(At(Midpoint, 0.f), 0.5f, 0.0001f));
	TestTrue(TEXT("P-14: 90% while the core stands"), FMath::IsNearlyEqual(At(BossPhase, 1000.f), 0.9f, 0.0001f));
	TestTrue(TEXT("Full at the end"), FMath::IsNearlyEqual(At(ExitPhase, 1.f), 1.f, 0.0001f));

	const int32 Last = ETMLevel2::CarriageCount - 1;
	TestEqual(TEXT("The first is out after the first wave"), ETMLevel2::CarriageTravel(0, At(1, 0.f)), 1.f);
	TestEqual(TEXT("The last waits for the boss phase"), ETMLevel2::CarriageTravel(Last, At(BossPhase, 0.f)), 0.f);
	TestTrue(TEXT("It nears the tunnel during the fight, no further"), FMath::IsNearlyEqual(ETMLevel2::CarriageTravel(Last, At(BossPhase, 1.f)), 0.6f, 0.001f));

	// Bombers hang where a seated player can see them and reach them with either cannon.
	const ETMCannon::FAimLimits Limits;
	for (int32 i = 0; i < ETMLevel2::HoverCount; ++i)
	{
		const FVector Place = ETMLevel2::BomberHover(i);
		const FRotator Aim = (Place - FVector(0.f, 0.f, 100.f)).Rotation();
		TestTrue(FString::Printf(TEXT("Bomber %d ahead and not high (yaw %.0f, pitch %.0f)"), i, Aim.Yaw, Aim.Pitch), FMath::Abs(Aim.Yaw) < 30.f && Aim.Pitch > 5.f && Aim.Pitch < 30.f && Aim.Pitch < Limits.PitchMaxDeg);
		for (int32 j = 0; j < i; ++j) TestTrue(TEXT("Apart from the others"), FVector::Dist(Place, ETMLevel2::BomberHover(j)) > 250.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSignalPlayTest, "ETM.Level2.WavesTrainBossExit", ETMSignalTestFlags)
bool FETMSignalPlayTest::RunTest(const FString&)
{
	const float Dt = 1.f / 72.f;
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	AETMSandboxGameMode* Mode = World->GetAuthGameMode<AETMSandboxGameMode>();
	if (!Mode) { AddError(TEXT("No sandbox game mode")); return false; }
	World->SpawnActor<APlayerStart>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	AMissionObjective* Junction = World->SpawnActor<AMissionObjective>(FVector(350.f, 0.f, 0.f), FRotator::ZeroRotator);
	AEncounterDirector* Director = World->SpawnActor<AEncounterDirector>();
	for (const float Yaw : { -35.f, 0.f, 35.f })
	{
		Director->Entrances.Add(World->SpawnActor<ATargetPoint>(FRotator(0.f, Yaw, 0.f).RotateVector(FVector(2300.f, 0.f, 0.f)), FRotator(0.f, Yaw + 180.f, 0.f)));
	}
	// A bare train: one mesh per carriage, a tunnel, eight lamps and the junction's glow.
	const auto Prop = [World](const FVector& At, FName Tag)
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator);
		Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Actor->Tags.Add(Tag);
		return Actor;
	};
	AStaticMeshActor* Carriages[ETMLevel2::CarriageCount];
	for (int32 i = 0; i < ETMLevel2::CarriageCount; ++i) Carriages[i] = Prop(FVector(2400.f - 680.f * i, -1680.f, 200.f), ETMLevel2::CarriageTag(i));
	for (int32 i = 0; i < 8; ++i) Prop(FVector(400.f + 280.f * i, -1860.f, 620.f), ETMLevel2::CounterTag);
	const float TunnelX = Prop(FVector(2780.f, -1680.f, 220.f), ETMLevel2::TunnelTag)->GetActorLocation().X;
	Prop(FVector(350.f, 0.f, 92.f), ETMLevel2::JunctionGlowTag);

	AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	World->GetSubsystem<UMissionStateSubsystem>()->RegisterRig(Rig->RigIntegrity, Rig->Defense);
	UETMCampaignFlow* Flow = NewObject<UETMCampaignFlow>();
	Flow->Loader = [Flow](const FString&) { Flow->NotifyWorldReady(nullptr); };
	const auto RunFlow = [Flow, Dt] { for (float T = 0.f; T < 3.f; T += Dt) Flow->Tick(Dt); };
	Flow->StartCampaign();
	RunFlow();
	Flow->NotifyLevelComplete(nullptr);
	Flow->Continue();
	RunFlow();
	Mode->SetFlow(Flow);
	Mode->SetupArena();
	ALevel2Signal* Level = Mode->GetLevel2();
	if (!TestNotNull(TEXT("Level 2's script is running"), Level)) return false;
	const auto Step = [&](float Seconds) { for (float T = 0.f; T < Seconds; T += Dt) Wrapper.TickTestWorld(Dt); };

	// A Siphon on the junction turns its glow to the alarm colour until the cable is cut.
	for (float T = 0.f; T < 60.f && !Level->IsJunctionAlarmed(); T += Dt)
	{
		Wrapper.TickTestWorld(Dt);
		for (AEnemyBase* Enemy : Director->GetLiveEnemies()) if (!Enemy->IsA<ASiphon>()) Enemy->Kill();
	}
	TestTrue(TEXT("Drained: alarm"), Level->IsJunctionAlarmed());
	for (AEnemyBase* Enemy : Director->GetLiveEnemies()) Enemy->Kill();
	Step(0.1f);
	TestFalse(TEXT("Cut: calm"), Level->IsJunctionAlarmed());

	int32 Most = 0, AtRig = 0, AtJunction = 0;
	float Quiet = 0.f, LongestQuiet = 0.f;
	TSet<const AEnemyBase*> Bombers;
	while (Director->GetMissionTime() < 600.f && Director->GetPhaseIndex() < BossPhase)
	{
		// Arrive at the boss nearly dead.
		if (Director->GetPhaseIndex() == Midpoint && Rig->RigIntegrity->GetCurrent() > 40.f) Rig->RigIntegrity->ApplyIntegrityDamage(Rig->RigIntegrity->GetCurrent() - 40.f);
		Wrapper.TickTestWorld(Dt);
		Most = FMath::Max(Most, Director->GetLiveCount());
		Quiet = Director->GetLiveCount() == 0 ? Quiet + Dt : 0.f;
		LongestQuiet = FMath::Max(LongestQuiet, Quiet);
		for (AEnemyBase* Enemy : Director->GetLiveEnemies())
		{
			ACradleBomber* Bomber = Cast<ACradleBomber>(Enemy);
			if (Bomber && Bomber->GetTimeInState() < 0.1f && Bomber->GetState() == EEnemyState::Approaching && !Bombers.Contains(Bomber))
			{
				Bombers.Add(Bomber);
				if (Bomber->GetTarget() == Rig) ++AtRig;
				if (Bomber->GetTarget() == Junction) ++AtJunction;
			}
			if (Enemy->GetTimeInState() > 4.f || Enemy->GetState() == EEnemyState::Attacking) { Bombers.Remove(Enemy); Enemy->Kill(); }
		}
	}
	TestEqual(TEXT("The waves lead to the boss"), Director->GetPhaseIndex(), BossPhase);
	TestTrue(FString::Printf(TEXT("Never more than 8 at once (%d)"), Most), Most <= 8);
	TestTrue(FString::Printf(TEXT("Never more than about a second with nothing to shoot (%.1f s)"), LongestQuiet), LongestQuiet < 1.5f);
	TestTrue(FString::Printf(TEXT("Bombers go for the rig (%d) and the junction (%d) in turn"), AtRig, AtJunction), AtRig == 5 && AtJunction == 5);
	TestTrue(TEXT("P-38: the fight starts with at least 60% of the rig"), Rig->RigIntegrity->GetNormalized() >= 0.59f);

	// The train waits for the boss, however long it lives.
	Step(20.f);
	TestEqual(TEXT("Three carriages clear"), Level->GetCarriagesClear(), 3);
	TestTrue(TEXT("They are gone from sight"), Carriages[0]->IsHidden() && Carriages[2]->IsHidden() && Carriages[0]->GetActorLocation().X > TunnelX);
	TestTrue(TEXT("The last is still at the platform"), !Carriages[3]->IsHidden() && Carriages[3]->GetActorLocation().Equals(FVector(360.f, -1680.f, 200.f), 1.f));
	TestTrue(FString::Printf(TEXT("Counter short of full (%d)"), Level->GetLitCount()), Level->GetLitCount() <= 7);

	Mode->GetBoss()->Kill();
	Step(1.f);
	TestEqual(TEXT("Its death starts the exit"), Director->GetPhaseIndex(), ExitPhase);
	TestFalse(TEXT("The last carriage is not gone yet"), Carriages[3]->IsHidden());
	for (float T = 0.f; T < 40.f && Flow->GetStage() == EETMFlowStage::Level; T += Dt) Wrapper.TickTestWorld(Dt);
	TestEqual(TEXT("Then the ending"), Flow->GetStage(), EETMFlowStage::Ending);
	TestTrue(FString::Printf(TEXT("With every carriage clear (%.2f)"), Level->GetShownProgress()), Level->GetCarriagesClear() == 4 && Carriages[3]->IsHidden() && Level->GetLitCount() == 8);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSignalMapTest, "ETM.Level2.MapHasTheTrain", ETMSignalTestFlags)
bool FETMSignalMapTest::RunTest(const FString&)
{
	const UWorld* Map = LoadObject<UWorld>(nullptr, TEXT("/Game/ETM/Maps/L2_Junction.L2_Junction"));
	if (!TestNotNull(TEXT("Map"), Map)) return false;
	int32 Lamps = 0, Tunnels = 0, Glows = 0, Parts[ETMLevel2::CarriageCount] = {};
	double X[ETMLevel2::CarriageCount] = {};
	for (const AActor* Actor : Map->PersistentLevel->Actors)
	{
		if (!Actor) continue;
		if (Actor->ActorHasTag(ETMLevel2::CounterTag)) ++Lamps;
		if (Actor->ActorHasTag(ETMLevel2::TunnelTag)) ++Tunnels;
		if (Actor->ActorHasTag(ETMLevel2::JunctionGlowTag)) ++Glows;
		for (int32 i = 0; i < ETMLevel2::CarriageCount; ++i)
		{
			if (!Actor->ActorHasTag(ETMLevel2::CarriageTag(i))) continue;
			++Parts[i];
			X[i] = Actor->GetRootComponent()->GetRelativeLocation().X;
			TestTrue(TEXT("Free to move"), Actor->GetRootComponent()->Mobility == EComponentMobility::Movable);
		}
	}
	TestEqual(TEXT("Eight counter lamps"), Lamps, 8);
	TestEqual(TEXT("One tunnel"), Tunnels, 1);
	TestEqual(TEXT("The junction's glow"), Glows, 1);
	for (int32 i = 0; i < ETMLevel2::CarriageCount; ++i)
	{
		TestEqual(TEXT("Body and windows move together"), Parts[i], 2);
		if (i > 0) TestTrue(TEXT("The one nearest the tunnel goes first"), X[i] < X[i - 1]);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
