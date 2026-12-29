// Automation tests for the settings: the options list, what each option changes in play, the pages on the title and
// pause panels, and that a restart keeps them (T-0082).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Settings; Quit" -unattended -nullrhi
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Bosses/Conductor/Conductor.h"
#include "Bosses/Gatebreaker/Gatebreaker.h"
#include "Combat/IntegrityComponent.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/CampaignFlowSubsystem.h"
#include "Core/Flow/ETMMenuPanel.h"
#include "Core/Game/ETMSandboxGameMode.h"
#include "Enemies/Archetypes/NeedleDrone.h"
#include "Input/RigPlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Platform/InterruptionSubsystem.h"
#include "Player/AimAidModel.h"
#include "Player/XRSeatedRigPawn.h"
#include "Save/ETMSaveStore.h"
#include "Settings/PlayOptions.h"
#include "Settings/SettingsMenu.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"
#include "Weapons/CannonComponent.h"
#include "Weapons/Feedback/CannonFeedbackComponent.h"
#include "Weapons/Feedback/MissileFeedbackComponent.h"

namespace
{
	const EAutomationTestFlags ETMSettingsTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	const float Frame72 = 1.f / 72.f;
	using EOption = FETMSettingsMenu::EOption;

	/** A store on test-only slots, deleted afterwards. */
	struct FStore
	{
		FString Prefix;
		TArray<TStrongObjectPtr<UETMSaveStore>> Made;
		explicit FStore(const TCHAR* InPrefix) : Prefix(InPrefix) { Clean(); }
		~FStore() { Clean(); }
		UETMSaveStore* Make()
		{
			UETMSaveStore* Store = NewObject<UETMSaveStore>();
			Made.Emplace(Store);
			Store->SettingsSlot = Prefix + TEXT("_Settings");
			Store->ProgressSlot = Prefix + TEXT("_Progress");
			Store->ResultsSlot = Prefix + TEXT("_Results");
			Store->bAsyncWrites = false;
			Store->LoadAll();
			return Store;
		}
		void Clean() const
		{
			for (const TCHAR* Suffix : { TEXT("_Settings"), TEXT("_Progress"), TEXT("_Results") })
			{
				UGameplayStatics::DeleteGameInSlot(Prefix + Suffix, 0);
				UGameplayStatics::DeleteGameInSlot(Prefix + Suffix + TEXT("_bak"), 0);
			}
		}
	};

	struct FWorld
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		FWorld()
		{
			Wrapper.CreateTestWorld(EWorldType::Game);
			Wrapper.BeginPlayInTestWorld();
			World = Wrapper.GetTestWorld();
		}
		~FWorld() { Wrapper.DestroyTestWorld(true); }
		void Tick(float Seconds) { for (float T = 0.f; T < Seconds; T += Frame72) Wrapper.TickTestWorld(Frame72); }
		void Set(const FETMSettings& S) const { World->GetSubsystem<UETMPlayOptions>()->Set(S); }
	};

	void ShootAt(UCannonComponent* Cannon, const FVector& At)
	{
		Cannon->SetAimDirection(At - Cannon->GetComponentLocation());
		for (int32 i = 0; i < 72; ++i) Cannon->AdvanceCannon(Frame72);
		Cannon->SetTriggerHeld(true);
		Cannon->AdvanceCannon(Frame72);
		Cannon->SetTriggerHeld(false);
		Cannon->AdvanceCannon(Frame72);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSettingsMenuTest, "ETM.Settings.EveryOptionChangesAndIsKept", ETMSettingsTestFlags)
bool FETMSettingsMenuTest::RunTest(const FString&)
{
	FStore Slots(TEXT("ETMTest_SettingsMenu"));
	FWorld W;
	W.World->SpawnActor<ARigPlayerController>();
	AXRSeatedRigPawn* Rig = W.World->SpawnActor<AXRSeatedRigPawn>();
	Rig->ResetAimOffsets(); // whatever this machine has saved
	UETMSaveStore* Store = Slots.Make();
	FETMSettingsMenu Menu;
	Menu.bWriteDeviceSlots = false;
	Menu.Open(W.World, Store);

	TSet<EOption> Seen;
	TMap<EOption, FString> Changed;
	for (const FETMSettingsMenu::FPage& Page : FETMSettingsMenu::GetPages())
	{
		TestTrue(TEXT("Page fits the panel"), Page.Options.Num() > 0 && Page.Options.Num() <= 6);
		for (const EOption Option : Page.Options)
		{
			TestFalse(TEXT("Listed once"), Seen.Contains(Option));
			Seen.Add(Option);
			TestFalse(TEXT("Has a label"), FETMSettingsMenu::GetLabel(Option).IsEmpty());
			if (Option == EOption::ResetAim) continue;
			const FString Before = Menu.GetValue(Option);
			Menu.Change(Option, -1); // every default can go down or flip; seat and angles are in mid range
			if (Menu.GetValue(Option) == Before) Menu.Change(Option, 1); // smoothing starts at its lowest
			const FString After = Menu.GetValue(Option);
			TestTrue(FString::Printf(TEXT("%s changes (%s -> %s)"), *FETMSettingsMenu::GetLabel(Option), *Before, *After), Before != After);
			Changed.Add(Option, After);
		}
	}
	TestEqual(TEXT("Every option is on a page"), Seen.Num(), static_cast<int32>(EOption::ResetAim) + 1);

	// A restart: a new store reading the same files.
	FETMSettingsMenu Again;
	Again.Open(W.World, Slots.Make());
	for (const TPair<EOption, FString>& Pair : Changed)
	{
		TestEqual(FETMSettingsMenu::GetLabel(Pair.Key) + TEXT(" kept after a restart"), Again.GetValue(Pair.Key), Pair.Value);
	}

	Menu.Change(EOption::ResetAim, 1);
	TestEqual(TEXT("Aim angles reset"), Menu.GetValue(EOption::LeftAimPitch), FString(TEXT("+0.0")));

	// Limits hold however often a button is pressed.
	for (int32 i = 0; i < 30; ++i) { Menu.Change(EOption::EffectsVolume, -1); Menu.Change(EOption::SeatHeight, 1); }
	TestEqual(TEXT("Volume stops at off"), Store->GetSettings().EffectsVolume, 0.f);
	TestEqual(TEXT("Seat stops at its limit"), Store->GetSettings().SeatHeightCm, 25.f);

	// The marked row runs on over the pages and round.
	int32 Total = 0;
	for (const FETMSettingsMenu::FPage& Page : FETMSettingsMenu::GetPages()) Total += Page.Options.Num();
	Again.Open(W.World, Store);
	for (int32 i = 0; i < Total; ++i) Again.MoveRow(1);
	TestTrue(TEXT("Down through every row comes back to the first"), Again.GetPageIndex() == 0 && Again.GetRow() == 0);
	Again.MoveRow(-1);
	TestTrue(TEXT("Up from the first is the last"), Again.GetSelected() == EOption::ResetAim);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSettingsPlayTest, "ETM.Settings.OptionsChangePlay", ETMSettingsTestFlags)
bool FETMSettingsPlayTest::RunTest(const FString&)
{
	FWorld W;
	FETMSettings S;

	// Warnings: as written on Standard, longer on Assisted, and only decided when the attack starts.
	const auto WarningSeconds = [&W](bool bRelaxMidway)
	{
		AEnemyBase* Enemy = W.World->SpawnActor<AEnemyBase>();
		Enemy->bUsesAttackToken = false;
		Enemy->MarkPooled();
		Enemy->Activate(FTransform::Identity);
		Enemy->SetActorTickEnabled(false);
		while (Enemy->GetState() == EEnemyState::Spawning) Enemy->AdvanceState(Frame72);
		Enemy->BeginAttack(nullptr, 1.f, 1.f);
		if (bRelaxMidway) W.Set(FETMSettings());
		float Seconds = 0.f;
		while (Enemy->GetState() == EEnemyState::Attacking && Seconds < 5.f)
		{
			Enemy->AdvanceState(Frame72);
			Seconds += Frame72;
		}
		Enemy->Destroy();
		return Seconds;
	};
	TestTrue(TEXT("Standard warning as written"), FMath::IsNearlyEqual(WarningSeconds(false), 1.f, 0.03f));
	S.Difficulty = EETMDifficulty::Assisted;
	W.Set(S);
	TestTrue(TEXT("Assisted warning 1.4 times as long"), FMath::IsNearlyEqual(WarningSeconds(false), 1.4f, 0.03f));
	TestTrue(TEXT("Leaving Assisted does not cut a running warning short"), FMath::IsNearlyEqual(WarningSeconds(true), 1.4f, 0.03f));
	S.Difficulty = EETMDifficulty::Veteran;
	W.Set(S);
	TestTrue(TEXT("Veteran warnings stay fair"), FMath::IsNearlyEqual(WarningSeconds(false), 1.f, 0.03f));
	TestEqual(TEXT("Veteran recovery is shorter"), UETMPlayOptions::RecoveryScale(W.World), 0.8f);

	// Effects volume reaches the enemies' own sounds, also those already on the field.
	ANeedleDrone* Drone = W.World->SpawnActor<ANeedleDrone>();
	Drone->Activate(FTransform::Identity);
	S.EffectsVolume = 0.3f;
	W.Set(S);
	const UAudioComponent* Audio = Drone->FindComponentByClass<UAudioComponent>();
	TestTrue(TEXT("Enemy sounds follow the effects volume"), Audio && FMath::IsNearlyEqual(Audio->VolumeMultiplier, 0.3f));

	// The store reaches both kinds of feedback, the seat and a boss that is already placed.
	FStore Slots(TEXT("ETMTest_SettingsPlay"));
	AXRSeatedRigPawn* Rig = W.World->SpawnActor<AXRSeatedRigPawn>();
	AConductor* Boss = W.World->SpawnActor<AConductor>();
	const float OriginZ = Rig->VROrigin->GetRelativeLocation().Z;
	S = FETMSettings();
	S.Difficulty = EETMDifficulty::Assisted;
	S.HapticStrength = 0.5f;
	S.SeatHeightCm = 10.f;
	S.bSwapHands = true;
	UETMSaveStore* Store = Slots.Make();
	Store->SetSettings(S);
	Store->ApplySettings(W.World);
	TestEqual(TEXT("Missile vibration follows the setting"), Rig->LeftMissileFeedback->HapticStrength, 0.5f);
	TestTrue(TEXT("Seat raised"), FMath::IsNearlyEqual(Rig->VROrigin->GetRelativeLocation().Z, OriginZ + 10.f, 0.01f));
	Store->ApplySettings(W.World);
	TestTrue(TEXT("Applying twice raises it once"), FMath::IsNearlyEqual(Rig->VROrigin->GetRelativeLocation().Z, OriginZ + 10.f, 0.01f));
	TestTrue(TEXT("Boss already in the level turns Assisted"), Boss->bAssisted);

	// Swapped hands: the left cannon is in the right hand, so that hand feels it.
	FCannonShot Shot;
	Rig->LeftCannon->OnFired.Broadcast(Shot);
	TestFalse(TEXT("Swapped: the left cannon shakes the right hand"), Rig->LeftFeedback->GetLastHaptic().bLeftHand);
	TestTrue(TEXT("... at half strength"), Rig->LeftFeedback->GetLastHaptic().Amplitude <= 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSettingsVeteranTest, "ETM.Settings.VeteranKeepsTheCaps", ETMSettingsTestFlags)
bool FETMSettingsVeteranTest::RunTest(const FString&)
{
	for (int32 Level = 0; Level < 2; ++Level)
	{
		const TArray<FEncounterPhase> Standard = AETMSandboxGameMode::MakeLevelPhases(Level);
		for (const EETMDifficulty Difficulty : { EETMDifficulty::Assisted, EETMDifficulty::Standard, EETMDifficulty::Veteran })
		{
			TArray<FEncounterPhase> Phases = Standard;
			ETMDifficulty::ApplyToSchedule(Phases, Difficulty);
			int32 Before = 0, After = 0;
			for (int32 i = 0; i < Standard.Num(); ++i)
			{
				for (const FEncounterSpawnGroup& G : Standard[i].Groups) Before += G.Count;
				for (const FEncounterSpawnGroup& G : Phases[i].Groups) After += G.Count;
				TestEqual(TEXT("Same cap on active enemies"), Phases[i].MaxActive, Standard[i].MaxActive);
				TestEqual(TEXT("Same cap on attacks"), Phases[i].MaxConcurrentAttacks, Standard[i].MaxConcurrentAttacks);
			}
			AddInfo(FString::Printf(TEXT("L%d difficulty %d: %d enemies (Standard %d)"), Level + 1, static_cast<int32>(Difficulty), After, Before));
			TestTrue(TEXT("Only Veteran adds enemies"), Difficulty == EETMDifficulty::Veteran ? After > Before : After == Before);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSettingsAimTest, "ETM.Settings.AimAids", ETMSettingsTestFlags)
bool FETMSettingsAimTest::RunTest(const FString&)
{
	const FVector Ahead = FVector::ForwardVector;
	const auto Off = [](float Deg) { return FRotator(0.f, Deg, 0.f).Vector(); };
	const auto Angle = [](const FVector& A, const FVector& B) { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal())), -1.f, 1.f))); };

	TestTrue(TEXT("No smoothing follows the hand"), ETMAimAid::Smooth(Ahead, Off(20.f), 0.f, Frame72).Equals(Off(20.f), 0.001f));
	TestTrue(TEXT("The first frame never swings in"), ETMAimAid::Smooth(FVector::ZeroVector, Off(20.f), 1.f, Frame72).Equals(Off(20.f), 0.001f));
	FVector Aim = Ahead;
	Aim = ETMAimAid::Smooth(Aim, Off(20.f), 1.f, Frame72);
	TestTrue(TEXT("Full smoothing lags"), Angle(Aim, Off(20.f)) > 15.f);
	for (int32 i = 0; i < 72; ++i) Aim = ETMAimAid::Smooth(Aim, Off(20.f), 1.f, Frame72);
	TestTrue(TEXT("... and arrives within a second"), Angle(Aim, Off(20.f)) < 0.2f);

	TestTrue(TEXT("Nothing outside the cone"), ETMAimAid::Assist(Ahead, Off(6.f)).Equals(Ahead, 0.001f));
	TestTrue(TEXT("No target, no change"), ETMAimAid::Assist(Ahead, FVector::ZeroVector).Equals(Ahead, 0.001f));
	TestTrue(TEXT("Closes most of a near miss"), Angle(ETMAimAid::Assist(Ahead, Off(1.f)), Off(1.f)) < 0.4f);
	float Last = 0.f;
	for (float Deg = 0.1f; Deg < 7.f; Deg += 0.1f)
	{
		// Turning the hand steadily away must never throw the barrel: no jump, and never past the target.
		const float Left = Angle(ETMAimAid::Assist(Ahead, Off(Deg)), Off(Deg));
		TestTrue(TEXT("Smooth across the cone"), Left >= Last - 0.01f && Left - Last < 0.35f);
		Last = Left;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSettingsInputTest, "ETM.Settings.ToggleVentAndSwappedHands", ETMSettingsTestFlags)
bool FETMSettingsInputTest::RunTest(const FString&)
{
	for (const ERigControlScheme Scheme : { ERigControlScheme::GripVent, ERigControlScheme::ButtonVent })
	{
		ETMInput::FRouter Router;
		Router.SetScheme(Scheme);
		Router.bToggleVent = true;
		ETMInput::FRawInput Raw;
		const auto Hold = [&](bool bDown)
		{
			if (Scheme == ERigControlScheme::GripVent) Raw.LeftGrip = bDown ? 1.f : 0.f; else Raw.bLeftPrimary = bDown;
			ETMInput::FCommands C;
			for (int32 i = 0; i < 20; ++i) C = Router.Step(Raw, Frame72);
			return C;
		};
		Hold(false);
		TestTrue(TEXT("A press opens the vent"), Hold(true).bVentLeft);
		TestTrue(TEXT("It stays open after letting go"), Hold(false).bVentLeft);
		TestFalse(TEXT("The other cannon is untouched"), Hold(false).bVentRight);
		Hold(true);
		TestFalse(TEXT("The next press closes it"), Hold(false).bVentLeft);
		Hold(true);
		Hold(false);
		Raw.LeftTrigger = 1.f;
		const ETMInput::FCommands Firing = Router.Step(Raw, Frame72);
		TestTrue(TEXT("Firing closes it at once"), Firing.bFireLeft && !Firing.bVentLeft);
		Raw.LeftTrigger = 0.f;
		TestFalse(TEXT("... for good"), Hold(false).bVentLeft);
	}

	ETMInput::FRouter Router;
	Router.bSwapHands = true;
	ETMInput::FRawInput Raw;
	Router.Step(Raw, Frame72);
	Raw.LeftTrigger = 1.f;
	Raw.bLeftSecondary = true;
	const ETMInput::FCommands C = Router.Step(Raw, Frame72);
	TestTrue(TEXT("Swapped: the left hand works the right cannon and pod"), C.bFireRight && C.bMissileRightPressed && !C.bFireLeft && !C.bMissileLeftPressed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSettingsTitleTest, "ETM.Settings.TitlePages", ETMSettingsTestFlags)
bool FETMSettingsTitleTest::RunTest(const FString&)
{
	FStore Slots(TEXT("ETMTest_SettingsTitle"));
	FWorld W;
	AETMSandboxGameMode* Mode = W.World->GetAuthGameMode<AETMSandboxGameMode>();
	if (!Mode) { AddError(TEXT("No sandbox game mode")); return false; }
	AXRSeatedRigPawn* Rig = W.World->SpawnActor<AXRSeatedRigPawn>();
	const TStrongObjectPtr<UETMCampaignFlow> Flow(NewObject<UETMCampaignFlow>());
	Flow->Store = Slots.Make();
	Mode->SetFlow(Flow.Get());
	Mode->BuildSandbox();
	Mode->GetSettingsMenu().bWriteDeviceSlots = false;

	const auto Shoot = [&](FName Id)
	{
		W.Tick(1.f); // armed
		const UBoxComponent* Box = Mode->GetPanel()->GetButtonBox(Id);
		TestNotNull(Id.ToString(), Box);
		if (Box) ShootAt(Rig->LeftCannon, Box->GetComponentLocation());
		W.Tick(0.1f);
	};
	Shoot(TEXT("Settings"));
	TestTrue(TEXT("First page"), Mode->GetPanel()->GetTitleString().Contains(TEXT("1/4")));
	TestTrue(TEXT("Shows the difficulty"), Mode->GetPanel()->GetBodyString().Contains(TEXT("Difficulty: Standard")));

	const FString Difficulty = FString::FromInt(static_cast<int32>(EOption::Difficulty));
	Shoot(FName(*(Difficulty + TEXT(".More"))));
	TestEqual(TEXT("A shot on + goes up"), Flow->Store->GetSettings().Difficulty, EETMDifficulty::Veteran);
	TestTrue(TEXT("The panel follows"), Mode->GetPanel()->GetBodyString().Contains(TEXT("Difficulty: Veteran")));
	Shoot(FName(*(Difficulty + TEXT(".Less"))));
	Shoot(FName(*(Difficulty + TEXT(".Less"))));
	TestEqual(TEXT("A shot on - goes down"), Flow->Store->GetSettings().Difficulty, EETMDifficulty::Assisted);

	for (int32 Page = 0; Page < FETMSettingsMenu::GetPages().Num(); ++Page)
	{
		for (const FName Id : Mode->GetPanel()->GetButtonIds())
		{
			const FVector At = Mode->GetPanel()->GetButtonBox(Id)->GetComponentLocation();
			for (UCannonComponent* Cannon : { Rig->LeftCannon.Get(), Rig->RightCannon.Get() })
			{
				const FRotator Aim = (At - Cannon->GetComponentLocation()).Rotation();
				TestTrue(FString::Printf(TEXT("%s reachable (pitch %.1f, yaw %.1f)"), *Id.ToString(), Aim.Pitch, Aim.Yaw),
					Aim.Pitch > -25.f && Aim.Pitch < 40.f && FMath::Abs(Aim.Yaw) < 60.f);
			}
		}
		Shoot(TEXT("SettingsPage"));
	}
	TestTrue(TEXT("The pages go round"), Mode->GetPanel()->GetTitleString().Contains(TEXT("1/4")));
	Shoot(TEXT("SettingsBack"));
	TestEqual(TEXT("Back at the title"), Mode->GetPanel()->GetTitleString(), FString(TEXT("ENTER THE MATRICKS")));
	Shoot(TEXT("Start"));
	TestTrue(TEXT("The campaign still starts"), Flow->IsTransitioning());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSettingsPauseTest, "ETM.Settings.PausePages", ETMSettingsTestFlags)
bool FETMSettingsPauseTest::RunTest(const FString&)
{
	FStore Slots(TEXT("ETMTest_SettingsPause"));
	FWorld W;
	UETMInterruptionSubsystem* P = W.World->GetSubsystem<UETMInterruptionSubsystem>();
	UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(W.World);
	if (!P || !Flow) { AddError(TEXT("No pause or flow")); return false; }
	UETMSaveStore* RealStore = Flow->Store;
	UETMSaveStore* Store = Flow->Store = Slots.Make(); // never this machine's own settings
	P->GetSettingsMenu().bWriteDeviceSlots = false;
	ARigPlayerController* PC = W.World->SpawnActor<ARigPlayerController>();
	W.Tick(0.6f);

	ETMInput::FRawInput Raw;
	const auto Tap = [&](auto Press)
	{
		Raw = ETMInput::FRawInput();
		PC->ProcessRawInput(Raw, Frame72);
		Press(Raw);
		PC->ProcessRawInput(Raw, Frame72);
		Raw = ETMInput::FRawInput();
		PC->ProcessRawInput(Raw, Frame72);
	};
	const auto Stick = [](ETMInput::FRawInput& R) { R.bLeftStickClick = true; };
	Tap([](ETMInput::FRawInput& R) { R.bMenu = true; });
	TestTrue(TEXT("The pause panel offers the settings"), P->GetPausePanel() && P->GetPausePanel()->GetBodyString().Contains(TEXT("Settings")));
	Tap(Stick);
	TestTrue(TEXT("Left stick click opens them"), P->IsSettingsOpen() && P->GetPausePanel()->GetTitleString().Contains(TEXT("SETTINGS 1/4")));

	Tap([](ETMInput::FRawInput& R) { R.LeftTrigger = 1.f; });
	TestEqual(TEXT("Left trigger lowers the value"), Store->GetSettings().Difficulty, EETMDifficulty::Assisted);
	TestEqual(TEXT("... and the paused world has it already"), UETMPlayOptions::Get(W.World).Difficulty, EETMDifficulty::Assisted);
	TestTrue(TEXT("... without resuming"), P->GetPlayState() == EETMPlayState::Paused);
	Tap([](ETMInput::FRawInput& R) { R.RightTrigger = 1.f; });
	TestEqual(TEXT("Right trigger raises it"), Store->GetSettings().Difficulty, EETMDifficulty::Standard);
	Tap([](ETMInput::FRawInput& R) { R.bRightPrimary = true; });
	TestEqual(TEXT("A moves down"), P->GetSettingsMenu().GetRow(), 1);
	Tap([](ETMInput::FRawInput& R) { R.RightTrigger = 1.f; });
	TestTrue(TEXT("The marked row changes"), Store->GetSettings().bTargetAssistance);
	Tap([](ETMInput::FRawInput& R) { R.bLeftSecondary = true; });
	TestEqual(TEXT("Y moves up"), P->GetSettingsMenu().GetRow(), 0);

	Tap(Stick);
	TestEqual(TEXT("Left stick click goes back"), P->GetPausePanel()->GetTitleString(), FString(TEXT("PAUSED")));
	Tap(Stick);
	P->AddReason(EETMPauseReason::TrackingLost);
	TestEqual(TEXT("A lost controller takes the panel over"), P->GetPausePanel()->GetTitleString(), FString(TEXT("CONTROLLER LOST")));
	P->RemoveReason(EETMPauseReason::TrackingLost);
	Tap([](ETMInput::FRawInput& R) { R.RightTrigger = 1.f; });
	TestEqual(TEXT("Then the trigger resumes again"), P->GetPlayState(), EETMPlayState::Countdown);
	Flow->Store = RealStore;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSettingsRunTest, "ETM.Settings.RunCountsAsItsEasiestDifficulty", ETMSettingsTestFlags)
bool FETMSettingsRunTest::RunTest(const FString&)
{
	FStore Slots(TEXT("ETMTest_SettingsRun"));
	FWorld W;
	const TStrongObjectPtr<UETMCampaignFlow> Flow(NewObject<UETMCampaignFlow>());
	Flow->Store = Slots.Make();
	const auto Choose = [&Flow](EETMDifficulty D)
	{
		FETMSettings S = Flow->Store->GetSettings();
		S.Difficulty = D;
		Flow->Store->SetSettings(S);
	};
	Choose(EETMDifficulty::Veteran);
	Flow->BeginLevel(W.World, W.World->SpawnActor<AXRSeatedRigPawn>());
	TestEqual(TEXT("Starts as Veteran"), Flow->GetCurrentRun().Difficulty, EETMDifficulty::Veteran);
	Choose(EETMDifficulty::Assisted);
	Choose(EETMDifficulty::Veteran);
	TestEqual(TEXT("A visit to Assisted counts"), Flow->GetCurrentRun().Difficulty, EETMDifficulty::Assisted);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
