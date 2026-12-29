#include "Weapons/MissileLockComponent.h"
#include "Weapons/CannonComponent.h"
#include "Enemies/Base/EnemyBase.h"
#include "Engine/World.h"
#include "EngineUtils.h"

UMissileLockComponent::UMissileLockComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UMissileLockComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AdvanceLock(DeltaTime);
}

bool UMissileLockComponent::IsValidTarget(const AEnemyBase* Enemy) const
{
	return IsValid(Enemy) && Enemy->IsThreat();
}

bool UMissileLockComponent::IsInView(const AEnemyBase* Enemy, const FVector& From, const FVector& To) const
{
	// Blocked only by the world: other enemies in the way do not hide a target (the missile flies around them).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ETMMissileLockView), false, GetOwner());
	TArray<FHitResult> Hits;
	GetWorld()->LineTraceMultiByChannel(Hits, From, To, ECC_Visibility, Params);
	for (const FHitResult& Hit : Hits)
	{
		const AActor* Actor = Hit.GetActor();
		if (Actor == Enemy) return true;
		if (Actor && Actor->IsA<AEnemyBase>()) continue;
		if (Hit.bBlockingHit) return false;
	}
	return true;
}

AEnemyBase* UMissileLockComponent::FindAimedEnemy() const
{
	return Cannon ? FindEnemyAlong(Cannon->GetMuzzleLocation(), Cannon->GetBarrelDirection(), AimConeDeg) : nullptr;
}

AEnemyBase* UMissileLockComponent::FindEnemyAlong(const FVector& Muzzle, const FVector& Direction, float ConeDeg) const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FVector Barrel = Direction.GetSafeNormal();
	const float CosCone = FMath::Cos(FMath::DegreesToRadians(ConeDeg));

	AEnemyBase* Best = nullptr;
	float BestCos = CosCone;
	for (TActorIterator<AEnemyBase> It(World); It; ++It)
	{
		AEnemyBase* Enemy = *It;
		if (!IsValidTarget(Enemy)) continue;
		const FVector Centre = Enemy->GetAimPoint();
		const FVector ToEnemy = Centre - Muzzle;
		const float Distance = ToEnemy.Size();
		if (Distance < KINDA_SMALL_NUMBER || Distance > MaxRangeCm) continue;
		const float Cos = FVector::DotProduct(ToEnemy / Distance, Barrel);
		if (Cos < BestCos) continue;
		if (!IsInView(Enemy, Muzzle, Centre)) continue;
		Best = Enemy;
		BestCos = Cos;
	}
	return Best;
}

void UMissileLockComponent::AdvanceLock(float DeltaTime)
{
	Settings.AcquireSeconds = AcquireSeconds;
	Settings.BreakSeconds = BreakSeconds;

	// The model keeps raw keys. After Step, Locked is either null or validated this frame, and Candidate is either
	// this frame's Aimed or the locked target, so the casts below never touch a stale actor.
	AEnemyBase* Aimed = FindAimedEnemy();
	const bool bChanged = State.Step(Aimed, IsValidTarget(LockedTarget.Get()), DeltaTime, Settings);
	CandidateTarget = static_cast<AEnemyBase*>(const_cast<void*>(State.Locked ? State.Locked : State.Candidate));
	if (bChanged)
	{
		LockedTarget = static_cast<AEnemyBase*>(const_cast<void*>(State.Locked));
		OnLockChanged.Broadcast(LockedTarget.Get());
	}
}

void UMissileLockComponent::ClearLock()
{
	const bool bWasLocked = LockedTarget.IsValid();
	State.Clear();
	LockedTarget.Reset();
	CandidateTarget.Reset();
	if (bWasLocked) OnLockChanged.Broadcast(nullptr);
}
