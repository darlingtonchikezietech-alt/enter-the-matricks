// Level 1's schedule against the bible's storyboard, the weapons check, and the railway's 90% cap (T-0026).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Level1; Quit" -unattended -nullrhi
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Encounters/Level1Breach.h"
#include "Bosses/Gatebreaker/Gatebreaker.h"
#include "Combat/IntegrityComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/ETMMenuPanel.h"
#include "Core/Game/ETMSandboxGameMode.h"
#include "Dialogue/DialogueModel.h"
#include "Encounters/EncounterDirector.h"
#include "Enemies/Archetypes/Bulwark.h"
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
#include "Weapons/CannonComponent.h"
#include "Tests/AutomationCommon.h"

namespace
{
	const EAutomationTestFlags ETMBreachTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	struct FRow { float Slot; int32 MaxActive, Shardlings, Drones, Bulwarks, Siphons, Lances; };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMBreachScheduleTest, "ETM.Level1.ScheduleMatchesStoryboard", ETMBreachTestFlags)
bool FETMBreachScheduleTest::RunTest(const FString&)
{
	// Bible section 9, row by row. Where the storyboard gives no limit the row has 0 here and only the global cap applies.
	const FRow Rows[] = {
		{ 45.f, 0, 0, 0, 0, 0, 0 }, { 75.f, 0, 8, 0, 0, 0, 0 }, { 90.f, 6, 8, 6, 0, 0, 0 }, { 90.f, 7, 6, 0, 2, 2, 0 },
		{ 90.f, 7, 4, 4, 0, 0, 3 }, { 45.f, 6, 6, 0, 0, 2, 0 }, { 135.f, 3, 6, 0, 0, 0, 0 }, { 30.f, 0, 0, 0, 0, 0, 0 },
	};
	const TArray<FEncounterPhase> Phases = ETMLevel1::MakeSchedule();
	if (!TestEqual(TEXT("One phase per storyboard row"), Phases.Num(), static_cast<int32>(UE_ARRAY_COUNT(Rows)))) return false;
	int32 Waves = 0;
	float Length = 0.f;
	for (int32 i = 0; i < Phases.Num(); ++i)
	{
		const FEncounterPhase& P = Phases[i];
		const FString Name = P.Name.ToString();
		TMap<UClass*, int32> Count;
		for (const FEncounterSpawnGroup& G : P.Groups)
		{
			Count.FindOrAdd(G.EnemyClass) += G.Count;
			if (!P.bBossPhase) Waves += G.Count;
		}
		// Owner headset test: no waiting in a cleared room, apart from the last beat.
		if (P.Name != ETMLevel1::RailwayPhase) TestTrue(Name + TEXT(": moves on when cleared"), P.bNoMinimumTime);
		if (P.Groups.Num() > 0 && !P.bBossPhase) TestEqual(Name + TEXT(": quiet at most"), P.MaxQuietSeconds, 1.f);
		Length += P.SlotSeconds;
		TestEqual(Name + TEXT(": slot"), P.SlotSeconds, Rows[i].Slot);
		if (Rows[i].MaxActive > 0) TestEqual(Name + TEXT(": maximum active"), P.MaxActive, Rows[i].MaxActive);
		TestEqual(Name + TEXT(": Shardlings"), Count.FindRef(AShardling::StaticClass()), Rows[i].Shardlings);
		TestEqual(Name + TEXT(": Needle Drones"), Count.FindRef(ANeedleDrone::StaticClass()), Rows[i].Drones);
		TestEqual(Name + TEXT(": Bulwarks"), Count.FindRef(ABulwark::StaticClass()), Rows[i].Bulwarks);
		TestEqual(Name + TEXT(": Siphons"), Count.FindRef(ASiphon::StaticClass()), Rows[i].Siphons);
		TestEqual(Name + TEXT(": Lance Walkers"), Count.FindRef(ALanceWalker::StaticClass()), Rows[i].Lances);
		if (!P.StartLine.IsNone()) TestNotNull(Name + TEXT(": its line exists"), ETMDialogue::Find(P.StartLine));
	}
	TestEqual(TEXT("51 enemies before the boss (P-03)"), Waves, 51);
	TestEqual(TEXT("Ten minutes on the storyboard"), Length, 600.f);

	// Checkpoints at the start, 05:00 and 07:15 (P-04), and the midpoint repair (P-05).
	TestTrue(TEXT("Start"), Phases[0].bCheckpointOnStart && Phases[1].bCheckpointOnStart);
	TestTrue(TEXT("Midpoint, with 60 repaired"), Phases[4].bCheckpointOnStart && Phases[4].RigRepairOnStart == 60.f);
	TestTrue(TEXT("Boss"), Phases[6].bBossPhase && Phases[6].bBossCheckpoint && Phases[6].bCheckpointOnStart);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMRailwayPowerTest, "ETM.Level1.RailwayWaitsForTheBoss", ETMBreachTestFlags)
bool FETMRailwayPowerTest::RunTest(const FString&)
{
	const TArray<FEncounterPhase> Phases = ETMLevel1::MakeSchedule();
	const int32 Boss = 6, Railway = 7;
	float Before = -1.f;
	for (int32 i = 0; i <= Boss; ++i)
	{
		for (float T = 0.f; T <= Phases[i].SlotSeconds; T += 5.f)
		{
			const float Now = ETMLevel1::RailwayPower(Phases, i, T, 18.f);
			TestTrue(TEXT("Only goes up"), Now >= Before);
			Before = Now;
		}
	}
	TestEqual(TEXT("Starts empty"), ETMLevel1::RailwayPower(Phases, 0, 0.f, 18.f), 0.f);
	TestTrue(TEXT("P-14: a very long boss fight still stops at 90%"), FMath::IsNearlyEqual(ETMLevel1::RailwayPower(Phases, Boss, 10000.f, 18.f), 0.9f, 0.0001f));
	TestTrue(TEXT("The last tenth begins when he falls"), FMath::IsNearlyEqual(ETMLevel1::RailwayPower(Phases, Railway, 0.f, 18.f), 0.9f, 0.0001f));
	TestTrue(TEXT("And ends full"), FMath::IsNearlyEqual(ETMLevel1::RailwayPower(Phases, Railway, 18.f, 18.f), 1.f, 0.0001f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMBreachPlayTest, "ETM.Level1.CheckWavesBossRailway", ETMBreachTestFlags)
bool FETMBreachPlayTest::RunTest(const FString&)
{
	const float Dt = 1.f / 72.f;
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
	for (int32 i = 0; i < 10; ++i)
	{
		World->SpawnActor<AStaticMeshActor>(FVector(300.f + 200.f * i, 1600.f, 300.f), FRotator::ZeroRotator)->Tags.Add(ETMLevel1::EvacLightTag);
	}
	AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	UMissionStateSubsystem* Mission = World->GetSubsystem<UMissionStateSubsystem>();
	Mission->RegisterRig(Rig->RigIntegrity, Rig->Defense);
	UETMCampaignFlow* Flow = NewObject<UETMCampaignFlow>();
	Flow->Loader = [Flow](const FString&) { Flow->NotifyWorldReady(nullptr); };
	Flow->StartCampaign();
	for (float T = 0.f; T < 2.f; T += Dt) Flow->Tick(Dt);
	Mode->SetFlow(Flow);
	Mode->SetupArena();
	ALevel1Breach* Level = Mode->GetLevel1();
	if (!TestNotNull(TEXT("Level 1's script is running"), Level)) return false;
	const auto Step = [&](float Seconds) { for (float T = 0.f; T < Seconds; T += Dt) Wrapper.TickTestWorld(Dt); };

	// The weapons check: nothing attacks, and venting before firing does not count.
	UCannonComponent* Cannons[2] = { Rig->LeftCannon, Rig->RightCannon };
	TestTrue(TEXT("Opens with the check"), Level->IsCheckRunning());
	for (UCannonComponent* Cannon : Cannons) Cannon->SetVentHeld(true);
	Step(1.f);
	TestTrue(TEXT("Fire first"), Level->GetStep(0) == EWeaponCheckStep::Fire && Level->GetStep(1) == EWeaponCheckStep::Fire);
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		Cannons[Hand]->SetVentHeld(false);
		Rig->SetAimOverride(Hand == 0, Level->GetCheckTarget(Hand) - Cannons[Hand]->GetComponentLocation());
	}
	Step(1.f);
	Cannons[0]->SetTriggerHeld(true);
	Step(0.5f);
	TestTrue(TEXT("Each cannon has its own check"), Level->GetStep(0) == EWeaponCheckStep::Vent && Level->GetStep(1) == EWeaponCheckStep::Fire);
	Cannons[1]->SetTriggerHeld(true);
	Step(0.5f);
	for (UCannonComponent* Cannon : Cannons) { Cannon->SetTriggerHeld(false); Cannon->SetVentHeld(true); }
	Step(0.2f);
	TestTrue(TEXT("Both ready"), Level->GetStep(0) == EWeaponCheckStep::Done && Level->GetStep(1) == EWeaponCheckStep::Done);
	for (UCannonComponent* Cannon : Cannons) Cannon->SetVentHeld(false);
	TestEqual(TEXT("No enemies during the check"), Director->GetLiveCount(), 0);
	for (float T = 0.f; T < 60.f && Director->GetPhaseIndex() == 0; T += Dt) Wrapper.TickTestWorld(Dt);
	TestEqual(TEXT("Then the first wave"), Director->GetPhaseIndex(), 1);
	TestFalse(TEXT("The targets are gone"), Level->IsCheckRunning() || Level->Targets[0]->IsVisible());

	// A failure in the first wave does not ask for the check again.
	Rig->RigIntegrity->ApplyIntegrityDamage(10000.f);
	Step(Mode->FailurePanelSeconds + 1.f);
	TestTrue(TEXT("RETRY"), Mode->GetPanel() && Mode->GetPanel()->Press(TEXT("Retry")));
	Step(0.1f);
	TestTrue(TEXT("Retry starts at the first wave"), Director->GetPhaseIndex() == 1 && Director->GetState() == EEncounterState::Running);

	// Clear the waves as they come; the midpoint repairs the rig.
	int32 Most = 0;
	float Quiet = 0.f, LongestQuiet = 0.f;
	float RigBefore = 0.f, RigAfter = 0.f;
	const int32 Midpoint = 4, BossPhase = 6;
	while (Director->GetMissionTime() < 600.f && Director->GetPhaseIndex() < BossPhase)
	{
		const int32 Phase = Director->GetPhaseIndex();
		if (Phase == Midpoint - 1 && RigBefore == 0.f)
		{
			Rig->RigIntegrity->ApplyIntegrityDamage(100.f);
			RigBefore = Rig->RigIntegrity->GetCurrent();
		}
		Wrapper.TickTestWorld(Dt);
		if (Phase < Midpoint && Director->GetPhaseIndex() == Midpoint) RigAfter = Rig->RigIntegrity->GetCurrent();
		Most = FMath::Max(Most, Director->GetLiveCount());
		Quiet = Director->GetLiveCount() == 0 ? Quiet + Dt : 0.f;
		LongestQuiet = FMath::Max(LongestQuiet, Quiet);
		// Each one lives long enough to meet others, but not to do harm.
		for (AEnemyBase* Enemy : Director->GetLiveEnemies()) if (Enemy->GetTimeInState() > 4.f || Enemy->GetState() == EEnemyState::Attacking) Enemy->Kill();
	}
	TestEqual(TEXT("The waves lead to the boss"), Director->GetPhaseIndex(), BossPhase);
	TestEqual(TEXT("P-05: 60 repaired at the midpoint"), RigAfter - RigBefore, 60.f);
	TestTrue(FString::Printf(TEXT("Never more than 7 at once (%d)"), Most), Most <= 7);

	TestTrue(FString::Printf(TEXT("Never more than about a second with nothing to shoot (%.1f s)"), LongestQuiet), LongestQuiet < 1.5f);

	// The railway waits for him, however long he lives.
	Step(30.f);
	TestTrue(FString::Printf(TEXT("P-14: at most 90%% while he stands (%.2f)"), Level->GetShownPower()), Level->GetShownPower() <= 0.9f && Level->GetLitCount() <= 9);
	const float BossStart = Director->GetPhaseElapsed();
	Mode->GetBoss()->Kill();
	Step(1.f);
	TestTrue(TEXT("His death ends the phase at once"), BossStart < 81.f && Director->GetPhaseIndex() == BossPhase + 1);
	TestEqual(TEXT("His adds fall with him"), Director->GetLiveCount(), 0);
	TestEqual(TEXT("The level is not over yet"), Flow->GetStage(), EETMFlowStage::Level);
	for (float T = 0.f; T < 40.f && Flow->GetStage() == EETMFlowStage::Level; T += Dt) Wrapper.TickTestWorld(Dt);
	TestEqual(TEXT("Then the results"), Flow->GetStage(), EETMFlowStage::LevelResults);
	Step(1.f);
	TestTrue(FString::Printf(TEXT("Railway at full power (%.2f), all lights on (%d)"), Level->GetShownPower(), Level->GetLitCount()), Level->GetShownPower() >= 1.f && Level->GetLitCount() == 10);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMBreachMapTest, "ETM.Level1.MapHasRailwayLights", ETMBreachTestFlags)
bool FETMBreachMapTest::RunTest(const FString&)
{
	const UWorld* Map = LoadObject<UWorld>(nullptr, TEXT("/Game/ETM/Maps/L1_Breach.L1_Breach"));
	if (!TestNotNull(TEXT("Map"), Map)) return false;
	int32 Lights = 0;
	for (const AActor* Actor : Map->PersistentLevel->Actors) if (Actor && Actor->ActorHasTag(ETMLevel1::EvacLightTag)) ++Lights;
	TestEqual(TEXT("Ten evacuation lights"), Lights, 10);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
