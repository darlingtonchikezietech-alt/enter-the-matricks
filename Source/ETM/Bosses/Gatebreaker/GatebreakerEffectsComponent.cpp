#include "Bosses/Gatebreaker/GatebreakerEffectsComponent.h"
#include "Bosses/Gatebreaker/Gatebreaker.h"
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

namespace
{
	constexpr int32 TailBalls = 7;
	constexpr float TailSpacing = 0.05f;    // of the whole flight
	constexpr float ChargeMinCm = 30.f;
	constexpr float ChargeMaxCm = 130.f;    // wider than the 80 cm chamber: the glow is where to shoot
	constexpr float FireballCm = 110.f;
	constexpr float ShellCm = 60.f;
	constexpr float BarrelLengthCm = 260.f;
	constexpr float WarningHeightCm = 760.f;

	/** Explosions running over the hull before the last one: when, and where in the boss's own frame. */
	struct FDeathBlast { float Time; FVector At; float Size; };
	const FDeathBlast DeathChain[] = {
		{ 0.0f, FVector(300.f, 0.f, 330.f), 260.f },
		{ 0.4f, FVector(80.f, -230.f, 450.f), 220.f },
		{ 0.8f, FVector(240.f, 180.f, 260.f), 240.f },
		{ 1.2f, FVector(80.f, 230.f, 450.f), 220.f },
		{ 1.6f, FVector(260.f, -140.f, 210.f), 280.f },
		{ 2.0f, FVector(200.f, 0.f, 420.f), 320.f },
	};
}

UGatebreakerEffectsComponent::UGatebreakerEffectsComponent()
{
	PrimaryComponentTick.bCanEverTick = false; // the boss drives it

	// Hard references so the placeholders are cooked into the package.
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Emissive(TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> UnlitText(TEXT("/Engine/EngineMaterials/UnlitText.UnlitText"));
	static ConstructorHelpers::FObjectFinderOptional<USoundBase> Tone(TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
	static ConstructorHelpers::FObjectFinderOptional<USoundBase> Blast(TEXT("/Game/ETM/Audio/SFX/SFX_Blast.SFX_Blast"));
	BallShape = Sphere.Get();
	GlowBase = Emissive.Get();
	TextMaterial = UnlitText.Get();
	ToneSound = Tone.Get();
	BlastSound = Blast.Get();
}

void UGatebreakerEffectsComponent::BeginPlay()
{
	Super::BeginPlay();
	Build();
}

AGatebreaker* UGatebreakerEffectsComponent::GetBoss() const { return Cast<AGatebreaker>(GetOwner()); }

UStaticMeshComponent* UGatebreakerEffectsComponent::MakeBall(UMaterialInterface* Material)
{
	UStaticMeshComponent* Ball = NewObject<UStaticMeshComponent>(GetOwner());
	Ball->SetStaticMesh(BallShape);
	if (Material) Ball->SetMaterial(0, Material);
	Ball->SetCollisionEnabled(ECollisionEnabled::NoCollision); // never stops a shot meant for the boss
	Ball->SetCastShadow(false);
	Ball->SetupAttachment(this);
	Ball->SetUsingAbsoluteLocation(true);
	Ball->SetUsingAbsoluteRotation(true);
	Ball->SetUsingAbsoluteScale(true);
	Ball->SetVisibility(false);
	Ball->RegisterComponent();
	return Ball;
}

void UGatebreakerEffectsComponent::Build()
{
	if (bBuilt || !GetOwner()) return;
	bBuilt = true;
	if (GlowBase)
	{
		ChargeMaterial = UMaterialInstanceDynamic::Create(GlowBase, this);
		ChargeMaterial->SetVectorParameterValue(TEXT("Color"), FurnaceColor * 3.f); // over 1 so it reads as light
		ShotMaterial = UMaterialInstanceDynamic::Create(GlowBase, this);
	}
	Charge = MakeBall(ChargeMaterial);
	for (int32 i = 0; i <= TailBalls; ++i) Shot.Add(MakeBall(ShotMaterial));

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

// ---------------------------------------------------------------------------------------------
// Attacks
// ---------------------------------------------------------------------------------------------

FVector UGatebreakerEffectsComponent::PlayerEye() const
{
	const AGatebreaker* Boss = GetBoss();
	const AActor* Rig = Boss ? Boss->Target.Get() : nullptr;
	if (!Rig) return GetComponentLocation() + GetForwardVector() * 1000.f;
	if (const UCameraComponent* Camera = Rig->FindComponentByClass<UCameraComponent>()) return Camera->GetComponentLocation();
	return Rig->GetActorLocation();
}

FVector UGatebreakerEffectsComponent::ImpactPoint() const
{
	const FVector Eye = PlayerEye();
	return Eye + (GetComponentLocation() - Eye).GetSafeNormal2D() * ImpactStandOffCm - FVector(0.f, 0.f, 50.f);
}

FVector UGatebreakerEffectsComponent::PathPoint(float Progress) const
{
	return FMath::Lerp(ShotFrom, ShotTo, Progress) + FVector(0.f, 0.f, ShotArc * 4.f * Progress * (1.f - Progress));
}

void UGatebreakerEffectsComponent::Advance(float DeltaSeconds)
{
	if (!bBuilt) return;
	UpdateAttack(DeltaSeconds);
	UpdateDeath(DeltaSeconds);
}

void UGatebreakerEffectsComponent::UpdateAttack(float DeltaSeconds)
{
	AGatebreaker* Boss = GetBoss();
	const EGatebreakerAttack Attack = Boss ? Boss->GetCurrentAttack() : EGatebreakerAttack::None;
	if (Attack == EGatebreakerAttack::None || Boss->GetState() != EEnemyState::Attacking)
	{
		HideAttack();
		return;
	}

	const bool bFurnace = Attack == EGatebreakerAttack::Furnace;
	const float Total = FMath::Max(0.01f, bFurnace ? Boss->FurnaceChargeSeconds : Boss->ArtilleryTelegraphSeconds);
	const float Flight = FMath::Clamp(bFurnace ? FurnaceFlightSeconds : ArtilleryFlightSeconds, 0.05f, Total);
	const float Remaining = Boss->GetAttackTimeRemaining();
	const FVector Mouth = Boss->Chamber->GetComponentLocation() + Boss->GetActorForwardVector() * 60.f;

	ShowWarning(bFurnace ? TEXT("! FURNACE BLAST !") : TEXT("! ARTILLERY !"));

	if (Remaining > Flight)
	{
		// Charging. The pings speed up and rise in pitch as the shot nears.
		const float Progress = FMath::Clamp((Total - Remaining) / FMath::Max(0.01f, Total - Flight), 0.f, 1.f);
		SincePing += DeltaSeconds;
		if (SincePing >= FMath::Lerp(0.4f, 0.15f, Progress))
		{
			SincePing = 0.f;
			PlaySound(ToneSound, GetComponentLocation(), 1.f, bFurnace ? FMath::Lerp(0.4f, 1.f, Progress) : FMath::Lerp(1.f, 1.8f, Progress));
		}
		if (bFurnace)
		{
			Charge->SetWorldLocation(Mouth);
			Charge->SetWorldScale3D(FVector(FMath::Lerp(ChargeMinCm, ChargeMaxCm, Progress) / 100.f));
		}
		Charge->SetVisibility(bFurnace);
		return;
	}

	if (!bShotInFlight)
	{
		bShotInFlight = true;
		Charge->SetVisibility(false);
		ShotFrom = bFurnace ? Mouth : Boss->ArtilleryPivot->GetComponentLocation() + Boss->ArtilleryPivot->GetForwardVector() * BarrelLengthCm;
		ShotTo = ImpactPoint();
		ShotArc = bFurnace ? 0.f : ArtilleryArcCm;
		const FLinearColor Color = bFurnace ? FurnaceColor : ArtilleryColor;
		if (ShotMaterial) ShotMaterial->SetVectorParameterValue(TEXT("Color"), Color * 4.f);
		AEnemyDeathBurst::SpawnBurst(GetWorld(), ShotFrom, 200.f, Color); // muzzle flash
		PlaySound(BlastSound, ShotFrom, 0.8f, bFurnace ? 1.1f : 1.4f);
	}

	// The projectile and its tail lie along the path flown so far, thinning toward the back.
	const float Progress = FMath::Clamp(1.f - Remaining / Flight, 0.f, 1.f);
	const float Size = bFurnace ? FireballCm : ShellCm;
	for (int32 i = 0; i < Shot.Num(); ++i)
	{
		const float At = Progress - i * TailSpacing;
		Shot[i]->SetVisibility(At >= 0.f);
		if (At < 0.f) continue;
		Shot[i]->SetWorldLocation(PathPoint(At));
		Shot[i]->SetWorldScale3D(FVector(Size / 100.f * (1.f - float(i) / Shot.Num())));
	}
}

void UGatebreakerEffectsComponent::HandleImpact(EGatebreakerAttack Attack)
{
	if (!bBuilt || Attack == EGatebreakerAttack::None) return;
	++ImpactsShown;
	const FVector At = bShotInFlight ? ShotTo : ImpactPoint();
	AEnemyDeathBurst::SpawnBurst(GetWorld(), At, 220.f, Attack == EGatebreakerAttack::Furnace ? FurnaceColor : ArtilleryColor);
	PlaySound(BlastSound, At, 1.f, 0.9f);
	HideAttack();
}

void UGatebreakerEffectsComponent::HandleInterrupted()
{
	if (!bBuilt) return;
	const AGatebreaker* Boss = GetBoss();
	const FVector At = bShotInFlight ? GetProjectileLocation() : (Boss ? Boss->Chamber->GetComponentLocation() : GetComponentLocation());
	AEnemyDeathBurst::SpawnBurst(GetWorld(), At, 200.f, FLinearColor(0.5f, 0.8f, 1.f)); // pale blue: yours, not his
	PlaySound(ToneSound, At, 1.f, 0.5f);
	HideAttack();
}

void UGatebreakerEffectsComponent::HideAttack()
{
	bShotInFlight = false;
	SincePing = 1.f; // the next charge pings at once
	if (Charge) Charge->SetVisibility(false);
	for (UStaticMeshComponent* Ball : Shot) Ball->SetVisibility(false);
	if (Warning) Warning->SetVisibility(false);
}

void UGatebreakerEffectsComponent::ShowWarning(const TCHAR* Text)
{
	if (!Warning) return;
	const FVector At = GetComponentLocation() + FVector(0.f, 0.f, WarningHeightCm);
	Warning->SetText(FText::FromString(Text));
	Warning->SetWorldLocationAndRotation(At, (PlayerEye() - At).Rotation());
	Warning->SetVisibility(true);
}

void UGatebreakerEffectsComponent::PlaySound(USoundBase* Sound, const FVector& Location, float Volume, float Pitch) const
{
	if (Sound && GetWorld() && GetWorld()->bAllowAudioPlayback) UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, Volume, Pitch);
}

// ---------------------------------------------------------------------------------------------
// Death
// ---------------------------------------------------------------------------------------------

void UGatebreakerEffectsComponent::BeginDeath()
{
	HideAttack();
	DeathAge = 0.f;
	DeathBlasts = 0;
	DeathLocation = GetOwner()->GetActorLocation();
	DeathRotation = GetOwner()->GetActorRotation();
}

void UGatebreakerEffectsComponent::UpdateDeath(float DeltaSeconds)
{
	if (DeathAge < 0.f) return;
	DeathAge += DeltaSeconds;
	const FTransform Frame(DeathRotation, DeathLocation);

	while (DeathBlasts < UE_ARRAY_COUNT(DeathChain) && DeathAge >= DeathChain[DeathBlasts].Time)
	{
		const FDeathBlast& Blast = DeathChain[DeathBlasts++];
		const FVector At = Frame.TransformPosition(Blast.At);
		AEnemyDeathBurst::SpawnBurst(GetWorld(), At, Blast.Size, FurnaceColor, 1.4f);
		PlaySound(BlastSound, At, 0.8f, 1.f);
	}

	if (DeathAge < FinalBlastSeconds)
	{
		// Legs give way: he settles and tips forward while the blasts run over him.
		const float T = FMath::Square(DeathAge / FinalBlastSeconds);
		GetOwner()->SetActorLocationAndRotation(DeathLocation - FVector(0.f, 0.f, 120.f * T), DeathRotation + FRotator(-12.f * T, 0.f, 0.f));
		return;
	}

	// The last blast is far larger than any other, slower, and white-hot inside. It takes the hull with it.
	const FVector Middle = Frame.TransformPosition(FVector(0.f, 0.f, 300.f));
	AEnemyDeathBurst::SpawnBurst(GetWorld(), Middle, 1000.f, FurnaceColor, 2.2f, 1000.f);
	AEnemyDeathBurst::SpawnBurst(GetWorld(), Frame.TransformPosition(FVector(420.f, 0.f, 330.f)), 500.f, FLinearColor(1.f, 0.9f, 0.7f), 2.f, 500.f);
	PlaySound(BlastSound, Middle, 1.f, 0.6f);
	++DeathBlasts;
	GetOwner()->SetActorHiddenInGame(true); // visible again when a retry activates him
	DeathAge = -1.f;
}

void UGatebreakerEffectsComponent::Reset()
{
	HideAttack();
	DeathAge = -1.f;
}

// ---------------------------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------------------------

bool UGatebreakerEffectsComponent::IsChargeVisible() const { return Charge && Charge->IsVisible(); }
bool UGatebreakerEffectsComponent::IsProjectileVisible() const { return Shot.Num() > 0 && Shot[0]->IsVisible(); }
FVector UGatebreakerEffectsComponent::GetProjectileLocation() const { return Shot.Num() > 0 ? Shot[0]->GetComponentLocation() : FVector::ZeroVector; }
FString UGatebreakerEffectsComponent::GetWarningText() const { return Warning && Warning->IsVisible() ? Warning->Text.ToString() : FString(); }
