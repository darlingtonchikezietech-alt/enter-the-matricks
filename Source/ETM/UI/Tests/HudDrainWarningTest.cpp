// Automation test: a Siphon draining the objective keeps a HUD warning (T-0068).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.UI; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/HUDPresenterComponent.h"
#include "Enemies/Archetypes/Siphon.h"
#include "Objectives/MissionObjective.h"
#include "Player/XRSeatedRigPawn.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMHudDrainWarningTest, "ETM.UI.Presenter.DrainKeepsAWarning",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FETMHudDrainWarningTest::RunTest(const FString&)
{
	const float Dt = 1.f / 72.f;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("ETMHudDrainTestWorld"));
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	World->SetBegunPlay(true); // no game mode, so mark it begun or spawned actors skip BeginPlay
	ON_SCOPE_EXIT
	{
		World->EndPlay(EEndPlayReason::Quit);
		World->SetBegunPlay(false);
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};

	World->SpawnActor<AMissionObjective>(FVector(-600.f, 0.f, -100.f), FRotator::ZeroRotator); // behind the player
	AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector::ZeroVector, FRotator::ZeroRotator);
	const FVector Start(-900.f, 0.f, -100.f);
	ASiphon* Siphon = World->SpawnActor<ASiphon>(Start, FRotator::ZeroRotator);
	Siphon->Activate(FTransform(Start));
	Rig->HUD->RefreshSources();
	for (float T = 0.f; T < 20.f && !Siphon->IsDraining(); T += Dt) Siphon->SimulateStep(Dt);
	TestTrue(TEXT("Siphon latched and drains"), Siphon->IsDraining());

	for (int32 i = 0; i < 72 * 3; ++i) { Siphon->SimulateStep(Dt); Rig->HUD->AdvanceHud(Dt); }
	FVector At; bool bEdge = false; FString Text;
	TestTrue(TEXT("Still warned 3 s into the drain"), Rig->HUD->GetWarningMarker(0, At, bEdge, Text));
	TestEqual(TEXT("Says what it is"), Text, FString(TEXT("! DRAIN")));
	TestTrue(TEXT("Marker is on the Siphon"), FVector::Dist2D(At, Siphon->GetActorLocation()) < 1.f);
	TestTrue(TEXT("Behind the player: edge arrow"), bEdge);
	Rig->HUD->ShowSecondaryMessage(FText::FromString(TEXT("+100")), 2.f);
	Rig->HUD->AdvanceHud(Dt);
	TestTrue(TEXT("A drain does not hide secondary text"), Rig->HUD->IsSecondaryMessageShown());

	Siphon->Kill();
	Rig->HUD->AdvanceHud(Dt);
	TestEqual(TEXT("Warning ends when the Siphon dies"), Rig->HUD->GetShownWarningCount(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
