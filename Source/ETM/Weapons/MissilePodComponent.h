// UMissilePodComponent: the small launcher on one cannon arm (P-35, T-0062). Holds 2 missiles and reloads one
// every 7 s on its own, whatever the cannon's heat. Fire() launches a missile from the cannon's muzzle along its
// aim, homing on that cannon's lock if it has one. The B/Y buttons and the pod's HUD come in T-0063.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Weapons/MissileModel.h"
#include "MissilePodComponent.generated.h"

class AETMMissile;
class UCannonComponent;
class UMissileLockComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMissileLaunched, AETMMissile*, Missile);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMissileCountChanged, int32, Count);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnMissileDryFire);

UCLASS(ClassGroup = (ETM), meta = (BlueprintSpawnableComponent))
class ETM_API UMissilePodComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMissilePodComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	/** One step of reload; TickComponent calls it, tests may too. */
	void AdvanceReload(float DeltaTime);

	UFUNCTION(BlueprintCallable, Category = "ETM|Missile") void SetCannon(UCannonComponent* InCannon) { Cannon = InCannon; }
	UFUNCTION(BlueprintCallable, Category = "ETM|Missile") void SetLock(UMissileLockComponent* InLock) { Lock = InLock; }

	/** Launches one missile if the pod has any. Returns it, or null when empty or unattached. */
	UFUNCTION(BlueprintCallable, Category = "ETM|Missile") AETMMissile* Fire();
	/** Back to a full pod (new attempt, checkpoint). */
	UFUNCTION(BlueprintCallable, Category = "ETM|Missile") void Refill();

	UFUNCTION(BlueprintPure, Category = "ETM|Missile") int32 GetMissileCount() const { return Pod.Count; }
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") int32 GetCapacity() const { return Pod.Capacity; }
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") float GetReloadProgress() const { return Pod.GetReloadProgress(); }
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") int32 GetMissilesFired() const { return MissilesFired; }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile", meta = (ClampMin = "1")) int32 Capacity = 2;   // P-35
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile", meta = (ClampMin = "0.1")) float ReloadSeconds = 7.f; // P-35
	/** Missiles start this far past the muzzle so they clear the barrel. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float LaunchOffsetCm = 20.f;

	UPROPERTY(BlueprintAssignable, Category = "ETM|Missile") FOnMissileLaunched OnMissileLaunched;
	UPROPERTY(BlueprintAssignable, Category = "ETM|Missile") FOnMissileCountChanged OnMissileCountChanged;
	/** Fire was pressed on an empty pod (T-0064 plays a click so the press never goes unanswered). */
	UPROPERTY(BlueprintAssignable, Category = "ETM|Missile") FOnMissileDryFire OnDryFire;

protected:
	virtual void OnRegister() override;

private:
	UPROPERTY() TObjectPtr<UCannonComponent> Cannon;
	UPROPERTY() TObjectPtr<UMissileLockComponent> Lock;
	ETMMissile::FPod Pod;
	int32 MissilesFired = 0;
};
