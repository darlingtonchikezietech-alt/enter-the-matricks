#include "Input/RigPlayerController.h"
#include "Settings/PlayOptions.h"
#include "Input/RigInputSaveGame.h"
#include "Save/ETMSaveStore.h"
#include "Player/XRSeatedRigPawn.h"
#include "ETM.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"

ARigPlayerController::ARigPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
}

UInputAction* ARigPlayerController::MakeAction(const TCHAR* Name, bool bAnalog)
{
	UInputAction* Action = NewObject<UInputAction>(this, FName(Name));
	Action->ValueType = bAnalog ? EInputActionValueType::Axis1D : EInputActionValueType::Boolean;
	return Action;
}

const UInputMappingContext* ARigPlayerController::GetOrBuildMappingContext()
{
	if (MappingContext) return MappingContext;

	MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Rig"));

	// Quest 2 Touch controllers through the OpenXR Oculus Touch profile.
	// The thumbstick axes are not mapped: both sticks are unassigned in combat (P-11).
	const auto Map = [this](TObjectPtr<UInputAction>& Slot, const TCHAR* Name, bool bAnalog, const FKey& Key)
	{
		Slot = MakeAction(Name, bAnalog);
		MappingContext->MapKey(Slot, Key);
	};
	Map(LeftTriggerAction,     TEXT("IA_LeftTrigger"),     true,  EKeys::OculusTouch_Left_Trigger_Axis);
	Map(RightTriggerAction,    TEXT("IA_RightTrigger"),    true,  EKeys::OculusTouch_Right_Trigger_Axis);
	Map(LeftGripAction,        TEXT("IA_LeftGrip"),        true,  EKeys::OculusTouch_Left_Grip_Axis);
	Map(RightGripAction,       TEXT("IA_RightGrip"),       true,  EKeys::OculusTouch_Right_Grip_Axis);
	Map(LeftPrimaryAction,     TEXT("IA_LeftPrimary"),     false, EKeys::OculusTouch_Left_X_Click);
	Map(RightPrimaryAction,    TEXT("IA_RightPrimary"),    false, EKeys::OculusTouch_Right_A_Click);
	Map(LeftSecondaryAction,   TEXT("IA_LeftSecondary"),   false, EKeys::OculusTouch_Left_Y_Click);
	Map(RightSecondaryAction,  TEXT("IA_RightSecondary"),  false, EKeys::OculusTouch_Right_B_Click);
	Map(LeftStickClickAction,  TEXT("IA_LeftStickClick"),  false, EKeys::OculusTouch_Left_Thumbstick_Click);
	Map(RightStickClickAction, TEXT("IA_RightStickClick"), false, EKeys::OculusTouch_Right_Thumbstick_Click);
	Map(MenuAction,            TEXT("IA_Menu"),            false, EKeys::OculusTouch_Left_Menu_Click);
	return MappingContext;
}

void ARigPlayerController::BeginPlay()
{
	Super::BeginPlay();

	LoadSavedScheme();

	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			Subsystem->AddMappingContext(GetOrBuildMappingContext(), 0);
		}
	}
}

void ARigPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	LogVentStats();
	Super::EndPlay(EndPlayReason);
}

ETMInput::FRawInput ARigPlayerController::ReadRawInput() const
{
	ETMInput::FRawInput Raw;
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	const UEnhancedPlayerInput* Input = Subsystem ? Subsystem->GetPlayerInput() : nullptr;
	if (!Input || !MappingContext) return Raw;

	const auto Axis = [Input](const UInputAction* Action) { return Input->GetActionValue(Action).Get<float>(); };
	const auto Button = [Input](const UInputAction* Action) { return Input->GetActionValue(Action).Get<bool>(); };

	Raw.LeftTrigger = Axis(LeftTriggerAction);
	Raw.RightTrigger = Axis(RightTriggerAction);
	Raw.LeftGrip = Axis(LeftGripAction);
	Raw.RightGrip = Axis(RightGripAction);
	Raw.bLeftPrimary = Button(LeftPrimaryAction);
	Raw.bRightPrimary = Button(RightPrimaryAction);
	Raw.bLeftSecondary = Button(LeftSecondaryAction);
	Raw.bRightSecondary = Button(RightSecondaryAction);
	Raw.bLeftStickClick = Button(LeftStickClickAction);
	Raw.bRightStickClick = Button(RightStickClickAction);
	Raw.bMenu = Button(MenuAction);
	return Raw;
}

void ARigPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	ProcessRawInput(InputOverride.IsSet() ? InputOverride.GetValue() : ReadRawInput(), DeltaTime);
}

void ARigPlayerController::LogTrigger(int32 Hand, bool bFire, float Trigger, float Grip, float DeltaTime)
{
	const TCHAR* Name = Hand == 0 ? TEXT("Left") : TEXT("Right");
	TriggerStateSeconds[Hand] += DeltaTime;
	LowestTrigger[Hand] = FMath::Min(LowestTrigger[Hand], Trigger);
	if (bFire == bTriggerWasDown[Hand]) return;
	// A gap whose lowest reading stays well above 0 is a finger that eased off, not one that let go.
	if (bFire)
	{
		UE_LOG(LogETM, Display, TEXT("%s trigger down after %.2f s up (lowest %.2f), grip %.2f"), Name, TriggerStateSeconds[Hand], LowestTrigger[Hand], Grip);
	}
	else
	{
		UE_LOG(LogETM, Display, TEXT("%s trigger up at %.2f after %.2f s held, grip %.2f"), Name, Trigger, TriggerStateSeconds[Hand], Grip);
	}
	bTriggerWasDown[Hand] = bFire;
	TriggerStateSeconds[Hand] = 0.f;
	LowestTrigger[Hand] = Trigger;
}

void ARigPlayerController::ProcessRawInput(const ETMInput::FRawInput& Raw, float DeltaTime)
{
	const UWorld* World = GetWorld();
	if (World && World->IsPaused())
	{
		if (!bWasPaused)
		{
			bWasPaused = true;
			Router.BeginPause();
			// Let go of everything the rig was doing, so nothing is still held when play resumes.
			if (AXRSeatedRigPawn* Rig = Cast<AXRSeatedRigPawn>(GetPawn()))
			{
				Rig->SetTrigger(true, false);
				Rig->SetTrigger(false, false);
				Rig->SetVent(true, false);
				Rig->SetVent(false, false);
			}
		}
		bool bMenuPressed = false;
		const ERigPauseMenuAction Action = Router.StepPaused(Raw, bMenuPressed);
		if (bMenuPressed) OnPauseRequested.Broadcast();
		else if (Action != ERigPauseMenuAction::None) OnPauseMenuAction.Broadcast(Action);
		return;
	}
	bWasPaused = false;

	const FETMSettings& Options = UETMPlayOptions::Get(this);
	Router.bToggleVent = Options.bToggleVent && !InputOverride.IsSet(); // the soak pilot plays with the plain controls
	Router.bSwapHands = Options.bSwapHands && !InputOverride.IsSet();
	const ETMInput::FCommands Commands = Router.Step(Raw, DeltaTime);
	LogTrigger(0, Commands.bFireLeft, Raw.LeftTrigger, Raw.LeftGrip, DeltaTime);
	LogTrigger(1, Commands.bFireRight, Raw.RightTrigger, Raw.RightGrip, DeltaTime);

	if (AXRSeatedRigPawn* Rig = Cast<AXRSeatedRigPawn>(GetPawn()))
	{
		Rig->SetTrigger(true, Commands.bFireLeft);
		Rig->SetTrigger(false, Commands.bFireRight);
		Rig->SetVent(true, Commands.bVentLeft);
		Rig->SetVent(false, Commands.bVentRight);
		if (Commands.bBracePressed)
		{
			Rig->ActivateBrace();
		}
		if (Commands.bMissileLeftPressed) Rig->FireMissile(true);   // Y
		if (Commands.bMissileRightPressed) Rig->FireMissile(false); // B
	}
	if (Commands.bConfirmPressed) OnConfirmInteraction.Broadcast();
	if (Commands.bPausePressed) OnPauseRequested.Broadcast();
}

void ARigPlayerController::SetControlScheme(ERigControlScheme NewScheme, bool bSave)
{
	if (NewScheme != Router.GetScheme())
	{
		Router.SetScheme(NewScheme);
		OnControlSchemeChanged.Broadcast(NewScheme);
	}
	if (bSave)
	{
		URigInputSaveGame* Save = NewObject<URigInputSaveGame>();
		Save->ControlScheme = NewScheme;
		// Checked format with a backup copy: a damaged file can make the engine's own loader crash (T-0052).
		if (!UETMSaveStore::SaveChecked(Save, URigInputSaveGame::SlotName()))
		{
			UE_LOG(LogETM, Warning, TEXT("Could not write input save slot '%s'."), URigInputSaveGame::SlotName());
		}
	}
}

void ARigPlayerController::LoadSavedScheme()
{
	const URigInputSaveGame* Save = Cast<URigInputSaveGame>(UETMSaveStore::LoadChecked(URigInputSaveGame::SlotName()));
	if (Save && Save->Version == URigInputSaveGame::CurrentVersion)
	{
		SetControlScheme(Save->ControlScheme, /*bSave*/ false);
	}
}

void ARigPlayerController::LogVentStats() const
{
	for (const ERigControlScheme Scheme : { ERigControlScheme::GripVent, ERigControlScheme::ButtonVent })
	{
		const FRigVentStats& S = Router.GetStats(Scheme);
		if (S.PlaySeconds <= 0.f) continue;
		UE_LOG(LogETM, Display,
			TEXT("VentStats scheme=%s seconds=%.1f vents=%d whileFiring=%d short=%d suspect=%d suspectPerMinute=%.2f suspectFraction=%.2f"),
			Scheme == ERigControlScheme::GripVent ? TEXT("GripVent") : TEXT("ButtonVent"),
			S.PlaySeconds, S.VentActivations, S.VentsWhileFiring, S.ShortVents, S.SuspectVents,
			S.GetSuspectVentsPerMinute(), S.GetSuspectFraction());
	}
}
