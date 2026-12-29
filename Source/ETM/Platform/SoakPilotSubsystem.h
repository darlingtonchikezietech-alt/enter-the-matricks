// UETMSoakPilotSubsystem: plays the campaign by itself, over and over, for performance and soak runs (T-0024).
// Bible section 14 asks for a 30-minute repeated-combat soak on the headset; this makes every run the same kind
// of combat without anyone wearing it. Off unless asked for, and the command is not in Shipping builds:
//   ETM.Soak 1   start     ETM.Soak 1 Assisted|Veteran   start on that difficulty     ETM.Soak 0   stop
//   ETM.Soak 1 Standard Continue   with a save of its own, so a run that is cut short is continued by the next one
//   ETM.Soak 1 Standard Lose       loses once in every phase, by turns the rig and the objective, and retries
// It always plays with default settings, whatever the player has chosen.
// Tools/Perf/perf_capture.py sends these. While on it goes through the real input path (triggers, grips, B/Y) and
// the real flow, aims at live enemies, ignores controller tracking, and keeps results out of the player's save.
// It does not change damage, health or spawns, so it can lose; the level then retries as it does for a player.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Input/RigInputModel.h"
#include "Core/Flow/CampaignFlowTypes.h"
#include "Save/SaveTypes.h"
#include "SoakPilotSubsystem.generated.h"

class AEnemyBase;
class AXRSeatedRigPawn;
class UCannonComponent;
class UETMCampaignFlow;
class UETMSaveStore;

UCLASS()
class ETM_API UETMSoakPilotSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	void SetActive(bool bInActive);
	bool IsActive() const { return bActive; }
	/** One step. The ticker calls it every frame while active; tests may too. */
	void Advance(UWorld* World, UETMCampaignFlow* Flow, float DeltaSeconds);

	/** What the pilot plays with. */
	FETMSettings PilotSettings;
	/** Play with the pilot's own save slots (ETM_Soak_*), and press CONTINUE when they hold a checkpoint (T-0083). */
	bool bOwnSave = false;
	/** Lose once in every phase, to prove that failure and retry work everywhere (T-0083). */
	bool bLosing = false;
	float LoseAfterSeconds = 4.f;

	int32 GetLevelsFinished() const { return LevelsFinished; }
	/** The enemy this arm should shoot: live and hittable now, nearest to where the cannon already points. */
	static AEnemyBase* PickTarget(const UWorld* World, const UCannonComponent* Cannon);

	/** How long menus and results stay up before the pilot moves on. Longer than the boss's explosion. */
	float MenuSeconds = 5.f;
	float MissileInterval = 2.f;

private:
	void PlayFlow(UETMCampaignFlow* Flow, float DeltaSeconds);
	void PlayRig(UWorld* World, float DeltaSeconds);
	void Lose(UWorld* World, float DeltaSeconds);
	void Release(UWorld* World) const;

	FTSTicker::FDelegateHandle TickHandle;
	/** The player's save, set aside while the pilot plays. */
	UPROPERTY(Transient) TObjectPtr<UETMSaveStore> SetAsideStore;
	UPROPERTY(Transient) TObjectPtr<UETMSaveStore> OwnStore;
	TWeakObjectPtr<UWorld> SettingsWorld;
	EETMFlowStage LastStage = EETMFlowStage::Title;
	float StageSeconds = 0.f;
	float SinceMissile = 0.f;
	/** Phases already lost in this level, and the time spent in the current one. */
	TSet<int32> LostPhases;
	int32 LosingPhase = INDEX_NONE;
	float LosingSeconds = 0.f;
	bool bVenting[2] = { false, false };
	int32 LevelsFinished = 0;
	bool bActive = false;
};
