#include "Bosses/Gatebreaker/GatebreakerEffectsComponent.h"
#include "Bosses/Gatebreaker/Gatebreaker.h"
#include "Enemies/Base/EnemyDeathBurst.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	constexpr int32 TailBalls = 7;
	constexpr float TailSpacing = 0.05f;    // of the whole flight
	constexpr float ChargeMinCm = 30.f;
	constexpr float ChargeMaxCm = 130.f;    // wider than the 80 cm chamber: the glow is where to shoot
	constexpr float FireballCm = 110.f;
	constexpr float ShellCm = 60.f;
	constexpr float BarrelLengthCm = 260.f;
}

AGatebreaker* UGatebreakerEffectsComponent::GetBoss() const { return Cast<AGatebreaker>(GetOwner()); }

void UGatebreakerEffectsComponent::Build()
{
	Super::Build();
	Charge = MakeShape(BallShape, MakeGlow(FurnaceColor * 3.f));
	ShotMaterial = MakeGlow(FurnaceColor * 4.f);
	for (int32 i = 0; i <= TailBalls; ++i) Shot.Add(MakeShape(BallShape, ShotMaterial));
}

// ---------------------------------------------------------------------------------------------
// Attacks
// ---------------------------------------------------------------------------------------------

FVector UGatebreakerEffectsComponent::PathPoint(float Progress) const
{
	return FMath::Lerp(ShotFrom, ShotTo, Progress) + FVector(0.f, 0.f, ShotArc * 4.f * Progress * (1.f - Progress));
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
	Super::HideAttack();
	bShotInFlight = false;
	SincePing = 1.f; // the next charge pings at once
	if (Charge) Charge->SetVisibility(false);
	for (UStaticMeshComponent* Ball : Shot) Ball->SetVisibility(false);
}

// ---------------------------------------------------------------------------------------------
// Death
// ---------------------------------------------------------------------------------------------

TConstArrayView<UBossEffectsComponent::FDeathBlast> UGatebreakerEffectsComponent::GetDeathChain() const
{
	static const FDeathBlast Chain[] = {
		{ 0.0f, FVector(300.f, 0.f, 330.f), 260.f },
		{ 0.4f, FVector(80.f, -230.f, 450.f), 220.f },
		{ 0.8f, FVector(240.f, 180.f, 260.f), 240.f },
		{ 1.2f, FVector(80.f, 230.f, 450.f), 220.f },
		{ 1.6f, FVector(260.f, -140.f, 210.f), 280.f },
		{ 2.0f, FVector(200.f, 0.f, 420.f), 320.f },
	};
	return Chain;
}

void UGatebreakerEffectsComponent::ShowFinalBlast(const FTransform& Frame)
{
	// Far larger than any other, slower, and white-hot inside.
	const FVector Middle = Frame.TransformPosition(FVector(0.f, 0.f, 300.f));
	AEnemyDeathBurst::SpawnBurst(GetWorld(), Middle, 1000.f, FurnaceColor, 2.2f, 1000.f);
	AEnemyDeathBurst::SpawnBurst(GetWorld(), Frame.TransformPosition(FVector(420.f, 0.f, 330.f)), 500.f, FLinearColor(1.f, 0.9f, 0.7f), 2.f, 500.f);
	PlaySound(BlastSound, Middle, 1.f, 0.6f);
}

// ---------------------------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------------------------

bool UGatebreakerEffectsComponent::IsChargeVisible() const { return Charge && Charge->IsVisible(); }
bool UGatebreakerEffectsComponent::IsProjectileVisible() const { return Shot.Num() > 0 && Shot[0]->IsVisible(); }
FVector UGatebreakerEffectsComponent::GetProjectileLocation() const { return Shot.Num() > 0 ? Shot[0]->GetComponentLocation() : FVector::ZeroVector; }
