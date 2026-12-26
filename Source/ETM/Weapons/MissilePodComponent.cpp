#include "Weapons/MissilePodComponent.h"
#include "Weapons/ETMMissile.h"
#include "Weapons/CannonComponent.h"
#include "Weapons/MissileLockComponent.h"
#include "Engine/World.h"

UMissilePodComponent::UMissilePodComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UMissilePodComponent::OnRegister()
{
	Super::OnRegister();
	Pod.Capacity = FMath::Max(1, Capacity);
	Pod.ReloadSeconds = ReloadSeconds;
	Pod.EmptyReloadSeconds = EmptyReloadSeconds;
	Pod.Count = Pod.Capacity;
	Pod.ReloadTimer = 0.f;
}

void UMissilePodComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AdvanceReload(DeltaTime);
}

void UMissilePodComponent::AdvanceReload(float DeltaTime)
{
	Pod.ReloadSeconds = ReloadSeconds;
	Pod.EmptyReloadSeconds = EmptyReloadSeconds;
	if (Pod.Step(DeltaTime)) OnMissileCountChanged.Broadcast(Pod.Count);
}

AETMMissile* UMissilePodComponent::Fire()
{
	UWorld* World = GetWorld();
	if (!World || !Cannon) return nullptr;
	if (Pod.Count <= 0)
	{
		OnDryFire.Broadcast();
		return nullptr;
	}

	const FVector Direction = Cannon->GetBarrelDirection().GetSafeNormal();
	const FVector Start = Cannon->GetMuzzleLocation() + Direction * LaunchOffsetCm;
	FActorSpawnParameters Params;
	Params.Owner = GetOwner(); // the rig: its missiles never stop on it and never damage it
	Params.Instigator = Cast<APawn>(GetOwner());
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	AETMMissile* Missile = World->SpawnActor<AETMMissile>(Start, Direction.Rotation(), Params);
	if (!Missile) return nullptr;

	Pod.TryFire();
	++MissilesFired;
	Missile->Launch(Direction, Lock ? Lock->GetLockedTarget() : nullptr);
	OnMissileLaunched.Broadcast(Missile);
	OnMissileCountChanged.Broadcast(Pod.Count);
	return Missile;
}

void UMissilePodComponent::Refill()
{
	const bool bChanged = Pod.Count != Pod.Capacity;
	Pod.Count = Pod.Capacity;
	Pod.ReloadTimer = 0.f;
	if (bChanged) OnMissileCountChanged.Broadcast(Pod.Count);
}
