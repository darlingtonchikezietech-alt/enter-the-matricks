#include "Weapons/Feedback/MissileFeedbackComponent.h"
#include "Settings/PlayOptions.h"
#include "Weapons/ETMMissile.h"
#include "Weapons/MissileLockComponent.h"
#include "Weapons/MissilePodComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

UMissileFeedbackComponent::UMissileFeedbackComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // ticks only while something is animating
	PrimaryComponentTick.bTickEvenWhenPaused = true;     // so a pause never leaves a hand buzzing

	// Hard references so the placeholders are cooked into the package.
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Emissive(TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	static ConstructorHelpers::FObjectFinderOptional<USoundBase> Tone(TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
	static ConstructorHelpers::FObjectFinderOptional<USoundBase> Launch(TEXT("/Game/ETM/Audio/SFX/SFX_Launch.SFX_Launch"));
	PodShape = Cube.Get();
	FlashShape = Sphere.Get();
	GlowMaterialBase = Emissive.Get();
	ToneSound = Tone.Get();
	LaunchSound = Launch.Get();
}

void UMissileFeedbackComponent::SetSources(UMissilePodComponent* InPod, UMissileLockComponent* InLock)
{
	Pod = InPod;
	Lock = InLock;
	if (HasBegunPlay()) Bind();
}

void UMissileFeedbackComponent::BeginPlay()
{
	Super::BeginPlay();
	Build();
	Bind();
}

void UMissileFeedbackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HapticRemaining > 0.f) StopHaptic();
	Super::EndPlay(EndPlayReason);
}

void UMissileFeedbackComponent::Build()
{
	if (bBuilt) return;
	bBuilt = true;
	const float Side = bLeftHand ? -1.f : 1.f;

	PodMesh = NewObject<UStaticMeshComponent>(GetOwner(), MakeUniqueObjectName(GetOwner(), UStaticMeshComponent::StaticClass(), TEXT("MissilePodMesh")));
	PodMesh->SetStaticMesh(PodShape);
	PodMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); // cosmetic: never blocks or receives a shot
	PodMesh->SetCastShadow(false);
	PodMesh->SetupAttachment(this);
	PodMesh->SetRelativeLocation(FVector(PodOffset.X, PodOffset.Y * Side, PodOffset.Z));
	PodMesh->SetRelativeScale3D(PodSizeCm / 100.f);
	PodMesh->RegisterComponent();

	Flash = NewObject<UStaticMeshComponent>(GetOwner(), MakeUniqueObjectName(GetOwner(), UStaticMeshComponent::StaticClass(), TEXT("MissileLaunchFlash")));
	Flash->SetStaticMesh(FlashShape);
	Flash->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Flash->SetCastShadow(false);
	Flash->SetupAttachment(this);
	Flash->SetUsingAbsoluteLocation(true);
	Flash->SetUsingAbsoluteScale(true);
	Flash->SetWorldScale3D(FVector(LaunchFlashCm / 100.f));
	if (GlowMaterialBase)
	{
		FlashMaterial = UMaterialInstanceDynamic::Create(GlowMaterialBase, this);
		FlashMaterial->SetVectorParameterValue(TEXT("Color"), LaunchColor * 3.f);
		Flash->SetMaterial(0, FlashMaterial);
	}
	Flash->SetVisibility(false);
	Flash->RegisterComponent();
}

void UMissileFeedbackComponent::Bind()
{
	if (bBound) return;
	if (Pod)
	{
		Pod->OnMissileLaunched.AddUniqueDynamic(this, &UMissileFeedbackComponent::HandleLaunched);
		Pod->OnDryFire.AddUniqueDynamic(this, &UMissileFeedbackComponent::HandleDryFire);
	}
	if (Lock) Lock->OnLockChanged.AddUniqueDynamic(this, &UMissileFeedbackComponent::HandleLockChanged);
	bBound = Pod || Lock;
}

void UMissileFeedbackComponent::WakeUp()
{
	SetComponentTickEnabled(true);
}

void UMissileFeedbackComponent::HandleLaunched(AETMMissile* Missile)
{
	if (!bBuilt) Build();
	++LaunchesShown;
	RecoilRemaining = PodRecoverSeconds;
	FlashRemaining = LaunchFlashSeconds;
	const FVector At = Missile ? Missile->GetActorLocation() : GetComponentLocation();
	if (Flash)
	{
		Flash->SetWorldLocation(At);
		Flash->SetWorldScale3D(FVector(LaunchFlashCm / 100.f * (UETMPlayOptions::Get(this).bReducedFlash ? 0.5f : 1.f)));
		Flash->SetVisibility(true);
	}
	PlayHaptic(LaunchHapticAmplitude, LaunchHapticSeconds);
	PlaySound(LaunchSound, At, 0.7f, 1.f); // five can overlap
	AdvanceFeedback(0.f);
	WakeUp();
}

void UMissileFeedbackComponent::HandleDryFire()
{
	++DryClicks;
	PlayHaptic(DryHapticAmplitude, DryHapticSeconds);
	PlaySound(ToneSound, PodMesh ? PodMesh->GetComponentLocation() : GetComponentLocation(), 0.7f, 3.f); // dry click
	WakeUp();
}

void UMissileFeedbackComponent::HandleLockChanged(AEnemyBase* LockedTarget)
{
	if (!LockedTarget) return; // only acquiring a lock is announced
	++LockPulses;
	PlayHaptic(LockHapticAmplitude, LockHapticSeconds);
	PlaySound(ToneSound, GetComponentLocation(), 0.8f, 1.6f); // high ping
	WakeUp();
}

void UMissileFeedbackComponent::PlaySound(USoundBase* Sound, const FVector& Location, float Volume, float Pitch) const
{
	UETMPlayOptions::PlaySoundAt(this, Sound, Location, Volume, Pitch);
}

bool UMissileFeedbackComponent::IsInLeftHand() const
{
	return bLeftHand != UETMPlayOptions::Get(this).bSwapHands;
}

void UMissileFeedbackComponent::PlayHaptic(float Amplitude, float Duration)
{
	LastHaptic.Amplitude = FMath::Clamp(Amplitude * HapticStrength, 0.f, 1.f);
	LastHaptic.Frequency = 0.6f;
	LastHaptic.Duration = Duration;
	LastHaptic.bLeftHand = IsInLeftHand();
	if (LastHaptic.Amplitude <= 0.f) return; // haptics off

	HapticRemaining = FMath::Max(HapticRemaining, Duration);
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr)
	{
		Controller->SetHapticsByValue(LastHaptic.Frequency, LastHaptic.Amplitude, IsInLeftHand() ? EControllerHand::Left : EControllerHand::Right);
	}
}

void UMissileFeedbackComponent::StopHaptic()
{
	HapticRemaining = 0.f;
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr)
	{
		Controller->SetHapticsByValue(0.f, 0.f, IsInLeftHand() ? EControllerHand::Left : EControllerHand::Right);
	}
}

void UMissileFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (GetWorld() && GetWorld()->IsPaused())
	{
		if (HapticRemaining > 0.f) StopHaptic();
		return; // visuals hold still while paused
	}
	AdvanceFeedback(DeltaTime);
	if (HapticRemaining <= 0.f && FlashRemaining <= 0.f && RecoilRemaining <= 0.f) SetComponentTickEnabled(false);
}

void UMissileFeedbackComponent::AdvanceFeedback(float DeltaTime)
{
	if (HapticRemaining > 0.f)
	{
		HapticRemaining -= DeltaTime;
		if (HapticRemaining <= 0.f) StopHaptic();
	}
	if (FlashRemaining > 0.f)
	{
		FlashRemaining -= DeltaTime;
		if (FlashRemaining <= 0.f && Flash) Flash->SetVisibility(false);
	}
	if (RecoilRemaining > 0.f) RecoilRemaining = FMath::Max(0.f, RecoilRemaining - DeltaTime);
	if (PodMesh)
	{
		const float Side = bLeftHand ? -1.f : 1.f;
		PodMesh->SetRelativeLocation(FVector(PodOffset.X - GetPodRecoilCm(), PodOffset.Y * Side, PodOffset.Z));
	}
}

bool UMissileFeedbackComponent::IsLaunchFlashVisible() const { return Flash && Flash->IsVisible(); }

float UMissileFeedbackComponent::GetPodRecoilCm() const
{
	// Snaps back the full kick, then eases forward over the recovery time.
	const float T = PodRecoverSeconds > 0.f ? RecoilRemaining / PodRecoverSeconds : 0.f;
	return PodKickCm * T * T;
}
