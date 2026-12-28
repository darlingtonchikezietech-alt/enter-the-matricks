#include "Bosses/Base/BossEffectsComponent.h"
#include "Bosses/Base/BossBase.h"
#include "Enemies/Base/EnemyDeathBurst.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

UBossEffectsComponent::UBossEffectsComponent()
{
	PrimaryComponentTick.bCanEverTick = false; // the boss drives it

	// Hard references so the placeholders are cooked into the package.
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Emissive(TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> UnlitText(TEXT("/Engine/EngineMaterials/UnlitText.UnlitText"));
	static ConstructorHelpers::FObjectFinderOptional<USoundBase> Tone(TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
	static ConstructorHelpers::FObjectFinderOptional<USoundBase> Blast(TEXT("/Game/ETM/Audio/SFX/SFX_Blast.SFX_Blast"));
	BallShape = Sphere.Get();
	BoxShape = Cube.Get();
	GlowBase = Emissive.Get();
	TextMaterial = UnlitText.Get();
	ToneSound = Tone.Get();
	BlastSound = Blast.Get();
}

void UBossEffectsComponent::BeginPlay()
{
	Super::BeginPlay();
	if (bBuilt || !GetOwner()) return;
	bBuilt = true;
	Build();
}

UStaticMeshComponent* UBossEffectsComponent::MakeShape(UStaticMesh* Mesh, UMaterialInterface* Material)
{
	UStaticMeshComponent* Shape = NewObject<UStaticMeshComponent>(GetOwner());
	Shape->SetStaticMesh(Mesh);
	if (Material) Shape->SetMaterial(0, Material);
	Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision); // never stops a shot meant for the boss
	Shape->SetCastShadow(false);
	Shape->SetupAttachment(this);
	Shape->SetUsingAbsoluteLocation(true);
	Shape->SetUsingAbsoluteRotation(true);
	Shape->SetUsingAbsoluteScale(true);
	Shape->SetVisibility(false);
	Shape->RegisterComponent();
	return Shape;
}

UMaterialInstanceDynamic* UBossEffectsComponent::MakeGlow(const FLinearColor& Color)
{
	if (!GlowBase) return nullptr;
	UMaterialInstanceDynamic* Glow = UMaterialInstanceDynamic::Create(GlowBase, this);
	Glow->SetVectorParameterValue(TEXT("Color"), Color); // over 1 so it reads as light
	return Glow;
}

void UBossEffectsComponent::Build()
{
	Warning = NewObject<UTextRenderComponent>(GetOwner());
	Warning->SetHorizontalAlignment(EHTA_Center);
	Warning->SetVerticalAlignment(EVRTA_TextCenter);
	Warning->SetWorldSize(110.f); // read from 23 m
	Warning->SetTextRenderColor(FColor(255, 120, 40));
	if (TextMaterial) Warning->SetTextMaterial(TextMaterial);
	Warning->SetCastShadow(false);
	Warning->SetupAttachment(this);
	Warning->SetUsingAbsoluteLocation(true);
	Warning->SetUsingAbsoluteRotation(true);
	Warning->SetVisibility(false);
	Warning->RegisterComponent();
}

void UBossEffectsComponent::Advance(float DeltaSeconds)
{
	if (!bBuilt) return;
	UpdateAttack(DeltaSeconds);
	UpdateDeath(DeltaSeconds);
}

FVector UBossEffectsComponent::PlayerEye() const
{
	const ABossBase* Boss = Cast<ABossBase>(GetOwner());
	const AActor* Rig = Boss ? Boss->Target.Get() : nullptr;
	if (!Rig) return GetComponentLocation() + GetForwardVector() * 1000.f;
	if (const UCameraComponent* Camera = Rig->FindComponentByClass<UCameraComponent>()) return Camera->GetComponentLocation();
	return Rig->GetActorLocation();
}

FVector UBossEffectsComponent::ImpactPoint() const
{
	const FVector Eye = PlayerEye();
	return Eye + (GetComponentLocation() - Eye).GetSafeNormal2D() * ImpactStandOffCm - FVector(0.f, 0.f, 50.f);
}

void UBossEffectsComponent::HideAttack()
{
	if (Warning) Warning->SetVisibility(false);
}

void UBossEffectsComponent::ShowWarning(const TCHAR* Text)
{
	if (!Warning) return;
	const FVector At = GetComponentLocation() + FVector(0.f, 0.f, WarningHeightCm);
	Warning->SetText(FText::FromString(Text));
	Warning->SetWorldLocationAndRotation(At, (PlayerEye() - At).Rotation());
	Warning->SetVisibility(true);
}

FString UBossEffectsComponent::GetWarningText() const
{
	return Warning && Warning->IsVisible() ? Warning->Text.ToString() : FString();
}

void UBossEffectsComponent::PlaySound(USoundBase* Sound, const FVector& Location, float Volume, float Pitch) const
{
	if (Sound && GetWorld() && GetWorld()->bAllowAudioPlayback) UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, Volume, Pitch);
}

void UBossEffectsComponent::BeginDeath()
{
	HideAttack();
	DeathAge = 0.f;
	DeathBlasts = 0;
	DeathFrame = FTransform(GetOwner()->GetActorRotation(), GetOwner()->GetActorLocation());
}

void UBossEffectsComponent::UpdateDeath(float DeltaSeconds)
{
	if (DeathAge < 0.f) return;
	DeathAge += DeltaSeconds;

	const TConstArrayView<FDeathBlast> Chain = GetDeathChain();
	while (DeathBlasts < Chain.Num() && DeathAge >= Chain[DeathBlasts].Time)
	{
		const FDeathBlast& Blast = Chain[DeathBlasts++];
		const FVector At = DeathFrame.TransformPosition(Blast.At);
		AEnemyDeathBurst::SpawnBurst(GetWorld(), At, Blast.Size, DeathColor, 1.4f);
		PlaySound(BlastSound, At, 0.8f, 1.f);
	}

	if (DeathAge < FinalBlastSeconds)
	{
		// It gives way: down and forward while the blasts run over it.
		const float T = FMath::Square(DeathAge / FinalBlastSeconds);
		GetOwner()->SetActorLocationAndRotation(DeathFrame.GetLocation() - FVector(0.f, 0.f, DeathSinkCm * T),
			DeathFrame.Rotator() + FRotator(DeathPitch * T, 0.f, 0.f));
		return;
	}
	ShowFinalBlast(DeathFrame);
	++DeathBlasts;
	GetOwner()->SetActorHiddenInGame(true); // visible again when a retry activates it
	DeathAge = -1.f;
}

void UBossEffectsComponent::ShowFinalBlast(const FTransform& Frame)
{
	const FVector Middle = Frame.GetLocation() - FVector(0.f, 0.f, DeathSinkCm);
	AEnemyDeathBurst::SpawnBurst(GetWorld(), Middle, 1000.f, DeathColor, 2.2f, 1000.f);
	PlaySound(BlastSound, Middle, 1.f, 0.6f);
}

void UBossEffectsComponent::Reset()
{
	HideAttack();
	DeathAge = -1.f;
}
