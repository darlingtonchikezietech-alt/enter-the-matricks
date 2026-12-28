// ABossBase: what every boss shares (T-0028, taken out of AGatebreaker from T-0021).
//   - Named targets that open and close. Only an open target takes damage; everything else is immune armour
//     that deflects, so nothing can wear a boss down outside its windows.
//   - The encounter director wakes the boss when BossPhaseName starts, also after a retry (P-04), and the boss
//     reports its own death with AEncounterDirector::CompletePhase.
//   - The actor is parked after death, never destroyed, so a boss-checkpoint retry finds a boss to wake.
// The HUD, dialogue, autopilot and game mode use bosses through this class. The fight itself is in the subclasses.
#pragma once

#include "CoreMinimal.h"
#include "Enemies/Base/EnemyBase.h"
#include "BossBase.generated.h"

class AEncounterDirector;
class UStaticMeshComponent;

/** A target opened or closed. Seconds is the window's length when opening, or 0 if it has no time limit. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnBossTargetExposed, FName, Target, bool, bExposed, float, Seconds);
/** A hit struck immune armour (deflection feedback, bible section 9). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBossDeflected, FVector, Location);

UCLASS(Abstract)
class ETM_API ABossBase : public AEnemyBase
{
	GENERATED_BODY()

public:
	ABossBase();
	/** The target whose breaking kills the boss. */
	static const FName CorePart;
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;
	/** The open target, so guided missiles strike it and not the immune hull. The hull's middle while everything is shut. */
	virtual FVector GetAimPoint() const override;

	UFUNCTION(BlueprintPure, Category = "ETM|Boss") bool IsTargetExposed(FName TargetName) const { return Exposed.Contains(TargetName); }
	UFUNCTION(BlueprintPure, Category = "ETM|Boss") bool HasOpenTarget() const { return Exposed.Num() > 0; }
	UFUNCTION(BlueprintPure, Category = "ETM|Boss") int32 GetDeflectedCount() const { return DeflectedCount; }
	/** The mesh of a named target; its component tag is the same name. Null for an unknown name. */
	virtual UStaticMeshComponent* GetTargetMesh(FName TargetName) const { return nullptr; }

	/** Binds to a director (unbinding any previous one). Called at BeginPlay for a director set in the level. */
	UFUNCTION(BlueprintCallable, Category = "ETM|Boss") void SetDirector(AEncounterDirector* InDirector);

	/** One simulation step without the world's tick: state timers, then behaviour. For tests and tools. */
	void SimulateStep(float DeltaSeconds);

	/** The rig. If unset, the first local player's pawn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Boss") TObjectPtr<AActor> Target;
	/** Director whose BossPhaseName phase activates this boss, and which is told when it dies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Boss") TObjectPtr<AEncounterDirector> Director;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Boss") FName BossPhaseName;
	/** How far above its entrance the boss is placed: 0 for one that stands on the ground. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Boss") float EntranceHeight = 0.f;
	/** Assisted difficulty (bible section 6). Set by whoever places the boss. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Boss") bool bAssisted = false;

	/** The most of its full health the core can lose in one opening; then it shuts early. Two openings for everyone (P-37). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Boss", meta = (ClampMin = "0.05", ClampMax = "1")) float MaxCoreLossPerOpening = 0.5f;

	UPROPERTY(BlueprintAssignable, Category = "ETM|Boss") FOnBossTargetExposed OnTargetExposed;
	UPROPERTY(BlueprintAssignable, Category = "ETM|Boss") FOnBossDeflected OnDeflected;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** The fight, once per step, after the state timers. */
	virtual void UpdateBehavior(float DeltaSeconds) {}
	/** Presentation, after the fight, on the same clock. */
	virtual void AdvanceEffects(float DeltaSeconds) {}
	/** Every target, the one to aim at first when several are open. */
	virtual TConstArrayView<FName> GetTargetNames() const { return {}; }
	/** Covers a closed target: open or closed reads by shape, not colour. */
	virtual UStaticMeshComponent* GetTargetShutter(FName TargetName) const { return nullptr; }

	/** Opens or closes a target. Opening one that is already open announces its new time limit. */
	void SetExposed(FName TargetName, bool bExposed, float Seconds = 0.f);
	void CloseEverything();
	/** The core has lost all it can in this opening and has just shut: end the opening's timer. */
	virtual void HandleCoreSpent() {}
	/** Makes a part whole again without touching the others. */
	void ResetPart(FName PartName);
	AActor* ResolveTarget();

	static FEnemyPart MakeBossPart(FName Name, float Health, bool bInterrupts);

private:
	UFUNCTION() void HandleDirectorPhaseStarted(int32 PhaseIndex, FName PhaseName);

	FTransform HomeTransform;
	TSet<FName> Exposed;
	int32 DeflectedCount = 0;
	float CoreBudget = 0.f; // health the core can still lose in this opening
};
