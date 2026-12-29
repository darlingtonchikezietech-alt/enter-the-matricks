#include "Platform/InterruptionSubsystem.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/CampaignFlowSubsystem.h"
#include "Core/Flow/ETMMenuPanel.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "Input/RigPlayerController.h"
#include "Player/XRSeatedRigPawn.h"
#include "Save/ETMSaveStore.h"
#include "ETM.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "MotionControllerComponent.h"

void UETMInterruptionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	BindPlatformEvents();
}

void UETMInterruptionSubsystem::Deinitialize()
{
	UnbindPlatformEvents();
	PausePanel = nullptr; // the world is going away with it
	Super::Deinitialize();
}

void UETMInterruptionSubsystem::BindPlatformEvents()
{
	// Events raised by the engine's OpenXR plugin and the platform layer. They can arrive outside the
	// game thread's normal flow but always on the game thread, so they only flip flags here.
	const auto Add = [this](EETMPauseReason Reason) { return [this, Reason] { AddReason(Reason); }; };
	const auto Remove = [this](EETMPauseReason Reason) { return [this, Reason] { RemoveReason(Reason); }; };
	PlatformHandles.Add(FCoreDelegates::VRHeadsetRemovedFromHead.AddWeakLambda(this, Add(EETMPauseReason::HeadsetRemoved)));
	PlatformHandles.Add(FCoreDelegates::VRHeadsetPutOnHead.AddWeakLambda(this, Remove(EETMPauseReason::HeadsetRemoved)));
	PlatformHandles.Add(FCoreDelegates::VRHeadsetLost.AddWeakLambda(this, Add(EETMPauseReason::Background)));
	PlatformHandles.Add(FCoreDelegates::VRHeadsetReconnected.AddWeakLambda(this, Remove(EETMPauseReason::Background)));
	PlatformHandles.Add(FCoreDelegates::ApplicationWillDeactivateDelegate.AddWeakLambda(this, Add(EETMPauseReason::Background)));
	PlatformHandles.Add(FCoreDelegates::ApplicationHasReactivatedDelegate.AddWeakLambda(this, Remove(EETMPauseReason::Background)));
	PlatformHandles.Add(FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddWeakLambda(this, Add(EETMPauseReason::Background)));
	PlatformHandles.Add(FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddWeakLambda(this, Remove(EETMPauseReason::Background)));
}

void UETMInterruptionSubsystem::UnbindPlatformEvents()
{
	FCoreDelegates::VRHeadsetRemovedFromHead.RemoveAll(this);
	FCoreDelegates::VRHeadsetPutOnHead.RemoveAll(this);
	FCoreDelegates::VRHeadsetLost.RemoveAll(this);
	FCoreDelegates::VRHeadsetReconnected.RemoveAll(this);
	FCoreDelegates::ApplicationWillDeactivateDelegate.RemoveAll(this);
	FCoreDelegates::ApplicationHasReactivatedDelegate.RemoveAll(this);
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.RemoveAll(this);
	FCoreDelegates::ApplicationHasEnteredForegroundDelegate.RemoveAll(this);
	PlatformHandles.Reset();
}

// ---------------------------------------------------------------------------------------------
// Reasons and state
// ---------------------------------------------------------------------------------------------

void UETMInterruptionSubsystem::AddReason(EETMPauseReason Reason)
{
	if (Reason == EETMPauseReason::None) return;
	const bool bWasClear = Reasons == EETMPauseReason::None;
	Reasons |= Reason;
	if (Reason != EETMPauseReason::Menu) SetSettingsOpen(false); // the panel has something more urgent to say
	// Immediate pause (bible section 11). An interruption during the countdown cancels it.
	if (bWasClear || PlayState == EETMPlayState::Countdown)
	{
		UE_LOG(LogETM, Display, TEXT("Paused: reason %d"), static_cast<int32>(Reason));
		SetPlayState(EETMPlayState::Paused);
	}
	else
	{
		UpdatePausePanel(); // already paused: the panel names the new reason
	}
}

void UETMInterruptionSubsystem::RemoveReason(EETMPauseReason Reason)
{
	if (!EnumHasAnyFlags(Reasons, Reason)) return;
	Reasons &= ~Reason;
	if (Reasons == EETMPauseReason::None && PlayState == EETMPlayState::Paused && !bLeaving)
	{
		// Never straight back into combat: an explicit countdown first (bible section 11).
		CountdownRemaining = CountdownSeconds;
		SetPlayState(EETMPlayState::Countdown);
	}
	else
	{
		UpdatePausePanel(); // still paused for another reason: show that one
	}
}

void UETMInterruptionSubsystem::ToggleMenuPause()
{
	if (bLeaving) return;
	bConfirmingMainMenu = false;
	SetSettingsOpen(false);
	if (HasReason(EETMPauseReason::Menu)) ResumeFromMenu(); else OpenPauseMenu();
}

void UETMInterruptionSubsystem::SetPlayState(EETMPlayState NewState)
{
	if (NewState == PlayState) return;
	PlayState = NewState;
	ApplyWorldPause(NewState != EETMPlayState::Running);
	UpdatePausePanel();
	OnPlayStateChanged.Broadcast(NewState);
}

// ---------------------------------------------------------------------------------------------
// Pause panel (T-0059)
// ---------------------------------------------------------------------------------------------

void UETMInterruptionSubsystem::UpdatePausePanel()
{
	UWorld* World = GetWorld();
	if (PlayState == EETMPlayState::Running || !World)
	{
		if (IsValid(PausePanel)) PausePanel->Destroy();
		PausePanel = nullptr;
		PanelStatus.Reset();
		bConfirmingMainMenu = false;
		ShownCountdownSeconds = -1;
		return;
	}

	const bool bNewPanel = !IsValid(PausePanel);
	if (bNewPanel)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		PausePanel = World->SpawnActor<AETMMenuPanel>(Params);
		if (!PausePanel) return;
	}

	const FString Choices = TEXT("A / X    Recenter\nB / Y    Forward re-anchor");
	const UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(this);
	FString Title;
	FString Body;
	if (bLeaving)
	{
		Title = TEXT("RETURNING TO MAIN MENU");
	}
	else if (PlayState == EETMPlayState::Countdown)
	{
		ShownCountdownSeconds = FMath::Max(1, FMath::CeilToInt(CountdownRemaining));
		Title = FString::Printf(TEXT("RESUMING IN %d"), ShownCountdownSeconds);
		Body = TEXT("Menu    Pause again");
	}
	else
	{
		ShownCountdownSeconds = -1;
		if (HasReason(EETMPauseReason::TrackingLost))
		{
			Title = TEXT("CONTROLLER LOST");
			Body = TEXT("Bring both controllers back into view\n") + Choices;
		}
		else if (HasReason(EETMPauseReason::HeadsetRemoved))
		{
			Title = TEXT("HEADSET OFF");
			Body = TEXT("Put the headset back on to continue");
		}
		else if (HasReason(EETMPauseReason::SystemFocus) || HasReason(EETMPauseReason::Background))
		{
			Title = TEXT("PAUSED BY SYSTEM");
			Body = TEXT("Close the system menu to continue\n") + Choices;
		}
		else if (bConfirmingMainMenu)
		{
			Title = TEXT("GO TO MAIN MENU?");
			const bool bSaved = Flow && Flow->GetStage() == EETMFlowStage::Level && Flow->GetSavedLevel() == Flow->GetLevelIndex();
			Body = bSaved ? TEXT("CONTINUE there brings you back to your last checkpoint") : TEXT("Your progress in this level will be lost");
			Body += TEXT("\nRight stick click    Yes, main menu\nTrigger    No, go back");
		}
		else if (bSettingsOpen)
		{
			Title = SettingsMenu.GetTitle();
			const TArray<FETMSettingsMenu::EOption>& Options = SettingsMenu.GetPage().Options;
			for (int32 i = 0; i < Options.Num(); ++i)
			{
				const FString Value = SettingsMenu.GetValue(Options[i]);
				const FString Line = FETMSettingsMenu::GetLabel(Options[i]) + (Value.IsEmpty() ? FString() : TEXT(": ") + Value);
				Body += i == SettingsMenu.GetRow() ? TEXT(">  ") + Line + TEXT("  <\n") : Line + TEXT("\n");
			}
			Body += TEXT("\nTriggers    Left less, right more\nY / B    Up        X / A    Down\nLeft stick click    Back");
		}
		else
		{
			Title = TEXT("PAUSED");
			Body = TEXT("Trigger    Resume\n") + Choices + TEXT("\nLeft stick click    Settings");
			if (Flow && Flow->CanReturnToTitle()) Body += TEXT("\nRight stick click    Main menu");
		}
	}
	if (!PanelStatus.IsEmpty() && !bConfirmingMainMenu && !bLeaving && !bSettingsOpen) Body += TEXT("\n\n") + PanelStatus;
	PausePanel->Setup(FText::FromString(Title), Body, {});

	if (bNewPanel) PlacePausePanel();
}

void UETMInterruptionSubsystem::PlacePausePanel()
{
	UWorld* World = GetWorld();
	if (!IsValid(PausePanel) || !World) return;

	// Where the player is looking: the rig's headset camera, else the first player's view point.
	FVector Eye = FVector::ZeroVector;
	FRotator View = FRotator::ZeroRotator;
	if (const AXRSeatedRigPawn* Rig = FindRig(); Rig && Rig->Camera)
	{
		Eye = Rig->Camera->GetComponentLocation();
		View = Rig->Camera->GetComponentRotation();
	}
	else if (APlayerController* PC = World->GetFirstPlayerController())
	{
		PC->GetPlayerViewPoint(Eye, View);
	}

	// Level with the head, straight ahead, facing back at the player (the panel's +X faces the viewer).
	const FRotator Ahead(0.f, View.Yaw, 0.f);
	PausePanel->SetActorLocationAndRotation(Eye + Ahead.Vector() * PausePanelDistance + FVector(0.f, 0.f, -25.f), Ahead + FRotator(0.f, 180.f, 0.f));
}

void UETMInterruptionSubsystem::HandlePauseMenuAction(ERigPauseMenuAction Action)
{
	if (bLeaving || Action == ERigPauseMenuAction::None) return;
	if (Action == ERigPauseMenuAction::MainMenu)
	{
		HandleMainMenuChoice();
		return;
	}
	if (bConfirmingMainMenu)
	{
		// Any other button answers "no": back to the pause panel, without also resuming or recentring.
		bConfirmingMainMenu = false;
		UpdatePausePanel();
		return;
	}
	switch (Action)
	{
	case ERigPauseMenuAction::Settings:
		SetSettingsOpen(!bSettingsOpen);
		return;
	case ERigPauseMenuAction::SettingsDown:
	case ERigPauseMenuAction::SettingsUp:
	case ERigPauseMenuAction::SettingsLess:
	case ERigPauseMenuAction::SettingsMore:
		if (!bSettingsOpen) return;
		if (Action == ERigPauseMenuAction::SettingsDown || Action == ERigPauseMenuAction::SettingsUp)
		{
			SettingsMenu.MoveRow(Action == ERigPauseMenuAction::SettingsUp ? -1 : 1);
		}
		else
		{
			SettingsMenu.Change(SettingsMenu.GetSelected(), Action == ERigPauseMenuAction::SettingsLess ? -1 : 1);
		}
		UpdatePausePanel();
		return;
	case ERigPauseMenuAction::Resume:
		if (HasReason(EETMPauseReason::Menu)) ResumeFromMenu();
		return;
	case ERigPauseMenuAction::Recenter:
		PanelStatus = RequestRecenter() ? TEXT("Recentred") : TEXT("Recenter needs the headset on");
		break;
	case ERigPauseMenuAction::ForwardReAnchor:
		PanelStatus = RequestForwardReAnchor() ? TEXT("Forward re-aligned") : TEXT("Re-anchor needs the headset on");
		break;
	default:
		return;
	}
	UE_LOG(LogETM, Display, TEXT("Pause panel: %s"), *PanelStatus);
	bReplacePanel = true; // the camera picks up the new origin on the next frame
	UpdatePausePanel();
}

void UETMInterruptionSubsystem::SetSettingsOpen(bool bOpen)
{
	if (bOpen && (PlayState != EETMPlayState::Paused || Reasons != EETMPauseReason::Menu)) return;
	if (bOpen == bSettingsOpen) return;
	bSettingsOpen = bOpen;
	if (BoundController.IsValid()) BoundController->SetPauseSettingsOpen(bOpen);
	if (bOpen)
	{
		const UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(this);
		SettingsMenu.Open(GetWorld(), Flow ? Flow->Store : nullptr);
	}
	if (PlayState != EETMPlayState::Running) UpdatePausePanel();
}

void UETMInterruptionSubsystem::HandleMainMenuChoice()
{
	if (bSettingsOpen) return;
	UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(this);
	// Only from the pause menu itself: not during the countdown, nor under a lost controller or system pause.
	if (PlayState != EETMPlayState::Paused || Reasons != EETMPauseReason::Menu || !Flow || !Flow->CanReturnToTitle()) return;
	if (!bConfirmingMainMenu)
	{
		bConfirmingMainMenu = true;
	}
	else if (Flow->ReturnToTitle())
	{
		bConfirmingMainMenu = false;
		bLeaving = true; // the title's world brings its own, unpaused, subsystem
		UE_LOG(LogETM, Display, TEXT("Pause panel: returning to the main menu"));
	}
	UpdatePausePanel();
}

void UETMInterruptionSubsystem::ApplyWorldPause(bool bPause)
{
	UWorld* World = GetWorld();
	AWorldSettings* Settings = World ? World->GetWorldSettings() : nullptr;
	if (!Settings) return;

	// The engine's world pause: actors and components stop ticking unless they opt in, so all gameplay
	// timers and attack countdowns freeze together. A dedicated player state is the "pauser", exactly as
	// the game mode does for a pausing player, so it works with or without a game mode.
	if (bPause)
	{
		if (!Pauser)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			Pauser = World->SpawnActor<APlayerState>(Params);
		}
		Settings->SetPauserPlayerState(Pauser);
	}
	else if (Settings->GetPauserPlayerState() == Pauser)
	{
		Settings->SetPauserPlayerState(nullptr);
	}
}

// ---------------------------------------------------------------------------------------------
// Per-frame watch (runs while paused too)
// ---------------------------------------------------------------------------------------------

AXRSeatedRigPawn* UETMInterruptionSubsystem::FindRig() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;
	// First rig in the world. (No one-pass loop: Clang rejects those on Android, T-0054.)
	TActorIterator<AXRSeatedRigPawn> First(World);
	return First ? *First : nullptr;
}

void UETMInterruptionSubsystem::BindMenuButton()
{
	if (BoundController.IsValid() || !GetWorld()) return;
	TActorIterator<ARigPlayerController> First(GetWorld());
	if (First)
	{
		First->OnPauseRequested.AddUniqueDynamic(this, &UETMInterruptionSubsystem::HandleMenuButton);
		First->OnPauseMenuAction.AddUniqueDynamic(this, &UETMInterruptionSubsystem::HandlePauseMenuAction);
		BoundController = *First;
	}
}

void UETMInterruptionSubsystem::HandleMenuButton()
{
	ToggleMenuPause();
}

void UETMInterruptionSubsystem::UpdateTrackingWatch(bool bHeadsetActive, bool bLeftTracked, bool bRightTracked, float DeltaTime)
{
	if (!bHeadsetActive)
	{
		// No headset (editor, desktop preview): nothing to watch, and nothing left raised by an old loss.
		TrackingLostFor = 0.f;
		RemoveReason(EETMPauseReason::TrackingLost);
		return;
	}
	const bool bBoth = bLeftTracked && bRightTracked;
	if (!bTrackingEstablished)
	{
		bTrackingEstablished = bBoth; // ignore the start-up frames before the controllers are found
		return;
	}
	if (bBoth)
	{
		TrackingLostFor = 0.f;
		RemoveReason(EETMPauseReason::TrackingLost);
		return;
	}
	// Losing either controller loses a cannon, so either one counts.
	TrackingLostFor += DeltaTime;
	if (TrackingLostFor >= TrackingLossGraceSeconds) AddReason(EETMPauseReason::TrackingLost);
}

void UETMInterruptionSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	BindTimer -= DeltaTime;
	if (BindTimer <= 0.f)
	{
		BindTimer = 0.5f;
		BindMenuButton();
	}

	// Live platform state.
	const bool bHeadsetActive = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
	if (bHeadsetActive)
	{
		// The OpenXR session drops focus for the system menu, the guardian, or the headset going idle.
		if (FApp::HasVRFocus()) RemoveReason(EETMPauseReason::SystemFocus); else AddReason(EETMPauseReason::SystemFocus);
	}
	const AXRSeatedRigPawn* Rig = FindRig();
	UpdateTrackingWatch(bHeadsetActive && Rig && bWatchTracking,
		Rig && Rig->LeftController && Rig->LeftController->IsTracked(),
		Rig && Rig->RightController && Rig->RightController->IsTracked(), DeltaTime);

	if (PlayState == EETMPlayState::Countdown)
	{
		CountdownRemaining -= DeltaTime;
		if (CountdownRemaining <= 0.f)
		{
			CountdownRemaining = 0.f;
			SetPlayState(EETMPlayState::Running);
		}
		else if (FMath::Max(1, FMath::CeilToInt(CountdownRemaining)) != ShownCountdownSeconds)
		{
			UpdatePausePanel();
		}
	}
	if (bReplacePanel)
	{
		bReplacePanel = false;
		PlacePausePanel();
	}
}

// ---------------------------------------------------------------------------------------------
// Pause-menu actions
// ---------------------------------------------------------------------------------------------

bool UETMInterruptionSubsystem::RequestRecenter()
{
	if (!IsGameplayPaused()) return false;
	AXRSeatedRigPawn* Rig = FindRig();
	return Rig && Rig->Recenter();
}

bool UETMInterruptionSubsystem::RequestForwardReAnchor()
{
	if (!IsGameplayPaused()) return false;
	AXRSeatedRigPawn* Rig = FindRig();
	return Rig && Rig->ForwardReAnchor();
}
