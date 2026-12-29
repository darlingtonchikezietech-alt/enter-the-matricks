// Level 2 "The Last Signal": the full schedule and the small script that goes with it (T-0029).
// Spec: bible section 10 (storyboard; 45 enemies with the owner's extra bombers, the last four with the boss, then up to 12 more), P-04, P-05, P-08 and P-14 (the last
// carriage leaves only after the Conductor's core is destroyed).
//
// ALevel2Signal watches the encounter director. It drives the evacuation train out through the tunnel, one carriage
// per wave, with the carriage counter on the wall and on the rig's objective line; gives the Cradle Bombers their
// targets and places in front of the player; and shows on the junction whether something is draining it.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Encounters/EncounterTypes.h"
#include "Level2Signal.generated.h"

class ABossBase;
class ACradleBomber;
class AEncounterDirector;
class AEnemyBase;
class AStaticMeshActor;
class AXRSeatedRigPawn;
class UMaterialInterface;

namespace ETMLevel2
{
	extern ETM_API const FName ExitPhase;
	/** Actor tags set by Tools/LevelGen/make_l2_greybox.py. */
	extern ETM_API const FName CounterTag;
	extern ETM_API const FName TunnelTag;
	extern ETM_API const FName JunctionGlowTag;
	constexpr int32 CarriageCount = 4;
	constexpr int32 HoverCount = 8;
	/** The parts of one carriage. 0 leaves first: it is the one nearest the tunnel. */
	ETM_API FName CarriageTag(int32 Carriage);

	/** The storyboard, one phase per row. The 30 s arrival is part of the first row: enemies walk in while Mara speaks. */
	ETM_API TArray<FEncounterPhase> MakeSchedule();
	/**
	 * The evacuation 0-1, given how far along the current phase is. Each wave sees one carriage out. The boss's core
	 * takes it from 0.75 to 0.9 and no further (P-14); the last tenth belongs to the exit phase.
	 */
	ETM_API float TrainProgress(const TArray<FEncounterPhase>& Phases, int32 PhaseIndex, float PhaseFraction);
	/** How far one carriage is on its way out, 0-1. */
	ETM_API float CarriageTravel(int32 Carriage, float Progress);
	/** Where a bomber hangs, in the rig's frame: ahead, inside the cannons' reach, never overhead. */
	ETM_API FVector BomberHover(int32 Index);
}

UCLASS()
class ETM_API ALevel2Signal : public AActor
{
	GENERATED_BODY()

public:
	ALevel2Signal();
	virtual void Tick(float DeltaSeconds) override;

	/** Call before the encounter starts. The script sits in the rig's frame. */
	void Setup(AEncounterDirector* InDirector, AXRSeatedRigPawn* InRig, ABossBase* InBoss);

	/** What the train and the counter show, 0-1. It follows the fight smoothly. */
	float GetShownProgress() const { return Shown; }
	int32 GetCarriagesClear() const;
	int32 GetLitCount() const { return LitCount; }
	bool IsJunctionAlarmed() const { return bAlarmed; }

	/** Top speed of the display: about 4 m/s for a carriage, slow enough to watch from the corner of an eye. */
	float ProgressPerSecond = 0.04f;

private:
	struct FMovingPart
	{
		TWeakObjectPtr<AStaticMeshActor> Actor;
		FVector Start = FVector::ZeroVector;
		float Distance = 0.f;
		int32 Carriage = 0;
	};

	UFUNCTION() void HandleEnemySpawned(AEnemyBase* Enemy, int32 PhaseIndex, int32 GroupIndex);
	float GetPhaseFraction();
	void UpdateTrain(float DeltaSeconds);
	void UpdateJunction();

	UPROPERTY(Transient) TObjectPtr<AEncounterDirector> Director;
	UPROPERTY(Transient) TObjectPtr<AXRSeatedRigPawn> Rig;
	UPROPERTY(Transient) TObjectPtr<ABossBase> Boss;
	UPROPERTY(Transient) TArray<TObjectPtr<AStaticMeshActor>> Lamps;
	UPROPERTY(Transient) TArray<TObjectPtr<AStaticMeshActor>> JunctionGlows;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> LitMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> DarkMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> CalmMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> AlarmMaterial;
	TArray<FMovingPart> Train;
	float Shown = 0.f;
	float FullCore = 0.f;
	int32 LitCount = INDEX_NONE;
	int32 ShownClear = INDEX_NONE;
	bool bAlarmed = false;
};
