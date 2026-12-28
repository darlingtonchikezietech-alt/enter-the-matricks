// UETMDialogueSubsystem: Mara on the radio and RIG-6's own voice, with subtitles (T-0032).
// Bible section 3 (story delivery), section 11 (radio ducks other sound, subtitles with speaker labels) and P-13
// (a phase waits for its required lines). It watches the game and changes nothing in it, apart from that wait.
// The words and the queue rules are in DialogueModel; the recordings are /Game/ETM/Audio/VO/VO_<id>, placeholders
// made by Tools/Voice. Other sound is turned down by the assets there: the class SC_Dialogue applies SM_RadioDuck.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/Flow/CampaignFlowTypes.h"
#include "Bosses/Conductor/Conductor.h"
#include "Bosses/Gatebreaker/Gatebreaker.h"
#include "Dialogue/DialogueModel.h"
#include "Objectives/MissionTypes.h"
#include "DialogueSubsystem.generated.h"

class AEncounterDirector;
class AXRSeatedRigPawn;
class UAudioComponent;
class USoundBase;
class UTextRenderComponent;

UCLASS()
class ETM_API UETMDialogueSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UETMDialogueSubsystem, STATGROUP_Tickables); }

	/** Asks for a line by id. Returns false if it will not be heard (already said, or someone is speaking). */
	bool Say(FName Id);
	/** One step: watch the game, then speak. Tick calls it; public so tests can step time. */
	void Advance(float DeltaTime);

	const ETMDialogue::FLine* GetCurrentLine() const { return Queue.Current(); }
	/** What the subtitle panel shows now; empty when hidden or switched off. */
	FString GetShownSubtitle() const;
	UTextRenderComponent* GetPanel() const { return Panel; }

	/**
	 * Subtitle place in rig space, in the gap between the objective line and the rig bar: about 16 degrees below the
	 * eyes and 1.35 m away, so it never covers a lane. Fixed to the frame, not to the head.
	 */
	FVector PanelLocation = FVector(130.f, 0.f, 71.5f);
	float PanelTextSize = 3.f;
	int32 PanelRowChars = 44;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Watch(float DeltaTime);
	void WatchLevel(AEncounterDirector* Director, int32 LevelIndex);
	void WatchRig(const AXRSeatedRigPawn* Rig);
	void WatchEnemies();
	void WatchBoss();
	void WatchGatebreaker(const AGatebreaker* Boss);
	void WatchConductor(const AConductor* Boss);
	void Present(const ETMDialogue::FLine* Line);
	AXRSeatedRigPawn* FindRig() const;

	ETMDialogue::FQueue Queue;
	UPROPERTY(Transient) TMap<FName, TObjectPtr<USoundBase>> Recordings;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Voice;
	UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> Panel;

	// What was true at the last look, to speak on changes only.
	float WatchTimer = 0.f;
	bool bHoldingPhase = false;
	int32 SeenPhase = INDEX_NONE;
	EETMFlowStage SeenStage = EETMFlowStage::Transition;
	EMissionState SeenMission = EMissionState::Idle;
	EGatebreakerPhase SeenBossPhase = EGatebreakerPhase::Dormant;
	EGatebreakerAttack SeenAttack = EGatebreakerAttack::None;
	EConductorPhase SeenConductorPhase = EConductorPhase::Dormant;
	int32 SeenPairsLost = 0;
	bool bSeenSweep = false;
	bool bSeenCoreOpen = false;
	bool bSeenOverheat[2] = { false, false };
	float SeenAbsorbed = 0.f;
	int32 SeenKills = 0;
	TSet<TWeakObjectPtr<AActor>> LiveEnemies;
};
