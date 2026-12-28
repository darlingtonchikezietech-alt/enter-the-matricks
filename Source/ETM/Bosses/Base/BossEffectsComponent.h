// UBossEffectsComponent: the presentation every boss shares (T-0028, taken out of the Gatebreaker's from T-0077):
// a named warning over the boss, impacts that burst in front of the rig, and a death of chained explosions.
// Cosmetic only: damage, timing and targets stay in the boss, and nothing here collides.
// Impacts never burst on the player's face, and the camera is never moved (bible section 11).
// Engine shapes, emissive material and tone: placeholders until the VFX and audio passes (T-0034, T-0036).
#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "BossEffectsComponent.generated.h"

class ABossBase;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;

UCLASS(Abstract)
class ETM_API UBossEffectsComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UBossEffectsComponent();

	/** One step, called by the boss after its own behaviour, so effects follow the same clock. */
	void Advance(float DeltaSeconds);
	void BeginDeath();
	/** Hides everything: the boss is parked or starts a new attempt. */
	void Reset();

	/** The warning over the boss, empty when none shows. */
	UFUNCTION(BlueprintPure, Category = "ETM|Boss") FString GetWarningText() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Boss") int32 GetImpactsShown() const { return ImpactsShown; }
	UFUNCTION(BlueprintPure, Category = "ETM|Boss") int32 GetDeathBlasts() const { return DeathBlasts; }
	/** How long the death takes to see, with a second to spare. */
	UFUNCTION(BlueprintPure, Category = "ETM|Boss") float GetDeathShowSeconds() const { return FinalBlastSeconds + 1.f; }

	/** Impacts burst this far in front of the player's head. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Boss|Effects") float ImpactStandOffCm = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Boss|Effects") float FinalBlastSeconds = 2.4f;
	/** The warning text, above the boss's origin. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Boss|Effects") float WarningHeightCm = 760.f;

protected:
	/** One explosion on the way to the last: when, and where in the boss's own frame. */
	struct FDeathBlast { float Time; FVector At; float Size; };

	virtual void BeginPlay() override;
	/** Creates the shapes, once. */
	virtual void Build();
	virtual void UpdateAttack(float DeltaSeconds) {}
	virtual void HideAttack();
	virtual TConstArrayView<FDeathBlast> GetDeathChain() const { return {}; }
	/** The last explosion, which takes the hull with it. Frame is where the boss stood. */
	virtual void ShowFinalBlast(const FTransform& Frame);

	UStaticMeshComponent* MakeShape(UStaticMesh* Mesh, UMaterialInterface* Material);
	UMaterialInstanceDynamic* MakeGlow(const FLinearColor& Color);
	void ShowWarning(const TCHAR* Text);
	void PlaySound(USoundBase* Sound, const FVector& Location, float Volume, float Pitch) const;
	FVector PlayerEye() const;
	FVector ImpactPoint() const;

	UPROPERTY() TObjectPtr<UStaticMesh> BallShape;
	UPROPERTY() TObjectPtr<UStaticMesh> BoxShape;
	UPROPERTY() TObjectPtr<USoundBase> ToneSound;
	UPROPERTY() TObjectPtr<USoundBase> BlastSound;

	FLinearColor DeathColor = FLinearColor(1.f, 0.4f, 0.05f);
	/** How the hull goes down while the blasts run over it. */
	float DeathSinkCm = 120.f;
	float DeathPitch = -12.f;
	int32 ImpactsShown = 0;
	bool bBuilt = false;

private:
	void UpdateDeath(float DeltaSeconds);

	UPROPERTY() TObjectPtr<UMaterialInterface> GlowBase;
	UPROPERTY() TObjectPtr<UMaterialInterface> TextMaterial;
	UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> Warning;

	float DeathAge = -1.f;
	FTransform DeathFrame;
	int32 DeathBlasts = 0;
};
