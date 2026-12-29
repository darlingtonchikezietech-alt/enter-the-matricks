// UMissileLockComponent: one per cannon. Locks the enemy that cannon has been aimed at for half a second, so its
// missile pod can fire a homing missile at it (P-35). The rules live in Weapons/MissileLockModel.h.
//
// "Aimed at" uses a small cone around the barrel (AimConeDeg) rather than an exact ray, because hand-held aim
// wobbles; the enemy nearest the barrel's line inside the cone wins, and it must be in view from the muzzle.
// Ticks with the world, so it freezes while the game is paused. Owned by T-0061.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Weapons/MissileLockModel.h"
#include "MissileLockComponent.generated.h"

class AEnemyBase;
class UCannonComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMissileLockChanged, AEnemyBase*, LockedTarget);

UCLASS(ClassGroup = (ETM), meta = (BlueprintSpawnableComponent))
class ETM_API UMissileLockComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMissileLockComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	/** One frame of lock-on; TickComponent calls it, tests may too. */
	void AdvanceLock(float DeltaTime);

	/** The cannon whose barrel this lock follows. */
	UFUNCTION(BlueprintCallable, Category = "ETM|Missile") void SetCannon(UCannonComponent* InCannon) { Cannon = InCannon; }

	/** The enemy the barrel points at right now (inside the cone, in view, in range), or null. */
	UFUNCTION(BlueprintCallable, Category = "ETM|Missile") AEnemyBase* FindAimedEnemy() const;

	/** The enemy nearest that line inside a cone around it, in view and in range, or null. */
	AEnemyBase* FindEnemyAlong(const FVector& From, const FVector& Direction, float ConeDeg) const;

	UFUNCTION(BlueprintPure, Category = "ETM|Missile") AEnemyBase* GetLockedTarget() const { return LockedTarget.Get(); }
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") bool IsLocked() const { return LockedTarget.IsValid(); }
	/** 0 to 1 while a lock builds, 1 while locked: drives the lock reticle (T-0063). */
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") float GetLockProgress() const { return State.GetProgress(Settings); }
	/** The enemy a lock is building on, or the locked one. */
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") AEnemyBase* GetCandidate() const { return CandidateTarget.Get(); }
	UFUNCTION(BlueprintCallable, Category = "ETM|Missile") void ClearLock();

	/** P-35: seconds of aim to lock, seconds off target before the lock breaks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Missile") float AcquireSeconds = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Missile") float BreakSeconds = 0.3f;
	/** Half-angle of the aim cone around the barrel. 4 degrees is about 1.4 m across at 20 m. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Missile", meta = (ClampMin = "0.5", ClampMax = "15")) float AimConeDeg = 4.f;
	/** Same reach as the cannon's trace (P-18) and the missile's flight limit (P-35). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Missile") float MaxRangeCm = 6000.f;

	UPROPERTY(BlueprintAssignable, Category = "ETM|Missile") FOnMissileLockChanged OnLockChanged;

private:
	bool IsValidTarget(const AEnemyBase* Enemy) const;
	bool IsInView(const AEnemyBase* Enemy, const FVector& From, const FVector& To) const;

	UPROPERTY() TObjectPtr<UCannonComponent> Cannon;
	TWeakObjectPtr<AEnemyBase> LockedTarget;
	TWeakObjectPtr<AEnemyBase> CandidateTarget;
	ETMMissileLock::FState State;
	ETMMissileLock::FSettings Settings;
};
