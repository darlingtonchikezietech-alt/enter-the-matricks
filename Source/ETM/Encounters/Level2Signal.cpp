#include "Encounters/Level2Signal.h"
#include "Bosses/Conductor/Conductor.h"
#include "Components/StaticMeshComponent.h"
#include "Encounters/EncounterDirector.h"
#include "Encounters/ScheduleBuilder.h"
#include "Enemies/Archetypes/Bulwark.h"
#include "Enemies/Archetypes/CradleBomber.h"
#include "Enemies/Archetypes/LanceWalker.h"
#include "Enemies/Archetypes/NeedleDrone.h"
#include "Enemies/Archetypes/Shardling.h"
#include "Enemies/Archetypes/Siphon.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "ETM.h"
#include "Materials/MaterialInterface.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "UI/HUDPresenterComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace ETMLevel2
{
	const FName ExitPhase(TEXT("Signal: exit"));
	const FName CounterTag(TEXT("ETM.CarriageCounter"));
	const FName TunnelTag(TEXT("ETM.TrainTunnel"));
	const FName JunctionGlowTag(TEXT("ETM.JunctionGlow"));

	FName CarriageTag(int32 Carriage)
	{
		return FName(*FString::Printf(TEXT("ETM.TrainCarriage.%d"), Carriage));
	}

	TArray<FEncounterPhase> MakeSchedule()
	{
		// Entrances: left trench, centre under the relay shaft, right above the balcony. Bombers and drones use the
		// balcony and the space above the trench, as the owner asked for Level 1's drones (T-0056).
		using namespace ETMSchedule;
		using S = AShardling; using D = ANeedleDrone; using B = ABulwark; using L = ALanceWalker; using P = ASiphon; using C = ACradleBomber;

		// 00:00 Arrival, then cables pierce the trench: drains to be cut before they add up.
		FEncounterPhase Trench = Row(TEXT("Signal: trench"), 120.f, 7, TEXT(""), {
			Group<S>(2, Left, 1.f), Group<P>(1, Left, 4.f), Group<P>(1, Centre, 7.f), Group<S>(2, Left, 11.f),
			Group<P>(2, Left, 15.f), Group<S>(2, Centre, 20.f), Group<P>(1, Centre, 24.f), Group<P>(1, Left, 28.f), Group<S>(2, Left, 31.f) });
		Checkpoint(Trench, TEXT("Start"));

		// 02:00 Bombers above shield carriers: one cannon for the pods, the other for the side nodes. They come in
		// pairs, one from each side: the owner asked for more of them after the 29 Dec 2026 headset test.
		FEncounterPhase Balcony = Row(TEXT("Signal: balcony"), 90.f, 7, TEXT(""), {
			Group<C>(1, Right, 1.f), Group<C>(1, Left, 2.f), Group<B>(1, Centre, 4.f), Group<D>(2, Right, 9.f),
			Group<C>(1, Right, 14.f), Group<C>(1, Left, 15.f), Group<B>(1, Centre, 19.f), Group<C>(1, Left, 24.f),
			Group<C>(1, Right, 25.f), Group<D>(2, Left, 29.f), Group<C>(1, Right, 34.f), Group<C>(1, Left, 35.f) });

		// 03:30 Midpoint: repair, checkpoint, artillery with drains. Two carriages are out by now, as Mara says.
		FEncounterPhase Shaft = Row(TEXT("Signal: relay shaft"), 90.f, 8, TEXT("M_L2_Wave2"), {
			Group<L>(1, Centre, 1.f), Group<S>(2, Left, 4.f), Group<P>(1, Left, 8.f), Group<L>(1, Left, 13.f),
			Group<S>(2, Centre, 17.f), Group<L>(1, Centre, 22.f), Group<P>(1, Centre, 25.f), Group<S>(2, Left, 28.f),
			Group<C>(1, Right, 32.f), Group<C>(1, Left, 33.f) });
		Checkpoint(Shaft, TEXT("Midpoint"));
		Shaft.RigRepairOnStart = 60.f; // P-05

		// 05:00 The Conductor: four drones while the player learns the node pairs (the storyboard's last), then up to
		// 12 reinforcements for the junction, at most 4 at a time. They stop when it falls.
		FEncounterPhase Fight = Row(GetDefault<AConductor>()->BossPhaseName, 270.f, 4, TEXT("M_L2_Boss"), {
			Group<D>(2, Right, 8.f), Group<D>(2, Left, 20.f), Group<S>(2, Left, 32.f), Group<P>(1, Centre, 44.f),
			Group<S>(2, Centre, 56.f), Group<P>(1, Left, 68.f), Group<S>(2, Left, 80.f), Group<P>(1, Centre, 94.f),
			Group<S>(2, Centre, 108.f), Group<P>(1, Left, 122.f) });
		MakeBossRow(Fight);
		Fight.RigFloorOnStart = 0.6f; // a retry starts with a full rig, so a first try must not start nearly dead (P-38)

		// 09:30 Nothing left to fight: the last carriage clears the tunnel.
		FEncounterPhase Exit = Row(ExitPhase, 30.f, 0, TEXT(""), {});
		Exit.bNoMinimumTime = false; // the one deliberate pause

		return { Trench, Balcony, Shaft, Fight, Exit };
	}

	float TrainProgress(const TArray<FEncounterPhase>& Phases, int32 PhaseIndex, float PhaseFraction)
	{
		if (!Phases.IsValidIndex(PhaseIndex)) return 0.f;
		const float Fraction = FMath::Clamp(PhaseFraction, 0.f, 1.f);
		if (Phases[PhaseIndex].Name == ExitPhase) return 0.9f + 0.1f * Fraction;
		if (Phases[PhaseIndex].bBossPhase) return 0.75f + 0.15f * Fraction;
		const int32 Waves = FMath::Max(1, Phases.IndexOfByPredicate([](const FEncounterPhase& P) { return P.bBossPhase; }));
		return 0.75f * FMath::Min(1.f, (PhaseIndex + Fraction) / Waves);
	}

	float CarriageTravel(int32 Carriage, float Progress)
	{
		return FMath::Clamp(Progress * CarriageCount - Carriage, 0.f, 1.f);
	}

	FVector BomberHover(int32 Index)
	{
		// Over the centre lane, where the shield carriers walk, spread so that no two hang together. Each pair crosses
		// to its own side.
		static const FVector Places[HoverCount] = {
			FVector(1250.f, 400.f, 430.f), FVector(1250.f, -400.f, 430.f), FVector(1350.f, 140.f, 520.f), FVector(1350.f, -140.f, 520.f),
			FVector(1600.f, -560.f, 560.f), FVector(1600.f, 560.f, 560.f), FVector(1050.f, 130.f, 330.f), FVector(1050.f, -130.f, 330.f) };
		return Places[FMath::Abs(Index) % HoverCount];
	}
}

ALevel2Signal::ALevel2Signal()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// Hard references, so all of it is cooked into the build.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Green(TEXT("/Game/ETM/Environments/Greybox/MI_Greybox_GlowEvac.MI_Greybox_GlowEvac"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Dark(TEXT("/Game/ETM/Environments/Greybox/MI_Greybox_Trim.MI_Greybox_Trim"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Cyan(TEXT("/Game/ETM/Environments/Greybox/MI_Greybox_GlowObjective.MI_Greybox_GlowObjective"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Red(TEXT("/Game/ETM/Environments/Greybox/MI_Greybox_GlowEnemy.MI_Greybox_GlowEnemy"));
	LitMaterial = Green.Object;
	DarkMaterial = Dark.Object;
	CalmMaterial = Cyan.Object;
	AlarmMaterial = Red.Object;
}

void ALevel2Signal::Setup(AEncounterDirector* InDirector, AXRSeatedRigPawn* InRig, ABossBase* InBoss)
{
	Director = InDirector;
	Rig = InRig;
	Boss = InBoss;
	if (Director) Director->OnEnemySpawned.AddUniqueDynamic(this, &ALevel2Signal::HandleEnemySpawned);

	Lamps.Reset();
	JunctionGlows.Reset();
	Train.Reset();
	const AStaticMeshActor* Tunnel = nullptr;
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(ETMLevel2::CounterTag)) Lamps.Add(*It);
		if (It->ActorHasTag(ETMLevel2::JunctionGlowTag)) JunctionGlows.Add(*It);
		if (It->ActorHasTag(ETMLevel2::TunnelTag)) Tunnel = *It;
		for (int32 Carriage = 0; Carriage < ETMLevel2::CarriageCount; ++Carriage)
		{
			if (It->ActorHasTag(ETMLevel2::CarriageTag(Carriage))) Train.Add({ *It, It->GetActorLocation(), 0.f, Carriage });
		}
	}
	// They fill towards the tunnel.
	Lamps.Sort([](const AStaticMeshActor& A, const AStaticMeshActor& B) { return A.GetActorLocation().X < B.GetActorLocation().X; });
	if (!Tunnel) Train.Reset(); // no way out: an arena without a train
	for (FMovingPart& Part : Train)
	{
		// The track runs along X. Far enough for the whole length to be through the wall.
		Part.Distance = Tunnel->GetActorLocation().X + Part.Actor->GetComponentsBoundingBox(true).GetExtent().X + 100.f - Part.Start.X;
	}
	UpdateTrain(0.f);
}

void ALevel2Signal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateTrain(DeltaSeconds);
	UpdateJunction();
}

void ALevel2Signal::HandleEnemySpawned(AEnemyBase* Enemy, int32 PhaseIndex, int32 GroupIndex)
{
	ACradleBomber* Bomber = Cast<ACradleBomber>(Enemy);
	if (!Bomber || !Rig || !Director) return;
	// The left entrance is at floor level: they arrive above it.
	FVector At = Bomber->GetActorLocation();
	At.Z = FMath::Max(At.Z, Rig->GetActorLocation().Z + 350.f);
	Bomber->SetActorLocation(At);
	// By their order in the phase, so a retry repeats it: the rig and the junction in turn.
	int32 Order = 0;
	for (int32 G = 0; G < GroupIndex; ++G) if (Director->Phases[PhaseIndex].Groups[G].EnemyClass == Enemy->GetClass()) ++Order;
	const UMissionStateSubsystem* Mission = GetWorld()->GetSubsystem<UMissionStateSubsystem>();
	AActor* Junction = Mission ? Mission->GetObjective() : nullptr;
	Bomber->SetTarget(Order % 2 == 1 && Junction ? Junction : Rig.Get());
	Bomber->SetHoverLocation(Rig->GetActorTransform().TransformPosition(ETMLevel2::BomberHover(Order)));
}

int32 ALevel2Signal::GetCarriagesClear() const
{
	return FMath::FloorToInt32(Shown * ETMLevel2::CarriageCount + 0.01f);
}

float ALevel2Signal::GetPhaseFraction()
{
	const FEncounterPhase& Phase = Director->Phases[Director->GetPhaseIndex()];
	if (Phase.Name == ETMLevel2::ExitPhase)
	{
		return Director->GetPhaseElapsed() / FMath::Max(0.01f, Phase.SlotSeconds * Director->EarlyTransitionFraction);
	}
	if (Phase.bBossPhase)
	{
		if (!Boss) return 0.f;
		const float Core = Boss->GetPartHealth(ABossBase::CorePart);
		FullCore = FMath::Max(FullCore, Core);
		return FullCore > 0.f ? 1.f - Core / FullCore : 0.f;
	}
	int32 Total = 0, Spawned = 0;
	for (int32 G = 0; G < Phase.Groups.Num(); ++G)
	{
		Total += Phase.Groups[G].Count;
		Spawned += Director->GetSpawnedCount(G);
	}
	return Total > 0 ? static_cast<float>(Spawned - Director->GetLiveCount()) / Total : 0.f;
}

void ALevel2Signal::UpdateTrain(float DeltaSeconds)
{
	float Progress = 0.f;
	if (Director && Director->GetState() == EEncounterState::Complete) Progress = 1.f;
	else if (Director && Director->Phases.IsValidIndex(Director->GetPhaseIndex()))
	{
		Progress = ETMLevel2::TrainProgress(Director->Phases, Director->GetPhaseIndex(), GetPhaseFraction());
	}
	// Out smoothly; a retry puts the train back at once.
	Shown = Progress < Shown ? Progress : FMath::Min(Progress, Shown + ProgressPerSecond * DeltaSeconds);

	for (const FMovingPart& Part : Train)
	{
		AStaticMeshActor* Actor = Part.Actor.Get();
		if (!Actor) continue;
		const float Travel = ETMLevel2::CarriageTravel(Part.Carriage, Shown);
		Actor->SetActorLocation(Part.Start + FVector(Part.Distance * Travel, 0.f, 0.f));
		Actor->SetActorHiddenInGame(Travel > 0.999f);
	}

	const int32 Clear = GetCarriagesClear();
	if (Clear != ShownClear)
	{
		ShownClear = Clear;
		if (Rig && Rig->HUD) Rig->HUD->SetObjectiveLine(FText::FromString(FString::Printf(TEXT("CARRIAGES CLEAR %d OF %d"), Clear, ETMLevel2::CarriageCount)));
		UE_LOG(LogETM, Display, TEXT("Evacuation: %d of %d carriages clear"), Clear, ETMLevel2::CarriageCount);
	}
	const int32 Lit = FMath::FloorToInt32(Shown * Lamps.Num() + 0.01f);
	if (Lit != LitCount)
	{
		LitCount = Lit;
		for (int32 i = 0; i < Lamps.Num(); ++i) Lamps[i]->GetStaticMeshComponent()->SetMaterial(0, i < Lit ? LitMaterial : DarkMaterial);
	}
}

void ALevel2Signal::UpdateJunction()
{
	bool bDrained = false;
	if (Director)
	{
		for (const AEnemyBase* Enemy : Director->GetLiveEnemies())
		{
			const ASiphon* Siphon = Cast<ASiphon>(Enemy);
			if (Siphon && Siphon->IsDraining()) bDrained = true;
		}
	}
	if (bDrained == bAlarmed) return;
	bAlarmed = bDrained;
	for (AStaticMeshActor* Glow : JunctionGlows) Glow->GetStaticMeshComponent()->SetMaterial(0, bAlarmed ? AlarmMaterial : CalmMaterial);
}
