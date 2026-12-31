#include "Bosses/Base/BossBase.h"
#include "Encounters/EncounterDirector.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Kismet/GameplayStatics.h"

const FName ABossBase::CorePart(TEXT("Core"));

ABossBase::ABossBase()
{
	MaxHealth = 100000.f;       // unused: the hull is immune and a boss dies when its core breaks
	bExplodeOnDeath = false;    // a boss has its own death sequence
	bInterruptsScore = true;
	StaggerDamageThreshold = 0.f;
	bUsesAttackToken = false;   // the boss always gets its attack; its phase limits the adds to 1 token
	MarkPooled();               // parked after death, not destroyed (see header)
}

FEnemyPart ABossBase::MakeBossPart(FName Name, float Health, bool bInterrupts)
{
	FEnemyPart Part;
	Part.PartName = Name;
	Part.MaxHealth = Health;
	Part.bInterruptOnBreak = bInterrupts;
	return Part;
}

void ABossBase::BeginPlay()
{
	Super::BeginPlay();
	HomeTransform = GetActorTransform();
	SetDirector(Director);
}

void ABossBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetDirector(nullptr);
	Super::EndPlay(EndPlayReason);
}

void ABossBase::SetDirector(AEncounterDirector* InDirector)
{
	if (Director && Director != InDirector)
	{
		Director->OnPhaseStarted.RemoveDynamic(this, &ABossBase::HandleDirectorPhaseStarted);
	}
	Director = InDirector;
	if (Director)
	{
		Director->OnPhaseStarted.AddUniqueDynamic(this, &ABossBase::HandleDirectorPhaseStarted);
	}
}

void ABossBase::HandleDirectorPhaseStarted(int32 PhaseIndex, FName PhaseName)
{
	// Also fires when a retry rebuilds the boss phase: the boss comes back at full health (P-04).
	if (PhaseName == BossPhaseName && !IsActive())
	{
		Activate(HomeTransform);
	}
}

void ABossBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateBehavior(DeltaSeconds);
	AdvanceEffects(DeltaSeconds);
}

void ABossBase::SimulateStep(float DeltaSeconds)
{
	AdvanceState(DeltaSeconds);
	UpdateBehavior(DeltaSeconds);
	AdvanceEffects(DeltaSeconds);
}

AActor* ABossBase::ResolveTarget()
{
	if (!Target) Target = UGameplayStatics::GetPlayerPawn(this, 0);
	return Target;
}

FVector ABossBase::GetAimPoint() const
{
	for (const FName Name : GetTargetNames())
	{
		if (!IsTargetExposed(Name)) continue;
		if (const UStaticMeshComponent* Mesh = GetTargetMesh(Name)) return Mesh->GetComponentLocation();
	}
	return Super::GetAimPoint();
}

void ABossBase::SetExposed(FName TargetName, bool bExposedNow, float Seconds)
{
	if (bExposedNow && IsPartBroken(TargetName)) return;
	const bool bWas = Exposed.Contains(TargetName);
	if (bExposedNow) Exposed.Add(TargetName); else Exposed.Remove(TargetName);
	if (bExposedNow && TargetName == CorePart)
	{
		const FEnemyPart* Core = Parts.FindByPredicate([](const FEnemyPart& Part) { return Part.PartName == CorePart; });
		CoreBudget = Core ? Core->MaxHealth * MaxCoreLossPerOpening : 0.f;
	}

	if (UStaticMeshComponent* Mesh = GetTargetMesh(TargetName))
	{
		Mesh->SetCollisionEnabled(bExposedNow ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	}
	if (UStaticMeshComponent* Shutter = GetTargetShutter(TargetName))
	{
		Shutter->SetVisibility(!bExposedNow);
	}
	if (bExposedNow || bWas)
	{
		OnTargetExposed.Broadcast(TargetName, bExposedNow, Seconds);
	}
}

void ABossBase::CloseEverything()
{
	for (const FName TargetName : GetTargetNames()) SetExposed(TargetName, false);
}

void ABossBase::ResetPart(FName PartName)
{
	for (FEnemyPart& Part : Parts)
	{
		if (Part.PartName == PartName)
		{
			Part.Health = Part.MaxHealth;
			Part.bBroken = false;
		}
	}
}

float ABossBase::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const FPointDamageEvent* Point = DamageEvent.IsOfType(FPointDamageEvent::ClassID) ? static_cast<const FPointDamageEvent*>(&DamageEvent) : nullptr;
	const UPrimitiveComponent* HitComponent = Point ? Point->HitInfo.GetComponent() : nullptr;

	// Damage that names no component is refused too, so a blast cannot wear the boss down outside its windows.
	bool bOnExposedTarget = false;
	for (const FName TargetName : Exposed)
	{
		if (HitComponent && HitComponent->ComponentHasTag(TargetName)) bOnExposedTarget = true;
	}
	if (bOnExposedTarget)
	{
		if (!HitComponent->ComponentHasTag(CorePart)) return Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
		const float Applied = Super::TakeDamage(FMath::Min(DamageAmount, CoreBudget), DamageEvent, EventInstigator, DamageCauser);
		CoreBudget -= Applied;
		if (CoreBudget <= KINDA_SMALL_NUMBER && IsTargetExposed(CorePart))
		{
			SetExposed(CorePart, false);
			HandleCoreSpent();
		}
		return Applied;
	}
	if (IsActive())
	{
		++DeflectedCount;
		OnDeflected.Broadcast(Point ? FVector(Point->HitInfo.ImpactPoint) : GetActorLocation());
	}
	return 0.f;
}
