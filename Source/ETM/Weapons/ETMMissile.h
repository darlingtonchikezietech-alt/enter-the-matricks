// AETMMissile: one guided missile from a cannon's pod (P-35, T-0062).
// Flies at 50 m/s along the barrel; with a locked target it turns toward it at a limited rate, so the flight
// reads as a curve. Detonates on hitting an enemy or world geometry, or after 60 m. The blast does 300 to an
// enemy it hits directly (weak point x2, armour and immunity as for cannon shots) and 120 splash with linear
// falloff to every other enemy within 3 m. It only ever damages enemies: never the rig or the objective.
// Presentation (T-0064): a glowing body, a trail of fading puffs so the flight is easy to follow at 5-45 m,
// and a blast bigger than an enemy death burst with a low boom. Engine shapes and the emissive engine
// material only: no particles, no lights, no shadows (Quest budget).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ETMMissile.generated.h"

class AEnemyBase;
class AETMMissile;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class USoundBase;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnMissileDetonated, AETMMissile*, Missile, FVector, Location);

UCLASS(NotBlueprintable)
class ETM_API AETMMissile : public AActor
{
	GENERATED_BODY()

public:
	AETMMissile();

	/** Starts the flight from where the missile is, along Direction; Target may be null (straight flight). */
	void Launch(const FVector& Direction, AEnemyBase* Target);

	virtual void Tick(float DeltaSeconds) override;
	/** Advances the trail; Tick calls it, tests may too. */
	void AdvanceTrail(float DeltaSeconds);
	/** One step of flight; Tick calls it, tests may too. */
	void AdvanceFlight(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "ETM|Missile") bool HasDetonated() const { return bDetonated; }
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") float GetDistanceTravelled() const { return Travelled; }
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") FVector GetDirection() const { return Direction; }
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") AEnemyBase* GetTarget() const { return Target.Get(); }
	/** The enemy the missile struck directly, if any (valid after detonation). */
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") AActor* GetDirectHitActor() const { return DirectHitActor.Get(); }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float SpeedCmPerSec = 5000.f;       // 50 m/s (P-35 had 25; owner headset request)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float MaxTurnDegPerSec = 300.f;     // about a 9.5 m turn radius: scale it with the speed
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float MaxRangeCm = 6000.f;          // 60 m
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float DirectDamage = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float SplashDamage = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float SplashRadiusCm = 300.f;       // 3 m
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float WeakPointMultiplier = 2.f;    // direct hits only
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float ArmorMultiplier = 0.25f;
	/** Radius of the swept body, so near-misses on thin parts still connect. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile") float CollisionRadiusCm = 12.f;

	/** Trail puffs currently shown (tests). */
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") int32 GetVisibleTrailCount() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Missile") bool IsBodyVisible() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile|Look") FLinearColor GlowColor = FLinearColor(1.f, 0.45f, 0.1f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile|Look", meta = (ClampMin = "2", ClampMax = "24")) int32 TrailPuffs = 16;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile|Look") float TrailSpacingSeconds = 0.02f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile|Look") float TrailLifeSeconds = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile|Look") float TrailPuffCm = 22.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Missile|Look") TObjectPtr<USoundBase> BlastSound;

	UPROPERTY(BlueprintAssignable, Category = "ETM|Missile") FOnMissileDetonated OnDetonated;

protected:
	virtual void BeginPlay() override;

private:
	void Detonate(const FVector& Location, const FHitResult* Hit);
	void ApplySplash(const FVector& Location, const AActor* Skip);
	void DropPuff();

	struct FPuff
	{
		TObjectPtr<UStaticMeshComponent> Mesh = nullptr;
		float Age = -1.f; // < 0: idle
	};
	TArray<FPuff> Puffs;
	int32 NextPuff = 0;
	float SincePuff = 0.f;
	float AfterBlast = 0.f;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GlowMaterial;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> PuffMesh;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> GlowBase;

	UPROPERTY(VisibleAnywhere, Category = "ETM|Missile") TObjectPtr<UStaticMeshComponent> Body;

	FVector Direction = FVector::ForwardVector;
	TWeakObjectPtr<AEnemyBase> Target;
	TWeakObjectPtr<AActor> DirectHitActor;
	float Travelled = 0.f;
	bool bLaunched = false;
	bool bDetonated = false;
};
