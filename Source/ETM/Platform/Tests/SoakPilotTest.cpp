// The soak pilot plays a level by itself through the real input path and leaves no trace (T-0024).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Platform.Soak; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Platform/SoakPilotSubsystem.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/CampaignFlowSubsystem.h"
#include "Objectives/MissionObjective.h" // Shardling.h needs the full type
#include "Enemies/Archetypes/Shardling.h"
#include "Input/RigPlayerController.h"
#include "Player/XRSeatedRigPawn.h"
#include "Save/ETMSaveStore.h"
#include "Weapons/CannonComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSoakPilotTest, "ETM.Platform.Soak.PilotPlaysByItself", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FETMSoakPilotTest::RunTest(const FString&)
{
	const float Frame72 = 1.f / 72.f;
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(World);
	UETMSoakPilotSubsystem* Pilot = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UETMSoakPilotSubsystem>() : nullptr;
	if (!Flow || !Pilot) { AddError(TEXT("No flow or pilot")); return false; }
	Flow->Loader = [Flow](const FString&) { Flow->NotifyWorldReady(nullptr); };
	UETMSaveStore* Save = NewObject<UETMSaveStore>();
	Flow->Store = Save;

	AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector::ZeroVector, FRotator::ZeroRotator);
	ARigPlayerController* PC = World->SpawnActor<ARigPlayerController>();
	PC->Possess(Rig);
	PC->InitInputSystem(); // PlayerTick needs it, and there is no local player here
	const auto Step = [&](float Seconds)
	{
		for (float T = 0.f; T < Seconds; T += Frame72)
		{
			Pilot->Advance(World, Flow, Frame72);
			Flow->Tick(Frame72);
			PC->PlayerTick(Frame72);
			Wrapper.TickTestWorld(Frame72);
		}
	};

	TestFalse(TEXT("Off until asked"), Pilot->IsActive());
	Pilot->SetActive(true);
	TestNull(TEXT("The player's save is set aside"), Flow->Store.Get());
	Step(1.f);
	TestEqual(TEXT("Waits on the title first"), Flow->GetStage(), EETMFlowStage::Title);
	Step(Pilot->MenuSeconds + 2.f);
	TestEqual(TEXT("Starts the campaign"), Flow->GetStage(), EETMFlowStage::Level);

	// Off to the side, so only aiming can hit it.
	AShardling* Enemy = World->SpawnActor<AShardling>(FVector(1500.f, 700.f, 60.f), FRotator(0.f, 180.f, 0.f));
	Enemy->MarkPooled();
	Enemy->Activate(Enemy->GetActorTransform());
	Step(6.f);
	TestTrue(TEXT("Shoots"), Rig->LeftCannon->GetShotsFired() + Rig->RightCannon->GetShotsFired() > 5);
	TestFalse(TEXT("And kills what it aims at"), Enemy->IsThreat());

	const int32 Shots = Rig->LeftCannon->GetShotsFired() + Rig->RightCannon->GetShotsFired();
	Step(2.f);
	TestEqual(TEXT("Holds fire with nothing to shoot"), Rig->LeftCannon->GetShotsFired() + Rig->RightCannon->GetShotsFired(), Shots);

	Pilot->SetActive(false);
	TestTrue(TEXT("The save comes back"), Flow->Store == Save);
	Flow->Loader = nullptr;
	Wrapper.DestroyTestWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
