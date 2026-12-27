// Automation test: each cannon says why it is not firing (T-0071).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.UI; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/HUDPresenterComponent.h"
#include "Player/XRSeatedRigPawn.h"
#include "Weapons/CannonComponent.h"
#include "Engine/World.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMHudGunStatusTest, "ETM.UI.Presenter.GunSaysWhyItIsSilent",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FETMHudGunStatusTest::RunTest(const FString&)
{
	const float Dt = 1.f / 72.f;
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	AXRSeatedRigPawn* Rig = Wrapper.GetTestWorld()->SpawnActor<AXRSeatedRigPawn>(FVector::ZeroVector, FRotator::ZeroRotator);
	UHUDPresenterComponent* Hud = Rig->HUD;
	UCannonComponent* Gun = Rig->RightCannon;
	const auto Step = [&] { Gun->AdvanceCannon(Dt); Hud->AdvanceHud(Dt); };

	Step();
	TestEqual(TEXT("Nothing shown on a ready gun"), Hud->GetGunStatus(false), FString());

	Gun->SetTriggerHeld(true);
	for (float T = 0.f; T < 12.f && !Gun->IsOverheated(); T += Dt) Step();
	TestTrue(TEXT("Holding the trigger overheats it"), Gun->IsOverheated());
	TestEqual(TEXT("Says so, with the seconds left"), Hud->GetGunStatus(false), FString(TEXT("OVERHEAT 4")));
	TestEqual(TEXT("The other gun is unaffected"), Hud->GetGunStatus(true), FString());
	for (int32 i = 0; i < 72 * 7 / 2; ++i) Step();
	TestEqual(TEXT("Counts down"), Hud->GetGunStatus(false), FString(TEXT("OVERHEAT 1")));
	Gun->SetTriggerHeld(false);
	for (int32 i = 0; i < 72 * 2; ++i) Step();
	TestEqual(TEXT("Clears when the gun is ready again"), Hud->GetGunStatus(false), FString());

	Gun->SetVentHeld(true);
	Step();
	TestEqual(TEXT("Squeezing the grip shows VENTING"), Hud->GetGunStatus(false), FString(TEXT("VENTING")));
	Gun->SetVentHeld(false);
	Step();
	TestEqual(TEXT("... until it is released"), Hud->GetGunStatus(false), FString());
	Wrapper.DestroyTestWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
