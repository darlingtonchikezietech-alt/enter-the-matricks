// UMissileHudComponent: the missile part of the diegetic HUD (P-35, T-0063).
//   Pod count     -> "MSL 5" on each cannon housing, with the reload countdown while a missile is coming back
//   Lock reticle  -> brackets around the enemy a cannon is locking; they close in as the lock builds and read
//                    "[L LOCK]" or "[R LOCK]" once locked (shape and text change, not only colour: bible section 11)
//   Arm colour    -> left cyan, right magenta, on both the gun's label and its reticle, so each lock can be
//                    matched to its gun at a glance (owner headset request, T-0073)
// Placeholder engine text until UI art (T-0034). Lock haptics and sound are T-0064.
#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "MissileHudComponent.generated.h"

class AXRSeatedRigPawn;
class UTextRenderComponent;

UCLASS(ClassGroup = (ETM), meta = (BlueprintSpawnableComponent))
class ETM_API UMissileHudComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UMissileHudComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	/** Builds the text elements (BeginPlay calls it; tests may call it on a rig that has not begun play). */
	void SetupHud();
	/** Refreshes every element; TickComponent calls it, tests may too. */
	void AdvanceHud();

	UFUNCTION(BlueprintPure, Category = "ETM|HUD") FString GetPodText(bool bLeft) const;
	UFUNCTION(BlueprintPure, Category = "ETM|HUD") FString GetReticleText(bool bLeft) const;
	UFUNCTION(BlueprintPure, Category = "ETM|HUD") bool IsReticleShown(bool bLeft) const;
	/** The arm's own colour, as drawn on its label and reticle (tests). */
	FColor GetPodColour(bool bLeft) const;
	FColor GetReticleColour(bool bLeft) const;
	/** Where the reticle sits (the target's centre), valid while shown. */
	FVector GetReticleLocation(bool bLeft) const;

	/** Pod count placement in cannon space: on top of the housing, behind the heat bar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|HUD|Placement") FVector PodTextOnCannon = FVector(40.f, 0.f, 18.f);
	/** Reticle text size per metre of distance, so it reads the same near and far. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|HUD") float ReticleSizePerMetre = 2.2f;

protected:
	virtual void BeginPlay() override;

private:
	struct FArm
	{
		TObjectPtr<UTextRenderComponent> PodText = nullptr;
		TObjectPtr<UTextRenderComponent> Reticle = nullptr;
		FString PodString;
		FString ReticleString;
		bool bReticleShown = false;
	};

	UTextRenderComponent* MakeText(const TCHAR* Name, USceneComponent* Parent, const FVector& Location, float Size, const FColor& Colour, bool bWorldSpace);
	void UpdateArm(FArm& Arm, bool bLeft, const FVector& Head);

	UPROPERTY(Transient) TObjectPtr<AXRSeatedRigPawn> Rig;
	FArm Arms[2]; // 0 left, 1 right
	bool bBuilt = false;
};
