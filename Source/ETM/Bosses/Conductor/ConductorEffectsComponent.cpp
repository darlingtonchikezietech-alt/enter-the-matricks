#include "Bosses/Conductor/ConductorEffectsComponent.h"
#include "Bosses/Conductor/Conductor.h"
#include "Enemies/Base/EnemyDeathBurst.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	constexpr float BarMinCm = 60.f;
	constexpr float BarMaxCm = 900.f;    // far wider than any projectile: it cannot be dodged, only braced
	constexpr float BarThickCm = 24.f;
	const FVector BarStart(190.f, 0.f, -175.f); // in front of the emitter
}

UConductorEffectsComponent::UConductorEffectsComponent()
{
	WarningHeightCm = 330.f; // the actor's origin is the hanging body
	DeathColor = FLinearColor(0.75f, 0.35f, 1.f);
	DeathSinkCm = 420.f;     // the tether gives way
	DeathPitch = -25.f;
}

void UConductorEffectsComponent::Build()
{
	Super::Build();
	Bar = MakeShape(BoxShape, MakeGlow(SweepColor * 4.f));
}

void UConductorEffectsComponent::UpdateAttack(float DeltaSeconds)
{
	const AConductor* Boss = Cast<AConductor>(GetOwner());
	if (!Boss || !Boss->IsSweeping())
	{
		HideAttack();
		return;
	}
	ShowWarning(Boss->IsTargetExposed(AConductor::EmitterPart) ? TEXT("! SWEEP: SHOOT THE EMITTER !") : TEXT("! SWEEP: BRACE !"));

	const float Total = FMath::Max(0.01f, Boss->SweepWarningSeconds);
	const float Flight = FMath::Clamp(FlightSeconds, 0.05f, Total);
	const float Remaining = Boss->GetAttackTimeRemaining();
	const FVector From = Boss->GetActorTransform().TransformPosition(BarStart);
	FVector At = From;
	float Width = BarMaxCm;
	if (Remaining > Flight)
	{
		const float Progress = FMath::Clamp((Total - Remaining) / FMath::Max(0.01f, Total - Flight), 0.f, 1.f);
		Width = FMath::Lerp(BarMinCm, BarMaxCm, Progress);
		SincePing += DeltaSeconds;
		if (SincePing >= FMath::Lerp(0.4f, 0.15f, Progress))
		{
			SincePing = 0.f;
			PlaySound(ToneSound, GetComponentLocation(), 1.f, FMath::Lerp(1.6f, 0.6f, Progress)); // falling: not the furnace's rise
		}
	}
	else
	{
		if (!bInFlight)
		{
			bInFlight = true;
			PlaySound(BlastSound, From, 0.8f, 1.6f);
		}
		At = FMath::Lerp(From, ImpactPoint(), FMath::Clamp(1.f - Remaining / Flight, 0.f, 1.f));
	}
	Bar->SetWorldLocationAndRotation(At, Boss->GetActorRotation());
	Bar->SetWorldScale3D(FVector(BarThickCm, Width, BarThickCm) / 100.f);
	Bar->SetVisibility(true);
}

void UConductorEffectsComponent::HandleImpact()
{
	if (!bBuilt) return;
	++ImpactsShown;
	AEnemyDeathBurst::SpawnBurst(GetWorld(), ImpactPoint(), 220.f, SweepColor);
	PlaySound(BlastSound, ImpactPoint(), 1.f, 0.9f);
	HideAttack();
}

void UConductorEffectsComponent::HandleInterrupted()
{
	if (!bBuilt) return;
	const FVector At = IsBarVisible() ? GetBarLocation() : GetComponentLocation();
	AEnemyDeathBurst::SpawnBurst(GetWorld(), At, 200.f, FLinearColor(0.5f, 0.8f, 1.f)); // pale blue: yours, not its
	PlaySound(ToneSound, At, 1.f, 0.5f);
	HideAttack();
}

void UConductorEffectsComponent::HideAttack()
{
	Super::HideAttack();
	bInFlight = false;
	SincePing = 1.f; // the next warning pings at once
	if (Bar) Bar->SetVisibility(false);
}

TConstArrayView<UBossEffectsComponent::FDeathBlast> UConductorEffectsComponent::GetDeathChain() const
{
	static const FDeathBlast Chain[] = {
		{ 0.0f, FVector(160.f, 0.f, 20.f), 260.f },
		{ 0.4f, FVector(80.f, -300.f, -60.f), 220.f },
		{ 0.8f, FVector(80.f, 300.f, -100.f), 220.f },
		{ 1.2f, FVector(150.f, -120.f, -160.f), 240.f },
		{ 1.6f, FVector(150.f, 130.f, -240.f), 280.f },
		{ 2.0f, FVector(160.f, 0.f, -320.f), 320.f },
	};
	return Chain;
}

bool UConductorEffectsComponent::IsBarVisible() const { return Bar && Bar->IsVisible(); }
FVector UConductorEffectsComponent::GetBarLocation() const { return Bar ? Bar->GetComponentLocation() : FVector::ZeroVector; }
