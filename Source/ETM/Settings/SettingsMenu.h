// FETMSettingsMenu: the list of options, what each one is set to, and what a step up or down does. The title panel
// (shot with the cannons) and the pause panel (worked with the controller buttons) both draw this one list.
// Every change is saved and takes effect at once. Spec: bible sections 6 and 11. Owned by T-0082.
#pragma once

#include "CoreMinimal.h"
#include "Save/SaveTypes.h"

class AXRSeatedRigPawn;
class ARigPlayerController;
class UETMSaveStore;

struct ETM_API FETMSettingsMenu
{
	enum class EOption : uint8
	{
		Difficulty, TargetAssistance, AimSmoothing, VentMode, ControlScheme, SwapHands,
		SeatHeight, Haptics, ReducedFlash, Subtitles, SubtitleSize,
		DialogueVolume, EffectsVolume, MusicVolume,
		LeftAimPitch, LeftAimYaw, RightAimPitch, RightAimYaw, ResetAim,
	};
	struct FPage
	{
		const TCHAR* Title;
		TArray<EOption> Options;
	};

	/** World to change, and the store that keeps the settings. */
	void Open(UWorld* InWorld, UETMSaveStore* InStore);

	static const TArray<FPage>& GetPages();
	const FPage& GetPage() const { return GetPages()[PageIndex]; }
	int32 GetPageIndex() const { return PageIndex; }
	int32 GetRow() const { return Row; }
	/** "SETTINGS 1/4: GAME" */
	FString GetTitle() const;

	static FString GetLabel(EOption Option);
	FString GetValue(EOption Option) const;
	/** One step down (-1) or up (+1), saved and applied. On/off options and lists go round. */
	void Change(EOption Option, int32 Direction);

	void NextPage();
	/** Moves the marked row; past the end of a page it goes on to the next one. */
	void MoveRow(int32 Direction);
	EOption GetSelected() const { return GetPage().Options[Row]; }

	/** Off in tests: the aim angles and the vent button live in their own save slots, which belong to the real player. */
	bool bWriteDeviceSlots = true;

private:
	FETMSettings Read() const;
	void Write(const FETMSettings& Settings);
	AXRSeatedRigPawn* FindRig() const;
	ARigPlayerController* FindController() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UETMSaveStore> Store;
	int32 PageIndex = 0;
	int32 Row = 0;
};
