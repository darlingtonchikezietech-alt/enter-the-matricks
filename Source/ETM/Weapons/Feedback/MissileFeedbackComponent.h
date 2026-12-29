// UMissileFeedbackComponent: presentation for one arm's missile pod (P-35, T-0064). Cosmetic only.
//   Launch  -> the pod (a small launcher on the outside of the cannon housing) kicks back and recovers,
//              a bright flash at the launch point, a strong haptic pulse on that hand, a low launch sound
//   Lock    -> a short haptic tick and a high ping when this arm's lock is acquired
//   Empty   -> a light haptic tick and a dry click when fire is pressed on an empty pod
// The pod moves, never the camera (bible section 11). Engine shapes, the emissive engine material and the
// engine tone only: placeholders until the VFX and audio passes (T-0034, T-0036).
// Attach under the arm's cannon, then call SetSources with that arm's pod and lock.
#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Weapons/Feedback/CannonFeedbackComponent.h"
#include "MissileFeedbackComponent.generated.h"

class AEnemyBase;
class AETMMissile;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMissileLockComponent;
class UMissilePodComponent;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS(ClassGroup = (ETM), meta = (BlueprintSpawnableComponent))
class ETM_API UMissileFeedbackComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UMissileFeedbackComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	/** One step of animation; TickComponent calls it, tests may too. */
	void AdvanceFeedback(float DeltaTime);

	/** The pod and lock this presentation follows. Call before BeginPlay (the rig does) or any time after. */
	void SetSources(UMissilePodComponent* InPod, UMissileLockComponent* InLock);

	UFUNCTION() void HandleLaunched(AETMMissile* Missile);
	UFUNCTION() void HandleDryFire();
	UFUNCTION() void HandleLockChanged(AEnemyBase* LockedTarget);

	// ---- Queries (tests) ----
	UFUNCTION(BlueprintPure, Category = "ETM|Feedback") bool IsLaunchFlashVisible() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Feedback") float GetPodRecoilCm() const;
	UFUNCTION(BlueprintPure, Category = "ETM|Feedback") FCannonHapticPulse GetLastHaptic() const { return LastHaptic; }
	UFUNCTION(BlueprintPure, Category = "ETM|Feedback") int32 GetLaunchesShown() const { return LaunchesShown; }
	UFUNCTION(BlueprintPure, Category = "ETM|Feedback") int32 GetLockPulses() const { return LockPulses; }
	UFUNCTION(BlueprintPure, Category = "ETM|Feedback") int32 GetDryClicks() const { return DryClicks; }
	UStaticMeshComponent* GetPodMesh() const { return PodMesh; }

	// ---- Tuning ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Feedback") bool bLeftHand = false;
	/** Accessibility scale for every haptic pulse (0 turns them off), as for the cannon's feedback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ETM|Feedback", meta = (ClampMin = "0", ClampMax = "1")) float HapticStrength = 1.f;
	/** Pod placement in cannon space, on the outside of the housing (mirrored for the left arm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Pod") FVector PodOffset = FVector(20.f, 14.f, 4.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Pod") FVector PodSizeCm = FVector(34.f, 11.f, 11.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Pod") float PodKickCm = 7.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Pod") float PodRecoverSeconds = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Flash") float LaunchFlashSeconds = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Flash") float LaunchFlashCm = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Flash") FLinearColor LaunchColor = FLinearColor(1.f, 0.5f, 0.12f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Haptics") float LaunchHapticAmplitude = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Haptics") float LaunchHapticSeconds = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Haptics") float LockHapticAmplitude = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Haptics") float LockHapticSeconds = 0.05f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Haptics") float DryHapticAmplitude = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Haptics") float DryHapticSeconds = 0.03f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Assets") TObjectPtr<UStaticMesh> PodShape;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Assets") TObjectPtr<UStaticMesh> FlashShape;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Assets") TObjectPtr<UMaterialInterface> GlowMaterialBase;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Assets") TObjectPtr<USoundBase> ToneSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ETM|Feedback|Assets") TObjectPtr<USoundBase> LaunchSound;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void Build();
	void Bind();
	void PlayHaptic(float Amplitude, float Duration);
	/** The hand that feels this cannon: the other one while the hands are swapped. */
	bool IsInLeftHand() const;
	void StopHaptic();
	void PlaySound(USoundBase* Sound, const FVector& Location, float Volume, float Pitch) const;
	void WakeUp();

	UPROPERTY() TObjectPtr<UMissilePodComponent> Pod;
	UPROPERTY() TObjectPtr<UMissileLockComponent> Lock;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> PodMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Flash;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FlashMaterial;

	FCannonHapticPulse LastHaptic;
	float HapticRemaining = 0.f;
	float FlashRemaining = 0.f;
	float RecoilRemaining = 0.f;
	int32 LaunchesShown = 0;
	int32 LockPulses = 0;
	int32 DryClicks = 0;
	bool bBuilt = false;
	bool bBound = false;
};
