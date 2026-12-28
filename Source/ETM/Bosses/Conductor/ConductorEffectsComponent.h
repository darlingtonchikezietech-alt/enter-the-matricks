// UConductorEffectsComponent: what the player sees and hears of the Conductor's sweep and death (T-0028).
//   Sweep     -> a named warning that says to brace, a violet bar widening across the boss and falling pings, then the
//                bar crosses the hall and reaches the player exactly as the damage lands
//   Interrupt -> the bar bursts where it is and never arrives
//   Death     -> explosions run over the falling body, then one large blast takes it away
// Cosmetic only; see UBossEffectsComponent.
#pragma once

#include "CoreMinimal.h"
#include "Bosses/Base/BossEffectsComponent.h"
#include "ConductorEffectsComponent.generated.h"

UCLASS(ClassGroup = (ETM))
class ETM_API UConductorEffectsComponent : public UBossEffectsComponent
{
	GENERATED_BODY()

public:
	UConductorEffectsComponent();

	/** The sweep's damage has just landed. */
	void HandleImpact();
	/** The emitter was broken before it landed. */
	void HandleInterrupted();

	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") bool IsBarVisible() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Conductor") FVector GetBarLocation() const;

	/** The bar crosses the hall in the last part of the warning, so the rules' timing is unchanged. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor|Effects") float FlightSeconds = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Conductor|Effects") FLinearColor SweepColor = FLinearColor(0.6f, 0.1f, 1.f);

protected:
	virtual void Build() override;
	virtual void UpdateAttack(float DeltaSeconds) override;
	virtual void HideAttack() override;
	virtual TConstArrayView<FDeathBlast> GetDeathChain() const override;

private:
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Bar;
	float SincePing = 0.f;
	bool bInFlight = false;
};
