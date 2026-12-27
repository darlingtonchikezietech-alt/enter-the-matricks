// UGatebreakerEffectsComponent: what the player sees and hears of the Gatebreaker's attacks and death (T-0077).
// Cosmetic only: damage, timing and targets stay in AGatebreaker, and nothing here collides.
//   Furnace   -> a named warning over the boss, an orange glow swelling at the charge chamber and rising pings,
//                then a fireball that reaches the player exactly as the damage lands
//   Artillery -> a named warning, the barrel rising (AGatebreaker), then a red shell on a high arc, landing likewise
//   Interrupt -> the glow or the fireball bursts where it is and never arrives
//   Death     -> explosions run over the sinking hull, then one large blast takes it away
// The projectile leaves during the end of the telegraph, so the rules' timing (bible section 9) is unchanged.
// Impacts burst in front of the rig, never on the player's face, and the camera is never moved (section 11).
// Engine shapes, emissive material and tone: placeholders until the VFX and audio passes (T-0034, T-0036).
#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "GatebreakerEffectsComponent.generated.h"

class AGatebreaker;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;
enum class EGatebreakerAttack : uint8;

UCLASS(ClassGroup = (ETM))
class ETM_API UGatebreakerEffectsComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UGatebreakerEffectsComponent();

	/** One step, called by the boss after its own behaviour, so effects follow the same clock. */
	void Advance(float DeltaSeconds);
	/** The attack's damage has just landed. */
	void HandleImpact(EGatebreakerAttack Attack);
	/** The furnace was broken before it landed. */
	void HandleInterrupted();
	void BeginDeath();
	/** Hides everything: the boss is parked or starts a new attempt. */
	void Reset();

	// ---- Queries ----
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") bool IsChargeVisible() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") bool IsProjectileVisible() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") FVector GetProjectileLocation() const;
	/** The warning over the boss, empty when none shows. */
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") FString GetWarningText() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") int32 GetImpactsShown() const { return ImpactsShown; }
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") int32 GetDeathBlasts() const { return DeathBlasts; }
	/** How long after the boss's death the results should wait, so they do not cover the explosion. */
	UFUNCTION(BlueprintPure, Category = "ETM|Gatebreaker") float GetDeathShowSeconds() const { return FinalBlastSeconds + 1.f; }

	// ---- Tuning ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") float FurnaceFlightSeconds = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") float ArtilleryFlightSeconds = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") float ArtilleryArcCm = 350.f;
	/** Impacts burst this far in front of the player's head. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") float ImpactStandOffCm = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") float FinalBlastSeconds = 2.4f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") FLinearColor FurnaceColor = FLinearColor(1.f, 0.4f, 0.05f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Gatebreaker|Effects") FLinearColor ArtilleryColor = FLinearColor(1.f, 0.06f, 0.04f);

protected:
	virtual void BeginPlay() override;

private:
	void Build();
	UStaticMeshComponent* MakeBall(UMaterialInterface* Material);
	void UpdateAttack(float DeltaSeconds);
	void UpdateDeath(float DeltaSeconds);
	void HideAttack();
	void ShowWarning(const TCHAR* Text);
	void PlaySound(USoundBase* Sound, const FVector& Location, float Volume, float Pitch) const;
	FVector PlayerEye() const;
	FVector ImpactPoint() const;
	FVector PathPoint(float Progress) const;
	AGatebreaker* GetBoss() const;

	UPROPERTY() TObjectPtr<UStaticMesh> BallShape;
	UPROPERTY() TObjectPtr<UMaterialInterface> GlowBase;
	UPROPERTY() TObjectPtr<UMaterialInterface> TextMaterial;
	UPROPERTY() TObjectPtr<USoundBase> ToneSound;
	UPROPERTY() TObjectPtr<USoundBase> BlastSound;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Charge;
	/** The projectile first, then its shrinking tail. */
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Shot;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ChargeMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ShotMaterial;
	UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> Warning;

	FVector ShotFrom = FVector::ZeroVector;
	FVector ShotTo = FVector::ZeroVector;
	float ShotArc = 0.f;
	float SincePing = 0.f;
	float DeathAge = -1.f;
	FVector DeathLocation = FVector::ZeroVector;
	FRotator DeathRotation = FRotator::ZeroRotator;
	int32 ImpactsShown = 0;
	int32 DeathBlasts = 0;
	bool bShotInFlight = false;
	bool bBuilt = false;
};
