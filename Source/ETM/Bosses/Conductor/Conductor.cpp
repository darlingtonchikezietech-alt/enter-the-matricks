#include "Bosses/Conductor/Conductor.h"
#include "Settings/PlayOptions.h"
#include "Bosses/Conductor/ConductorEffectsComponent.h"
#include "Encounters/EncounterDirector.h"
#include "Enemies/Archetypes/EnemyPlaceholderMesh.h"
#include "Weapons/CannonComponent.h"
#include "ETM.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"

const FName AConductor::NodeAPart(TEXT("NodeA"));
const FName AConductor::NodeBPart(TEXT("NodeB"));
const FName AConductor::EmitterPart(TEXT("Emitter"));

namespace
{
	/** The three node pairs: level, slanted, and slanted the other way and wide. Always one for each hand. */
	const FVector PairPlaces[AConductor::PairCount][2] = {
		{ FVector(80.f, -380.f, 0.f), FVector(80.f, 380.f, 0.f) },
		{ FVector(80.f, -330.f, 260.f), FVector(80.f, 420.f, -190.f) },
		{ FVector(80.f, -520.f, -160.f), FVector(80.f, 520.f, 180.f) },
	};
	/** Limbs tucked against the body: asleep, and once the pairs are spent. */
	const FVector Folded[2] = { FVector(-40.f, -260.f, -150.f), FVector(-40.f, 260.f, -150.f) };
	constexpr float LimbThicknessCm = 45.f;
	constexpr float ShoulderCm = 190.f;
}

AConductor::AConductor()
{
	BossPhaseName = TEXT("Conductor");
	EntranceHeight = 650.f;     // hangs over the centre entrance; enemies pass below
	SpawnDuration = 3.f;        // comes out of the shaft and unfolds; no attacks meanwhile
	StaggerDuration = 1.f;      // a broken sweep
	DeathDuration = 4.f;

	// P-02: nodes, emitter and core are designated weak points. Breaking the emitter interrupts the sweep.
	Parts = {
		MakeBossPart(NodeAPart, 240.f, false),
		MakeBossPart(NodeBPart, 240.f, false),
		MakeBossPart(EmitterPart, 160.f, true),
		MakeBossPart(CorePart, 8000.f, false), // P-34
	};

	using namespace ETMPlaceholder;
	Hull = MakePart(this, SceneRoot, TEXT("Hull"), EShape::Cube, FVector(300.f, 420.f, 260.f), FVector::ZeroVector, FRotator::ZeroRotator, true);
	Hull->ComponentTags.Add(ETMTags::Immune);
	MakePart(this, SceneRoot, TEXT("Tether"), EShape::Cylinder, FVector(40.f, 40.f, 1200.f), FVector(0.f, 0.f, 730.f), FRotator::ZeroRotator, false);

	const auto MakeTarget = [this](const TCHAR* Name, FName Tag, EShape Shape, const FVector& Size, const FVector& Location)
	{
		UStaticMeshComponent* Mesh = MakePart(this, SceneRoot, Name, Shape, Size, Location, FRotator::ZeroRotator, true);
		Mesh->ComponentTags.Add(Tag);
		Mesh->ComponentTags.Add(ETMTags::WeakPoint);
		return Mesh;
	};
	NodeA = MakeTarget(TEXT("NodeA"), NodeAPart, EShape::Sphere, FVector(90.f), Folded[0]);
	NodeB = MakeTarget(TEXT("NodeB"), NodeBPart, EShape::Sphere, FVector(90.f), Folded[1]);
	Core = MakeTarget(TEXT("Core"), CorePart, EShape::Sphere, FVector(150.f), FVector(155.f, 0.f, 20.f));
	Emitter = MakeTarget(TEXT("Emitter"), EmitterPart, EShape::Cone, FVector(110.f, 110.f, 90.f), FVector(100.f, 0.f, -175.f));

	const auto MakeShutter = [this](const TCHAR* Name, const FVector& Size, const FVector& Location)
	{
		return MakePart(this, SceneRoot, Name, EShape::Cube, Size, Location, FRotator::ZeroRotator, false);
	};
	NodeAShutter = MakeShutter(TEXT("NodeAShutter"), FVector(110.f), Folded[0]);
	NodeBShutter = MakeShutter(TEXT("NodeBShutter"), FVector(110.f), Folded[1]);
	CoreShutter = MakeShutter(TEXT("CoreShutter"), FVector(20.f, 180.f, 180.f), FVector(235.f, 0.f, 20.f));
	EmitterShutter = MakeShutter(TEXT("EmitterShutter"), FVector(130.f, 130.f, 100.f), FVector(100.f, 0.f, -175.f));
	LimbA = MakePart(this, SceneRoot, TEXT("LimbA"), EShape::Cube, FVector(LimbThicknessCm), Folded[0], FRotator::ZeroRotator, false);
	LimbB = MakePart(this, SceneRoot, TEXT("LimbB"), EShape::Cube, FVector(LimbThicknessCm), Folded[1], FRotator::ZeroRotator, false);
	PlaceLimb(LimbA, NodeA, NodeAShutter, Folded[0]);
	PlaceLimb(LimbB, NodeB, NodeBShutter, Folded[1]);

	Effects = CreateDefaultSubobject<UConductorEffectsComponent>(TEXT("Effects"));
	Effects->SetupAttachment(SceneRoot);
}

FVector AConductor::GetNodeLocation(int32 Pair, bool bNodeA)
{
	return PairPlaces[FMath::Clamp(Pair, 0, PairCount - 1)][bNodeA ? 0 : 1];
}

TConstArrayView<FName> AConductor::GetTargetNames() const
{
	static const FName Names[] = { CorePart, EmitterPart, NodeAPart, NodeBPart };
	return Names;
}

UStaticMeshComponent* AConductor::GetTargetMesh(FName TargetName) const
{
	if (TargetName == NodeAPart) return NodeA;
	if (TargetName == NodeBPart) return NodeB;
	if (TargetName == EmitterPart) return Emitter;
	if (TargetName == CorePart) return Core;
	return nullptr;
}

UStaticMeshComponent* AConductor::GetTargetShutter(FName TargetName) const
{
	if (TargetName == NodeAPart) return NodeAShutter;
	if (TargetName == NodeBPart) return NodeBShutter;
	if (TargetName == EmitterPart) return EmitterShutter;
	if (TargetName == CorePart) return CoreShutter;
	return nullptr;
}

// ---------------------------------------------------------------------------------------------
// States and phases
// ---------------------------------------------------------------------------------------------

void AConductor::SetBossPhase(EConductorPhase NewPhase)
{
	if (NewPhase == BossPhase) return;
	BossPhase = NewPhase;
	UE_LOG(LogETM, Display, TEXT("Conductor phase %d"), static_cast<int32>(NewPhase));
	OnBossPhaseChanged.Broadcast(NewPhase);
}

void AConductor::HideSilhouette() const
{
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (!It->ActorHasTag(SilhouetteTag)) continue;
		It->SetActorHiddenInGame(true);
		It->SetActorEnableCollision(false);
	}
}

void AConductor::HandleStateChanged(EEnemyState NewState, EEnemyState OldState)
{
	switch (NewState)
	{
	case EEnemyState::Spawning:
		Effects->Reset();
		CloseEverything();
		BossPhase = EConductorPhase::Dormant;
		bSweeping = false;
		CoreOpenRemaining = PairRemaining = 0.f;
		PairsBroken = PairsLost = CoreExposureCount = 0;
		NodeTimer = 1.f;
		SweepTimer = FirstSweepDelay;
		FightTransform = GetActorTransform();
		SetActorLocation(FightTransform.TransformPosition(ArrivalOffset));
		HideSilhouette();
		SwingTo(Folded[0], Folded[1], 0.f);
		break;

	case EEnemyState::Approaching:
		if (BossPhase == EConductorPhase::Dormant)
		{
			SetActorLocation(FightTransform.GetLocation());
			SetBossPhase(EConductorPhase::Synchronize);
			SwingTo(GetNodeLocation(0, true), GetNodeLocation(0, false), NodeTimer);
		}
		break;

	case EEnemyState::Staggered:
		if (bSweeping) EndSweep(/*bInterrupted*/ true);
		break;

	case EEnemyState::Dying:
		CloseEverything();
		bSweeping = false;
		SetBossPhase(EConductorPhase::Destroyed);
		Effects->BeginDeath();
		if (Director)
		{
			// The machines it directed fall with it, so nothing can lose the level after its death.
			for (AEnemyBase* Enemy : Director->GetLiveEnemies()) Enemy->Kill();
			Director->CompletePhase();
		}
		break;

	case EEnemyState::Inactive:
		Effects->Reset();
		CloseEverything();
		bSweeping = false;
		BossPhase = EConductorPhase::Dormant;
		break;

	default:
		break;
	}
}

void AConductor::HandlePartBroken(const FEnemyPart& Part)
{
	SetExposed(Part.PartName, false);
	if (Part.PartName == CorePart)
	{
		Kill();
		return;
	}
	if (Part.PartName != NodeAPart && Part.PartName != NodeBPart) return; // the emitter: the stagger that follows ends the sweep

	const FName Other = Part.PartName == NodeAPart ? NodeBPart : NodeAPart;
	if (!IsPartBroken(Other))
	{
		PairRemaining = GetPairWindow();
		SetExposed(Other, true, PairRemaining); // already open: now with a time limit to show
		return;
	}
	++PairsBroken;
	PairRemaining = 0.f;
	NodeTimer = NextPairSeconds;
	if (BossPhase == EConductorPhase::Synchronize) SetBossPhase(EConductorPhase::Command);
	OpenCore();
}

// ---------------------------------------------------------------------------------------------
// The fight
// ---------------------------------------------------------------------------------------------

void AConductor::OpenCore()
{
	CoreOpenRemaining = CoreWindow * UETMPlayOptions::RecoveryScale(this);
	++CoreExposureCount;
	SetExposed(CorePart, true, CoreOpenRemaining);
}

void AConductor::UpdateNodes(float DeltaSeconds)
{
	if (PairRemaining > 0.f)
	{
		PairRemaining -= DeltaSeconds;
		if (PairRemaining > 0.f) return;
		// Too late: both close, and come back whole (P-07).
		PairRemaining = 0.f;
		++PairsLost;
		SetExposed(NodeAPart, false);
		SetExposed(NodeBPart, false);
		NodeTimer = PairReopenSeconds;
		return;
	}
	if (PairsBroken >= PairCount || IsTargetExposed(NodeAPart)) return;
	NodeTimer -= DeltaSeconds;
	if (NodeTimer > 0.f) return;
	ResetPart(NodeAPart);
	ResetPart(NodeBPart);
	SetExposed(NodeAPart, true);
	SetExposed(NodeBPart, true);
}

void AConductor::UpdateSweep(float DeltaSeconds)
{
	if (BossPhase != EConductorPhase::Command && BossPhase != EConductorPhase::Sever) return;
	SweepTimer -= DeltaSeconds;
	if (SweepTimer > 0.f || bSweeping || GetState() != EEnemyState::Approaching) return;
	AActor* Rig = ResolveTarget();
	if (!Rig || !BeginAttack(Rig, SweepDamage, SweepWarningSeconds)) return;
	bSweeping = true;
	SweepTimer = SweepInterval;
	if (PairsBroken >= PairCount)
	{
		ResetPart(EmitterPart);
		SetExposed(EmitterPart, true, SweepWarningSeconds * UETMPlayOptions::WarningScale(this)); // P-06
	}
}

void AConductor::ResolveAttack(AActor* AttackTarget, float Damage)
{
	Effects->HandleImpact();
	Super::ResolveAttack(AttackTarget, Damage);
	EndSweep(/*bInterrupted*/ false);
}

void AConductor::EndSweep(bool bInterrupted)
{
	bSweeping = false;
	SetExposed(EmitterPart, false);
	if (!bInterrupted) return;
	Effects->HandleInterrupted();
	OpenCore();
}

void AConductor::UpdateBehavior(float DeltaSeconds)
{
	const EEnemyState Now = GetState();
	if (Now == EEnemyState::Inactive || Now == EEnemyState::Dying) return;
	UpdateLimbs(DeltaSeconds);
	if (Now == EEnemyState::Spawning)
	{
		const float Progress = FMath::Clamp(GetTimeInState() / FMath::Max(0.01f, SpawnDuration), 0.f, 1.f);
		SetActorLocation(FightTransform.TransformPosition(ArrivalOffset * (1.f - FMath::SmoothStep(0.f, 1.f, Progress))));
		return;
	}

	if (CoreOpenRemaining > 0.f)
	{
		CoreOpenRemaining -= DeltaSeconds;
		if (CoreOpenRemaining <= 0.f)
		{
			CoreOpenRemaining = 0.f;
			SetExposed(CorePart, false);
			SetBossPhase(EConductorPhase::Sever);
			if (PairsBroken < PairCount) SwingTo(GetNodeLocation(PairsBroken, true), GetNodeLocation(PairsBroken, false), NodeTimer);
			else SwingTo(Folded[0], Folded[1], NextPairSeconds);
		}
	}
	else
	{
		UpdateNodes(DeltaSeconds);
	}
	UpdateSweep(DeltaSeconds);
}

void AConductor::AdvanceEffects(float DeltaSeconds)
{
	Effects->Advance(DeltaSeconds);
}

// ---------------------------------------------------------------------------------------------
// Limbs
// ---------------------------------------------------------------------------------------------

void AConductor::SwingTo(const FVector& A, const FVector& B, float Seconds)
{
	SwingFrom[0] = NodeA->GetRelativeLocation();
	SwingFrom[1] = NodeB->GetRelativeLocation();
	SwingEnd[0] = A;
	SwingEnd[1] = B;
	SwingAge = 0.f;
	SwingSeconds = Seconds;
	UpdateLimbs(0.f);
}

void AConductor::UpdateLimbs(float DeltaSeconds)
{
	if (SwingAge > SwingSeconds) return; // at rest
	SwingAge += DeltaSeconds;
	const float Progress = SwingSeconds > 0.f ? FMath::SmoothStep(0.f, 1.f, SwingAge / SwingSeconds) : 1.f;
	PlaceLimb(LimbA, NodeA, NodeAShutter, FMath::Lerp(SwingFrom[0], SwingEnd[0], Progress));
	PlaceLimb(LimbB, NodeB, NodeBShutter, FMath::Lerp(SwingFrom[1], SwingEnd[1], Progress));
}

void AConductor::PlaceLimb(UStaticMeshComponent* Limb, UStaticMeshComponent* Node, UStaticMeshComponent* Shutter, const FVector& At) const
{
	const FVector Shoulder(0.f, At.Y < 0.f ? -ShoulderCm : ShoulderCm, 0.f);
	const FVector Along = At - Shoulder;
	Node->SetRelativeLocation(At);
	Shutter->SetRelativeLocation(At);
	Limb->SetRelativeLocationAndRotation(Shoulder + Along * 0.5f, Along.Rotation());
	Limb->SetRelativeScale3D(FVector(Along.Size(), LimbThicknessCm, LimbThicknessCm) / 100.f);
}
