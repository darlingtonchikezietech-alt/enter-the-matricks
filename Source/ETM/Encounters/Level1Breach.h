// Level 1 "The Breach": the full schedule and the small script that goes with it (T-0026).
// Spec: bible section 9 (storyboard, 51 enemies), section 8 (P-13), P-05, P-04 and P-14 (railway power stops at
// 90% until the boss's core is destroyed).
//
// ALevel1Breach watches the encounter director. It runs the opening weapons check (hit a diagnostic target with
// each cannon, then vent each one), and shows the railway's power on the rig's objective line and on the map's
// ten evacuation lights (actors tagged ETM.EvacLight).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Encounters/EncounterTypes.h"
#include "Level1Breach.generated.h"

class AEncounterDirector;
class AStaticMeshActor;
class AXRSeatedRigPawn;
class UMaterialInterface;
class UStaticMeshComponent;
class UTextRenderComponent;

namespace ETMLevel1
{
	extern ETM_API const FName CheckPhase;
	extern ETM_API const FName RailwayPhase;
	extern ETM_API const FName EvacLightTag;

	/** The storyboard, one phase per row. */
	ETM_API TArray<FEncounterPhase> MakeSchedule();
	/** Railway power 0-1 for a moment in a schedule: 0.9 is reached through the boss phase and never passed before it ends (P-14). */
	ETM_API float RailwayPower(const TArray<FEncounterPhase>& Phases, int32 PhaseIndex, float PhaseElapsed, float FinalSeconds);
}

UENUM(BlueprintType)
enum class EWeaponCheckStep : uint8
{
	Fire,
	Vent,
	Done,
};

UCLASS()
class ETM_API ALevel1Breach : public AActor
{
	GENERATED_BODY()

public:
	ALevel1Breach();
	virtual void Tick(float DeltaSeconds) override;

	/** Call before the encounter starts. The script sits in the rig's frame. */
	void Setup(AEncounterDirector* InDirector, AXRSeatedRigPawn* InRig);

	/** 0 left, 1 right. */
	EWeaponCheckStep GetStep(int32 Hand) const { return Steps[Hand]; }
	bool IsCheckRunning() const { return bChecking; }
	/** Where a cannon should aim during the check (world). */
	FVector GetCheckTarget(int32 Hand) const;
	/** What the display shows, 0-1. It follows the schedule smoothly. */
	float GetShownPower() const { return ShownPower; }
	int32 GetLitCount() const { return LitCount; }

	/** The check ends by itself after this long, so a dead controller battery cannot lock the player out of the level. */
	float CheckTimeout = 90.f;
	/** Display speed: a phase that ends early moves the power on in steps this size rather than in one jump. */
	float PowerPerSecond = 0.06f;

	UPROPERTY(VisibleAnywhere, Category = "ETM|Level1") TObjectPtr<UStaticMeshComponent> Targets[2];
	UPROPERTY(VisibleAnywhere, Category = "ETM|Level1") TObjectPtr<UTextRenderComponent> Labels[2];

private:
	UFUNCTION() void HandlePhaseStarted(int32 PhaseIndex, FName PhaseName);
	void ShowCheck(bool bShow);
	void UpdateCheck();
	void UpdateLabels();
	void UpdatePower(float DeltaSeconds);

	UPROPERTY(Transient) TObjectPtr<AEncounterDirector> Director;
	UPROPERTY(Transient) TObjectPtr<AXRSeatedRigPawn> Rig;
	UPROPERTY(Transient) TArray<TObjectPtr<AStaticMeshActor>> Lights;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> LitMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> DarkMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> TargetMaterial;
	EWeaponCheckStep Steps[2] = { EWeaponCheckStep::Fire, EWeaponCheckStep::Fire };
	int32 ShotsSeen[2] = { 0, 0 };
	float ShownPower = 0.f;
	int32 LitCount = INDEX_NONE;
	int32 ShownPercent = INDEX_NONE;
	bool bChecking = false;
};
