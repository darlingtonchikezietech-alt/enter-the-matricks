// AConductor: Level 2 boss. A relay engine hanging in the shaft, directing the assault with two antenna limbs.
// Spec: bible section 10 "The Conductor boss specification", section 7 values, P-06, P-07, P-08, P-34. Owned by T-0028.
//
//   1 Synchronize - two separated nodes (240 HP) open together. Breaking one starts a 6 s window (10 s Assisted).
//                   Break the other in time and the core opens; too late and both come back whole after 3 s (P-07).
//   2 Command     - the core (8000 HP, damage kept) is open for 5 s, and the sweeps begin: 40 to the rig after a
//                   2 s warning, about every 10 s, to be braced against (P-08).
//   3 Sever       - two more node pairs in new places, while the sweeps go on.
//
// Once all three pairs are spent, every sweep warning opens a sweep emitter (160 HP) instead. Breaking it stops the
// sweep and opens the core for 5 s (P-06). An unbroken sweep comes round again, so the fight cannot softlock.
//
// Targets, armour, waking and retries are in ABossBase. The actor's origin is the middle of the hanging body.
#pragma once

#include "CoreMinimal.h"
#include "Bosses/Base/BossBase.h"
#include "Conductor.generated.h"

class UConductorEffectsComponent;

UENUM(BlueprintType)
enum class EConductorPhase : uint8
{
	Dormant,
	Synchronize,
	Command,
	Sever,
	Destroyed,
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnConductorPhaseChanged, EConductorPhase, NewPhase);

UCLASS()
class ETM_API AConductor : public ABossBase
{
	GENERATED_BODY()

public:
	AConductor();
	virtual UStaticMeshComponent* GetTargetMesh(FName TargetName) const override;

	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") EConductorPhase GetBossPhase() const { return BossPhase; }
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") bool IsSweeping() const { return bSweeping; }
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") float GetCoreHealth() const { return GetPartHealth(CorePart); }
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") float GetCoreOpenRemaining() const { return CoreOpenRemaining; }
	/** How many times the core has opened since activation. */
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") int32 GetCoreExposureCount() const { return CoreExposureCount; }
	/** Node pairs broken in time, 0 to PairCount. At PairCount only the emitter opens the core. */
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") int32 GetPairsBroken() const { return PairsBroken; }
	/** Pairing attempts that ran out of time. */
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") int32 GetPairsLost() const { return PairsLost; }
	/** Time left to break the second node, or 0 when no attempt is under way. */
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") float GetPairRemaining() const { return PairRemaining; }
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") float GetPairWindow() const { return bAssisted ? AssistedPairWindowSeconds : PairWindowSeconds; }
	/** Where a pair's node hangs, in the boss's own frame. */
	static FVector GetNodeLocation(int32 Pair, bool bNodeA);

	// ---- Target names: also the component tags on the target meshes ----
	static const FName NodeAPart;
	static const FName NodeBPart;
	static const FName EmitterPart;
	static constexpr int32 PairCount = 3;

	// ---- Bible values ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor") float PairWindowSeconds = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor") float AssistedPairWindowSeconds = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor") float PairReopenSeconds = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor") float CoreWindow = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor") float SweepDamage = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor") float SweepWarningSeconds = 2.f;
	/** From the start of one sweep to the start of the next. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor") float SweepInterval = 10.f;

	// ---- Prototype values (not in the bible) ----
	/** The first sweep comes this long after the core first opens, so the player learns to brace while firing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor|Prototype") float FirstSweepDelay = 1.f;
	/** The limbs swing to new places in this time, and the next pair opens after it: also the pause for venting. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor|Prototype") float NextPairSeconds = 2.f;
	/** Where it comes from when it wakes, in its own frame: back and up, inside L2_Junction's relay shaft. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor|Prototype") FVector ArrivalOffset = FVector(-780.f, 0.f, 400.f);
	/** Map actors with this tag stand in for the sleeping boss. They are hidden when it wakes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor|Prototype") FName SilhouetteTag = TEXT("ETM.ConductorSilhouette");

	UPROPERTY(BlueprintAssignable, Category = "ETM|Conductor") FOnConductorPhaseChanged OnBossPhaseChanged;

	// ---- Placeholder geometry (replaced by final art in T-0034) ----
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> Hull;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> NodeA;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> NodeB;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> Emitter;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> Core;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> LimbA;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> LimbB;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> NodeAShutter;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> NodeBShutter;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> EmitterShutter;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UStaticMeshComponent> CoreShutter;
	UPROPERTY(VisibleAnywhere, Category = "ETM|Conductor") TObjectPtr<UConductorEffectsComponent> Effects;

protected:
	virtual void UpdateBehavior(float DeltaSeconds) override;
	virtual void AdvanceEffects(float DeltaSeconds) override;
	virtual TConstArrayView<FName> GetTargetNames() const override;
	virtual UStaticMeshComponent* GetTargetShutter(FName TargetName) const override;
	virtual void HandleStateChanged(EEnemyState NewState, EEnemyState OldState) override;
	virtual void HandlePartBroken(const FEnemyPart& Part) override;
	// The next step ends the opening as if its time had run out.
	virtual void HandleCoreSpent() override { CoreOpenRemaining = KINDA_SMALL_NUMBER; }
	virtual void ResolveAttack(AActor* AttackTarget, float Damage) override;

private:
	void SetBossPhase(EConductorPhase NewPhase);
	void UpdateNodes(float DeltaSeconds);
	void UpdateSweep(float DeltaSeconds);
	void OpenCore();
	void EndSweep(bool bInterrupted);
	/** Starts swinging the limbs from where they are to the given places. */
	void SwingTo(const FVector& A, const FVector& B, float Seconds);
	void UpdateLimbs(float DeltaSeconds);
	void PlaceLimb(UStaticMeshComponent* Limb, UStaticMeshComponent* Node, UStaticMeshComponent* Shutter, const FVector& At) const;
	void HideSilhouette() const;

	/** Where this fight happens: where it was activated. */
	FTransform FightTransform;
	EConductorPhase BossPhase = EConductorPhase::Dormant;
	float CoreOpenRemaining = 0.f;
	float NodeTimer = 0.f;
	float PairRemaining = 0.f;
	float SweepTimer = 0.f;
	int32 PairsBroken = 0;
	int32 PairsLost = 0;
	int32 CoreExposureCount = 0;
	bool bSweeping = false;

	FVector SwingFrom[2];
	FVector SwingEnd[2];
	float SwingAge = 0.f;
	float SwingSeconds = 0.f;
};
