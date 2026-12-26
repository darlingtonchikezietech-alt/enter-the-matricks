#include "Weapons/ETMMissile.h"
#include "Weapons/MissileModel.h"
#include "Weapons/CannonComponent.h"
#include "Enemies/Base/EnemyBase.h"
#include "Enemies/Base/EnemyDeathBurst.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

AETMMissile::AETMMissile()
{
	PrimaryActorTick.bCanEverTick = true;
	SetCanBeDamaged(false);

	// A slim body pointing along +X. Hard reference so the shape is cooked.
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetStaticMesh(Cylinder.Get());
	Body->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f)); // the cylinder's axis is Z
	Body->SetRelativeScale3D(FVector(0.12f, 0.12f, 0.45f)); // 12 cm wide, 45 cm long
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision); // flight uses sweeps, not physics
	Body->SetCastShadow(false);
	RootComponent = Body;
}

void AETMMissile::Launch(const FVector& InDirection, AEnemyBase* InTarget)
{
	Direction = InDirection.GetSafeNormal();
	if (Direction.IsNearlyZero()) Direction = GetActorForwardVector();
	Target = InTarget;
	Travelled = 0.f;
	bLaunched = true;
	SetActorRotation(Direction.Rotation());
}

void AETMMissile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AdvanceFlight(DeltaSeconds);
}

void AETMMissile::AdvanceFlight(float DeltaSeconds)
{
	if (!bLaunched || bDetonated || DeltaSeconds <= 0.f) return;
	UWorld* World = GetWorld();
	if (!World) return;

	// Home on the middle of a live target; once it dies the missile keeps flying straight.
	if (AEnemyBase* Locked = Target.Get())
	{
		if (Locked->IsThreat())
		{
			const FVector Aim = Locked->GetComponentsBoundingBox(false).GetCenter() - GetActorLocation();
			if (!Aim.IsNearlyZero()) Direction = ETMMissile::SteerToward(Direction, Aim.GetSafeNormal(), MaxTurnDegPerSec, DeltaSeconds);
		}
		else
		{
			Target.Reset();
		}
	}

	// Never fly past the range limit; detonate in the air at 60 m.
	const float Step = FMath::Min(SpeedCmPerSec * DeltaSeconds, MaxRangeCm - Travelled);
	const FVector From = GetActorLocation();
	const FVector To = From + Direction * Step;

	// The launching rig never stops its own missile (it leaves from inside the frame's reach).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ETMMissileFlight), false, this);
	if (AActor* Launcher = GetOwner()) Params.AddIgnoredActor(Launcher);
	FHitResult Hit;
	if (World->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(CollisionRadiusCm), Params))
	{
		SetActorLocation(Hit.Location);
		Travelled += (Hit.Location - From).Size();
		Detonate(Hit.ImpactPoint, &Hit);
		return;
	}

	SetActorLocationAndRotation(To, Direction.Rotation());
	Travelled += Step;
	if (Travelled >= MaxRangeCm - KINDA_SMALL_NUMBER) Detonate(To, nullptr);
}

void AETMMissile::Detonate(const FVector& Location, const FHitResult* Hit)
{
	if (bDetonated) return;
	bDetonated = true;

	AActor* Launcher = GetOwner();
	AController* InstigatorController = Launcher ? Launcher->GetInstigatorController() : nullptr;

	// Direct hit: only enemies take damage. Weak point, armour and immunity resolve as for a cannon shot.
	AActor* Struck = Hit ? Hit->GetActor() : nullptr;
	if (AEnemyBase* Enemy = Cast<AEnemyBase>(Struck))
	{
		FCannonTuning Rules;
		Rules.WeakPointMultiplier = WeakPointMultiplier;
		Rules.ArmorMultiplier = ArmorMultiplier;
		const float Multiplier = UCannonComponent::ResolveMultiplier(Hit->GetComponent(), Rules);
		if (Multiplier > 0.f)
		{
			UGameplayStatics::ApplyPointDamage(Enemy, DirectDamage * Multiplier, Direction, *Hit, InstigatorController, Launcher ? Launcher : this, nullptr);
		}
		DirectHitActor = Enemy;
	}
	ApplySplash(Location, DirectHitActor.Get());

	// Placeholder blast, larger than an enemy's death burst (P-35). T-0064 replaces it.
	AEnemyDeathBurst::SpawnBurst(GetWorld(), Location, 2.f * SplashRadiusCm, FLinearColor(1.f, 0.55f, 0.15f));
	OnDetonated.Broadcast(this, Location);
	SetActorHiddenInGame(true);
	SetLifeSpan(0.1f);
}

void AETMMissile::ApplySplash(const FVector& Location, const AActor* Skip)
{
	UWorld* World = GetWorld();
	if (!World || SplashDamage <= 0.f || SplashRadiusCm <= 0.f) return;

	// Gather every enemy part in reach; each enemy takes one splash hit, on its part nearest the blast.
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ETMMissileSplash), false, this);
	World->OverlapMultiByChannel(Overlaps, Location, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(SplashRadiusCm), Params);

	TMap<AEnemyBase*, TPair<UPrimitiveComponent*, float>> Nearest;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AEnemyBase* Enemy = Cast<AEnemyBase>(Overlap.GetActor());
		UPrimitiveComponent* Part = Overlap.GetComponent();
		if (!Enemy || Enemy == Skip || !Part || !Enemy->IsThreat()) continue;
		FVector Closest;
		float Distance = Part->GetClosestPointOnCollision(Location, Closest);
		if (Distance < 0.f) Distance = FVector::Dist(Location, Part->Bounds.Origin); // no physics body: use its centre
		TPair<UPrimitiveComponent*, float>* Best = Nearest.Find(Enemy);
		if (!Best || Distance < Best->Value) Nearest.Add(Enemy, TPair<UPrimitiveComponent*, float>(Part, Distance));
	}

	AActor* Launcher = GetOwner();
	AController* InstigatorController = Launcher ? Launcher->GetInstigatorController() : nullptr;
	FCannonTuning Rules;
	Rules.WeakPointMultiplier = 1.f; // weak points count on direct hits only
	Rules.ArmorMultiplier = ArmorMultiplier;
	for (const TPair<AEnemyBase*, TPair<UPrimitiveComponent*, float>>& Entry : Nearest)
	{
		UPrimitiveComponent* Part = Entry.Value.Key;
		const float Amount = ETMMissile::SplashDamage(SplashDamage, SplashRadiusCm, Entry.Value.Value) * UCannonComponent::ResolveMultiplier(Part, Rules);
		if (Amount <= 0.f) continue;
		FHitResult PartHit(Entry.Key, Part, Part->Bounds.Origin, (Part->Bounds.Origin - Location).GetSafeNormal());
		UGameplayStatics::ApplyPointDamage(Entry.Key, Amount, (Part->Bounds.Origin - Location).GetSafeNormal(), PartHit, InstigatorController, Launcher ? Launcher : this, nullptr);
	}
}
