#include "Weapons/ETMMissile.h"
#include "Settings/PlayOptions.h"
#include "Weapons/MissileModel.h"
#include "Weapons/CannonComponent.h"
#include "Enemies/Base/EnemyBase.h"
#include "Enemies/Base/EnemyDeathBurst.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

AETMMissile::AETMMissile()
{
	PrimaryActorTick.bCanEverTick = true;
	SetCanBeDamaged(false);

	// Hard references so the shapes, material and sound are cooked.
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Emissive(TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	static ConstructorHelpers::FObjectFinderOptional<USoundBase> Blast(TEXT("/Game/ETM/Audio/SFX/SFX_Blast.SFX_Blast"));
	PuffMesh = Sphere.Get();
	BlastSound = Blast.Get();
	GlowBase = Emissive.Get();

	// The root carries the flight rotation; the body under it lies the cylinder (axis Z) along +X.
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Body->SetStaticMesh(Cylinder.Get());
	Body->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	Body->SetRelativeScale3D(FVector(0.12f, 0.12f, 0.45f)); // 12 cm wide, 45 cm long
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision); // flight uses sweeps, not physics
	Body->SetCastShadow(false);
}

void AETMMissile::BeginPlay()
{
	Super::BeginPlay();
	if (GlowBase)
	{
		GlowMaterial = UMaterialInstanceDynamic::Create(GlowBase, this);
		GlowMaterial->SetVectorParameterValue(TEXT("Color"), GlowColor * 6.f); // over 1 so it reads as light
		Body->SetMaterial(0, GlowMaterial);
	}
	// The trail is a small pool of puffs, built once and reused in a ring.
	for (int32 i = 0; i < TrailPuffs; ++i)
	{
		UStaticMeshComponent* Puff = NewObject<UStaticMeshComponent>(this);
		Puff->SetStaticMesh(PuffMesh);
		if (GlowMaterial) Puff->SetMaterial(0, GlowMaterial);
		Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Puff->SetCastShadow(false);
		Puff->SetupAttachment(RootComponent);
		Puff->SetUsingAbsoluteLocation(true);
		Puff->SetUsingAbsoluteRotation(true);
		Puff->SetUsingAbsoluteScale(true);
		Puff->SetVisibility(false);
		Puff->RegisterComponent();
		Puffs.Add({ Puff, -1.f });
	}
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
	AdvanceTrail(DeltaSeconds);
}

void AETMMissile::AdvanceFlight(float DeltaSeconds)
{
	if (!bLaunched || bDetonated || DeltaSeconds <= 0.f) return;
	UWorld* World = GetWorld();
	if (!World) return;

	// Home on a live target's aim point (a boss's open target); once it dies the missile keeps flying straight.
	if (AEnemyBase* Locked = Target.Get())
	{
		if (Locked->IsThreat())
		{
			const FVector Aim = Locked->GetAimPoint() - GetActorLocation();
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

	// The blast: an orange fireball the size of the burst cap and a white-hot core inside it, larger than any
	// enemy death burst (P-35), and a low boom. The trail stays to fade out, then the missile removes itself.
	AEnemyDeathBurst::SpawnBurst(GetWorld(), Location, 2.f * SplashRadiusCm, FLinearColor(1.f, 0.45f, 0.1f));
	AEnemyDeathBurst::SpawnBurst(GetWorld(), Location, SplashRadiusCm, FLinearColor(1.f, 0.9f, 0.7f));
	UETMPlayOptions::PlaySoundAt(this, BlastSound, Location, 0.45f, 1.f); // five can land together
	OnDetonated.Broadcast(this, Location);
	Body->SetVisibility(false);
	SetLifeSpan(TrailLifeSeconds + 0.05f);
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

void AETMMissile::DropPuff()
{
	if (Puffs.Num() == 0) return;
	FPuff& Puff = Puffs[NextPuff];
	NextPuff = (NextPuff + 1) % Puffs.Num();
	Puff.Age = 0.f;
	// Just behind the tail, so the trail starts at the missile rather than in front of it.
	Puff.Mesh->SetWorldLocation(GetActorLocation() - Direction * 25.f);
	Puff.Mesh->SetWorldScale3D(FVector(TrailPuffCm / 100.f));
	Puff.Mesh->SetVisibility(true);
}

void AETMMissile::AdvanceTrail(float DeltaSeconds)
{
	if (bLaunched && !bDetonated)
	{
		SincePuff += DeltaSeconds;
		if (SincePuff >= TrailSpacingSeconds)
		{
			SincePuff = 0.f;
			DropPuff();
		}
	}
	// Each puff shrinks to nothing over its life: a tapering streak behind the missile.
	for (FPuff& Puff : Puffs)
	{
		if (Puff.Age < 0.f) continue;
		Puff.Age += DeltaSeconds;
		const float Left = 1.f - Puff.Age / FMath::Max(0.01f, TrailLifeSeconds);
		if (Left <= 0.f)
		{
			Puff.Age = -1.f;
			Puff.Mesh->SetVisibility(false);
			continue;
		}
		Puff.Mesh->SetWorldScale3D(FVector(TrailPuffCm / 100.f * Left));
	}
}

int32 AETMMissile::GetVisibleTrailCount() const
{
	int32 Count = 0;
	for (const FPuff& Puff : Puffs) Count += Puff.Age >= 0.f ? 1 : 0;
	return Count;
}

bool AETMMissile::IsBodyVisible() const { return Body && Body->IsVisible(); }
