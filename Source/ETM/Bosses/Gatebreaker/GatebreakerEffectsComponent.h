// UGatebreakerEffectsComponent: what the player sees and hears of the Gatebreaker's attacks and death (T-0077).
// Cosmetic only: damage, timing and targets stay in AGatebreaker, and nothing here collides.
//   Furnace   -> a named warning over the boss, an orange glow swelling at the charge chamber and rising pings,
//                then a fireball that reaches the player exactly as the damage lands
//   Artillery -> a named warning, the barrel rising (AGatebreaker), then a red shell on a high arc, landing likewise
//   Interrupt -> the glow or the fireball bursts where it is and never arrives
//   Death     -> explosions run over the sinking hull, then one large blast takes it away
// The projectile leaves during the end of the telegraph, so the rules' timing (bible section 9) is unchanged.
// The warning text, the impact point and the chain of explosions are in UBossEffectsComponent.
#pragma once

#include "CoreMinimal.h"
#include "Bosses/Base/BossEffectsComponent.h"
#include "GatebreakerEffectsComponent.generated.h"

class AGatebreaker;
enum class EGatebreakerAttack : uint8;

UCLASS(ClassGroup = (ETM))
class ETM_API UGatebreakerEffectsComponent : public UBossEffectsComponent
{
	GENERATED_BODY()

public:
	/** The attack's damage has just landed. */
	void HandleImpact(EGatebreakerAttack Attack);
	/** The furnace was broken before it landed. */
	void HandleInterrupted();

	// ---- Queries ----
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") bool IsChargeVisible() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") bool IsProjectileVisible() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") FVector GetProjectileLocation() const;

	// ---- Tuning ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") float FurnaceFlightSeconds = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") float ArtilleryFlightSeconds = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") float ArtilleryArcCm = 350.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") FLinearColor FurnaceColor = FLinearColor(1.f, 0.4f, 0.05f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") FLinearColor ArtilleryColor = FLinearColor(1.f, 0.06f, 0.04f);

protected:
	virtual void Build() override;
	virtual void UpdateAttack(float DeltaSeconds) override;
	virtual void HideAttack() override;
	virtual TConstArrayView<FDeathBlast> GetDeathChain() const override;
	virtual void ShowFinalBlast(const FTransform& Frame) override;

private:
	FVector PathPoint(float Progress) const;
	AGatebreaker* GetBoss() const;

	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Charge;
	/** The projectile first, then its shrinking tail. */
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Shot;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ShotMaterial;

	FVector ShotFrom = FVector::ZeroVector;
	FVector ShotTo = FVector::ZeroVector;
	float ShotArc = 0.f;
	float SincePing = 0.f;
	bool bShotInFlight = false;
};
