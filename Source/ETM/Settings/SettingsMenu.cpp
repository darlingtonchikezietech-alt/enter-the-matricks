#include "Settings/SettingsMenu.h"
#include "Settings/PlayOptions.h"
#include "Input/RigPlayerController.h"
#include "Player/XRSeatedRigPawn.h"
#include "Save/ETMSaveStore.h"
#include "ETM.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace
{
	constexpr float AimStepDeg = 2.5f;
	constexpr float SeatStepCm = 2.5f;

	FString OnOff(bool bOn) { return bOn ? TEXT("On") : TEXT("Off"); }
	FString Percent(float Value) { return Value <= 0.f ? FString(TEXT("Off")) : FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Value * 100.f)); }
	/** Whole steps, so repeated changes never drift. */
	float StepBy(float Value, int32 Direction, float Step, float Min, float Max)
	{
		return FMath::Clamp((FMath::RoundToInt(Value / Step) + Direction) * Step, Min, Max);
	}
}

void FETMSettingsMenu::Open(UWorld* InWorld, UETMSaveStore* InStore)
{
	World = InWorld;
	Store = InStore;
	PageIndex = 0;
	Row = 0;
}

const TArray<FETMSettingsMenu::FPage>& FETMSettingsMenu::GetPages()
{
	using O = EOption;
	static const TArray<FPage> Pages = {
		{ TEXT("GAME"), { O::Difficulty, O::TargetAssistance, O::AimSmoothing, O::VentMode, O::ControlScheme, O::SwapHands } },
		{ TEXT("COMFORT"), { O::SeatHeight, O::Haptics, O::ReducedFlash, O::Subtitles, O::SubtitleSize } },
		{ TEXT("SOUND"), { O::DialogueVolume, O::EffectsVolume, O::MusicVolume } },
		{ TEXT("AIM ANGLE"), { O::LeftAimPitch, O::LeftAimYaw, O::RightAimPitch, O::RightAimYaw, O::ResetAim } },
	};
	return Pages;
}

FString FETMSettingsMenu::GetTitle() const
{
	return FString::Printf(TEXT("SETTINGS %d/%d: %s"), PageIndex + 1, GetPages().Num(), GetPage().Title);
}

FString FETMSettingsMenu::GetLabel(EOption Option)
{
	switch (Option)
	{
	case EOption::Difficulty: return TEXT("Difficulty");
	case EOption::TargetAssistance: return TEXT("Aim assist");
	case EOption::AimSmoothing: return TEXT("Aim smoothing");
	case EOption::VentMode: return TEXT("Venting");
	case EOption::ControlScheme: return TEXT("Vent button");
	case EOption::SwapHands: return TEXT("Swap hands");
	case EOption::SeatHeight: return TEXT("Seat height");
	case EOption::Haptics: return TEXT("Vibration");
	case EOption::ReducedFlash: return TEXT("Reduced flash");
	case EOption::Subtitles: return TEXT("Subtitles");
	case EOption::SubtitleSize: return TEXT("Subtitle size");
	case EOption::DialogueVolume: return TEXT("Voices");
	case EOption::EffectsVolume: return TEXT("Effects");
	case EOption::MusicVolume: return TEXT("Music");
	case EOption::LeftAimPitch: return TEXT("Left hand up/down");
	case EOption::LeftAimYaw: return TEXT("Left hand sideways");
	case EOption::RightAimPitch: return TEXT("Right hand up/down");
	case EOption::RightAimYaw: return TEXT("Right hand sideways");
	case EOption::ResetAim: return TEXT("Reset aim angles");
	}
	return FString();
}

FString FETMSettingsMenu::GetValue(EOption Option) const
{
	const FETMSettings S = Read();
	const auto Angle = [this](bool bLeft, bool bPitch) -> FString
	{
		// Shown against the normal angle, so 0 means untouched.
		const AXRSeatedRigPawn* Rig = FindRig();
		if (!Rig) return TEXT("-");
		const FRotator Off = Rig->GetAimOffset(bLeft) - Rig->GetClass()->GetDefaultObject<AXRSeatedRigPawn>()->GetAimOffset(bLeft);
		return FString::Printf(TEXT("%+.1f"), (bPitch ? Off.Pitch : Off.Yaw) + 0.0);
	};
	switch (Option)
	{
	case EOption::Difficulty:
		return S.Difficulty == EETMDifficulty::Assisted ? TEXT("Assisted") : S.Difficulty == EETMDifficulty::Veteran ? TEXT("Veteran") : TEXT("Standard");
	case EOption::TargetAssistance: return OnOff(S.bTargetAssistance);
	case EOption::AimSmoothing: return Percent(S.AimSmoothing);
	case EOption::VentMode: return S.bToggleVent ? TEXT("Press on/off") : TEXT("Hold");
	case EOption::ControlScheme:
	{
		const ARigPlayerController* Controller = FindController();
		return Controller && Controller->GetControlScheme() == ERigControlScheme::ButtonVent ? TEXT("X and A") : TEXT("Grip");
	}
	case EOption::SwapHands: return OnOff(S.bSwapHands);
	case EOption::SeatHeight: return FString::Printf(TEXT("%+.1f cm"), S.SeatHeightCm);
	case EOption::Haptics: return Percent(S.HapticStrength);
	case EOption::ReducedFlash: return OnOff(S.bReducedFlash);
	case EOption::Subtitles: return OnOff(S.bSubtitles);
	case EOption::SubtitleSize: return Percent(S.SubtitleScale);
	case EOption::DialogueVolume: return Percent(S.DialogueVolume);
	case EOption::EffectsVolume: return Percent(S.EffectsVolume);
	case EOption::MusicVolume: return Percent(S.MusicVolume) + TEXT(" (no music yet)");
	case EOption::LeftAimPitch: return Angle(true, true);
	case EOption::LeftAimYaw: return Angle(true, false);
	case EOption::RightAimPitch: return Angle(false, true);
	case EOption::RightAimYaw: return Angle(false, false);
	case EOption::ResetAim: return FString();
	}
	return FString();
}

void FETMSettingsMenu::Change(EOption Option, int32 Direction)
{
	Direction = Direction < 0 ? -1 : 1;
	FETMSettings S = Read();
	switch (Option)
	{
	case EOption::Difficulty: S.Difficulty = static_cast<EETMDifficulty>((static_cast<int32>(S.Difficulty) + Direction + 3) % 3); break;
	case EOption::TargetAssistance: S.bTargetAssistance = !S.bTargetAssistance; break;
	case EOption::AimSmoothing: S.AimSmoothing = StepBy(S.AimSmoothing, Direction, 0.25f, 0.f, 1.f); break;
	case EOption::VentMode: S.bToggleVent = !S.bToggleVent; break;
	case EOption::SwapHands: S.bSwapHands = !S.bSwapHands; break;
	case EOption::SeatHeight: S.SeatHeightCm = StepBy(S.SeatHeightCm, Direction, SeatStepCm, -25.f, 25.f); break;
	case EOption::Haptics: S.HapticStrength = StepBy(S.HapticStrength, Direction, 0.25f, 0.f, 1.f); break;
	case EOption::ReducedFlash: S.bReducedFlash = !S.bReducedFlash; break;
	case EOption::Subtitles: S.bSubtitles = !S.bSubtitles; break;
	case EOption::SubtitleSize: S.SubtitleScale = StepBy(S.SubtitleScale, Direction, 0.25f, 0.5f, 2.f); break;
	case EOption::DialogueVolume: S.DialogueVolume = StepBy(S.DialogueVolume, Direction, 0.1f, 0.f, 1.f); break;
	case EOption::EffectsVolume: S.EffectsVolume = StepBy(S.EffectsVolume, Direction, 0.1f, 0.f, 1.f); break;
	case EOption::MusicVolume: S.MusicVolume = StepBy(S.MusicVolume, Direction, 0.1f, 0.f, 1.f); break;

	case EOption::ControlScheme:
		if (ARigPlayerController* Controller = FindController())
		{
			Controller->SetControlScheme(Controller->GetControlScheme() == ERigControlScheme::GripVent ? ERigControlScheme::ButtonVent : ERigControlScheme::GripVent, bWriteDeviceSlots);
		}
		return;
	case EOption::LeftAimPitch:
	case EOption::LeftAimYaw:
	case EOption::RightAimPitch:
	case EOption::RightAimYaw:
	case EOption::ResetAim:
		if (AXRSeatedRigPawn* Rig = FindRig())
		{
			if (Option == EOption::ResetAim)
			{
				Rig->ResetAimOffsets();
			}
			else
			{
				const bool bLeft = Option == EOption::LeftAimPitch || Option == EOption::LeftAimYaw;
				const bool bPitch = Option == EOption::LeftAimPitch || Option == EOption::RightAimPitch;
				FRotator Offset = Rig->GetAimOffset(bLeft);
				(bPitch ? Offset.Pitch : Offset.Yaw) += Direction * AimStepDeg;
				Rig->SetAimOffset(bLeft, Offset);
			}
			if (bWriteDeviceSlots) Rig->SaveCalibration();
		}
		return;
	}
	Write(S);
	UE_LOG(LogETM, Display, TEXT("Setting changed: %s = %s"), *GetLabel(Option), *GetValue(Option));
}

void FETMSettingsMenu::NextPage()
{
	PageIndex = (PageIndex + 1) % GetPages().Num();
	Row = 0;
}

void FETMSettingsMenu::MoveRow(int32 Direction)
{
	Row += Direction < 0 ? -1 : 1;
	if (Row >= GetPage().Options.Num())
	{
		NextPage();
	}
	else if (Row < 0)
	{
		PageIndex = (PageIndex + GetPages().Num() - 1) % GetPages().Num();
		Row = GetPage().Options.Num() - 1;
	}
}

FETMSettings FETMSettingsMenu::Read() const
{
	return Store.IsValid() ? Store->GetSettings() : UETMPlayOptions::Get(World.Get());
}

void FETMSettingsMenu::Write(const FETMSettings& Settings)
{
	if (Store.IsValid())
	{
		Store->SetSettings(Settings);
		Store->ApplySettings(World.Get());
	}
	else if (UETMPlayOptions* Options = World.IsValid() ? World->GetSubsystem<UETMPlayOptions>() : nullptr)
	{
		Options->Set(Settings);
	}
}

AXRSeatedRigPawn* FETMSettingsMenu::FindRig() const
{
	if (!World.IsValid()) return nullptr;
	TActorIterator<AXRSeatedRigPawn> First(World.Get());
	return First ? *First : nullptr;
}

ARigPlayerController* FETMSettingsMenu::FindController() const
{
	if (!World.IsValid()) return nullptr;
	TActorIterator<ARigPlayerController> First(World.Get());
	return First ? *First : nullptr;
}
