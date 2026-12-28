#include "Encounters/Level1Breach.h"
#include "Bosses/Gatebreaker/Gatebreaker.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Encounters/EncounterDirector.h"
#include "Enemies/Archetypes/Bulwark.h"
#include "Enemies/Archetypes/LanceWalker.h"
#include "Enemies/Archetypes/NeedleDrone.h"
#include "Enemies/Archetypes/Shardling.h"
#include "Enemies/Archetypes/Siphon.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "ETM.h"
#include "Materials/MaterialInterface.h"
#include "Objectives/MissionObjective.h"
#include "Player/XRSeatedRigPawn.h"
#include "UI/HUDPresenterComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Weapons/CannonComponent.h"

namespace ETMLevel1
{
	const FName CheckPhase(TEXT("Breach: weapons check"));
	const FName RailwayPhase(TEXT("Breach: railway"));
	const FName EvacLightTag(TEXT("ETM.EvacLight"));

	namespace
	{
		constexpr int32 Left = 0, Centre = 1, Right = 2; // duct, blast door, conveyor and drone shaft

		template <typename T>
		FEncounterSpawnGroup Group(int32 Count, int32 Entrance, float Delay)
		{
			FEncounterSpawnGroup G;
			G.EnemyClass = T::StaticClass();
			G.Count = Count;
			G.EntranceIndex = Entrance;
			G.StartDelay = Delay;
			G.Interval = 1.f;
			return G;
		}

		FEncounterPhase Row(FName Name, float Slot, int32 MaxActive, const TCHAR* Line, TArray<FEncounterSpawnGroup> Groups)
		{
			FEncounterPhase P;
			P.Name = Name;
			P.SlotSeconds = Slot;
			P.MaxActive = MaxActive;
			P.StartLine = Line;
			P.Groups = MoveTemp(Groups);
			// Owner headset test, 28 Dec 2026: waiting in a cleared room is dull. The slots are pacing targets, not holds.
			P.bNoMinimumTime = true;
			P.MaxQuietSeconds = 1.f;
			return P;
		}

		void Checkpoint(FEncounterPhase& P, const TCHAR* Name)
		{
			P.bCheckpointOnStart = true;
			P.CheckpointName = Name;
		}
	}

	TArray<FEncounterPhase> MakeSchedule()
	{
		// Groups follow each other quickly, and at once when the room is empty: the owner asked for steady pressure
		// twice (T-0056, T-0026). The cap on active enemies protects slower players. Drones come mostly from the right (bible layout)
		// with a few from the left, as the owner asked in the same test.
		using S = AShardling; using D = ANeedleDrone; using B = ABulwark; using L = ALanceWalker; using P = ASiphon;

		// 00:00 Hit a target with each cannon and vent it. No enemies until both are understood.
		FEncounterPhase Check = Row(CheckPhase, 45.f, 0, TEXT(""), {});
		Check.bCompleteWhenCleared = false;
		Checkpoint(Check, TEXT("Start"));

		// 00:45 Eight cutters in small groups. The start checkpoint moves here, so a retry skips the check.
		FEncounterPhase Duct = Row(TEXT("Breach: duct"), 75.f, 4, TEXT(""), {
			Group<S>(2, Left, 1.f), Group<S>(2, Left, 5.f), Group<S>(2, Centre, 9.f), Group<S>(2, Left, 13.f) });
		Checkpoint(Duct, TEXT("Start"));

		// 02:00 Drones over the right conveyor, with cutters below: split aim.
		FEncounterPhase Conveyor = Row(TEXT("Breach: conveyor"), 90.f, 6, TEXT("M_L1_Wave2"), {
			Group<D>(2, Right, 1.f), Group<S>(3, Left, 4.f), Group<D>(2, Right, 8.f), Group<S>(2, Centre, 12.f),
			Group<D>(2, Left, 16.f), Group<S>(3, Left, 20.f) });

		// 03:30 Shield carriers through the central door, and the first drains.
		FEncounterPhase Door = Row(TEXT("Breach: door"), 90.f, 7, TEXT("M_L1_Door"), {
			Group<B>(1, Centre, 1.f), Group<S>(3, Left, 4.f), Group<P>(1, Centre, 9.f), Group<B>(1, Centre, 13.f),
			Group<S>(3, Left, 17.f), Group<P>(1, Left, 21.f) });

		// 05:00 Midpoint: repair, checkpoint, artillery.
		FEncounterPhase Artillery = Row(TEXT("Breach: artillery"), 90.f, 7, TEXT("M_L1_Midpoint"), {
			Group<L>(1, Centre, 1.f), Group<S>(2, Left, 4.f), Group<D>(2, Right, 8.f), Group<L>(1, Left, 12.f),
			Group<S>(2, Left, 16.f), Group<L>(1, Centre, 19.f), Group<D>(2, Left, 23.f) });
		Checkpoint(Artillery, TEXT("Midpoint"));
		Artillery.RigRepairOnStart = 60.f; // P-05

		// 06:30 A short last wave before the door gives way.
		FEncounterPhase Last = Row(TEXT("Breach: last wave"), 45.f, 6, TEXT("M_L1_LastWave"), {
			Group<S>(3, Left, 1.f), Group<P>(1, Centre, 3.f), Group<S>(3, Centre, 6.f), Group<P>(1, Left, 10.f) });

		// 07:15 The Gatebreaker. Its death ends the phase at once: the railway beat below carries the pause. At most
		// three small adds at a time, from the duct, and one attack at a time besides the boss's own.
		FEncounterPhase Boss = Row(GetDefault<AGatebreaker>()->BossPhaseName, 135.f, 3, TEXT("M_L1_Boss"), {
			Group<S>(2, Left, 12.f), Group<S>(2, Left, 32.f), Group<S>(2, Left, 52.f) });
		Boss.bBossPhase = true;
		Boss.bCompleteWhenCleared = false;
		Boss.MaxQuietSeconds = 0.f; // his adds keep their times: a pause from them is part of the fight
		Boss.MaxConcurrentAttacks = 1;
		Checkpoint(Boss, TEXT("Boss"));
		Boss.bBossCheckpoint = true;

		// 09:30 Nothing left to fight: the last of the power reaches the railway.
		FEncounterPhase Railway = Row(RailwayPhase, 30.f, 0, TEXT("M_L1_Clear"), {});
		Railway.bNoMinimumTime = false; // the one deliberate pause

		return { Check, Duct, Conveyor, Door, Artillery, Last, Boss, Railway };
	}

	float RailwayPower(const TArray<FEncounterPhase>& Phases, int32 PhaseIndex, float PhaseElapsed, float FinalSeconds)
	{
		if (!Phases.IsValidIndex(PhaseIndex)) return 0.f;
		if (Phases[PhaseIndex].Name == RailwayPhase)
		{
			return 0.9f + 0.1f * FMath::Clamp(PhaseElapsed / FMath::Max(0.01f, FinalSeconds), 0.f, 1.f);
		}
		float Passed = 0.f, Total = 0.f;
		for (int32 i = 0; i < Phases.Num(); ++i)
		{
			if (Phases[i].Name == RailwayPhase) continue;
			Total += Phases[i].SlotSeconds;
			if (i < PhaseIndex) Passed += Phases[i].SlotSeconds;
			else if (i == PhaseIndex) Passed += FMath::Min(PhaseElapsed, Phases[i].SlotSeconds); // a slow phase waits at its end
		}
		return Total > 0.f ? 0.9f * Passed / Total : 0.f;
	}
}

ALevel1Breach::ALevel1Breach()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// Hard references, so all of it is cooked into the build.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> UnlitText(TEXT("/Engine/EngineMaterials/UnlitText.UnlitText"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Green(TEXT("/Game/ETM/Environments/Greybox/MI_Greybox_GlowEvac.MI_Greybox_GlowEvac"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Dark(TEXT("/Game/ETM/Environments/Greybox/MI_Greybox_Trim.MI_Greybox_Trim"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Cyan(TEXT("/Game/ETM/Environments/Greybox/MI_Greybox_GlowObjective.MI_Greybox_GlowObjective"));
	LitMaterial = Green.Object;
	DarkMaterial = Dark.Object;
	TargetMaterial = Cyan.Object;

	const TCHAR* Names[2][2] = { { TEXT("LeftTarget"), TEXT("LeftLabel") }, { TEXT("RightTarget"), TEXT("RightLabel") } };
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		// 9 m out, 14 degrees to each side, at the cannons' height above the transfer equipment.
		const FVector At = FRotator(0.f, Hand == 0 ? -14.f : 14.f, 0.f).RotateVector(FVector(900.f, 0.f, 0.f)) + FVector(0.f, 0.f, 100.f);
		Targets[Hand] = CreateDefaultSubobject<UStaticMeshComponent>(Names[Hand][0]);
		Targets[Hand]->SetupAttachment(RootComponent);
		Targets[Hand]->SetStaticMesh(Cube.Object);
		Targets[Hand]->SetRelativeLocation(At);
		Targets[Hand]->SetRelativeScale3D(FVector(0.1f, 0.9f, 0.9f));
		Targets[Hand]->SetCastShadow(false);
		if (TargetMaterial) Targets[Hand]->SetMaterial(0, TargetMaterial);

		Labels[Hand] = CreateDefaultSubobject<UTextRenderComponent>(Names[Hand][1]);
		Labels[Hand]->SetupAttachment(RootComponent);
		Labels[Hand]->SetRelativeLocationAndRotation(At + FVector(0.f, 0.f, 75.f), FRotator(0.f, 180.f, 0.f));
		Labels[Hand]->SetHorizontalAlignment(EHTA_Center);
		Labels[Hand]->SetVerticalAlignment(EVRTA_TextCenter);
		Labels[Hand]->SetWorldSize(26.f);
		Labels[Hand]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Labels[Hand]->SetCastShadow(false);
		if (UnlitText.Object) Labels[Hand]->SetTextMaterial(UnlitText.Object);
	}
	ShowCheck(false);
}

void ALevel1Breach::Setup(AEncounterDirector* InDirector, AXRSeatedRigPawn* InRig)
{
	Director = InDirector;
	Rig = InRig;
	if (Director) Director->OnPhaseStarted.AddUniqueDynamic(this, &ALevel1Breach::HandlePhaseStarted);

	Lights.Reset();
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(ETMLevel1::EvacLightTag)) Lights.Add(*It);
	}
	// They fill away from the player, along the wall towards the railway.
	Lights.Sort([](const AStaticMeshActor& A, const AStaticMeshActor& B) { return A.GetActorLocation().X < B.GetActorLocation().X; });
	UpdatePower(0.f);
}

void ALevel1Breach::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bChecking) UpdateCheck();
	UpdatePower(DeltaSeconds);
}

void ALevel1Breach::HandlePhaseStarted(int32 PhaseIndex, FName PhaseName)
{
	if (PhaseName == ETMLevel1::CheckPhase)
	{
		for (int32 Hand = 0; Hand < 2; ++Hand)
		{
			const UCannonComponent* Cannon = Rig ? (Hand == 0 ? Rig->LeftCannon.Get() : Rig->RightCannon.Get()) : nullptr;
			Steps[Hand] = EWeaponCheckStep::Fire;
			ShotsSeen[Hand] = Cannon ? Cannon->GetShotsFired() : 0;
		}
		ShowCheck(true);
		UpdateLabels();
	}
	else if (bChecking) ShowCheck(false);

	if (PhaseName == ETMLevel1::RailwayPhase && Director)
	{
		// The adds were taking their orders from the boss. They fall with it, so nothing can still lose the level.
		for (AEnemyBase* Enemy : Director->GetLiveEnemies()) Enemy->Kill();
	}
}

void ALevel1Breach::ShowCheck(bool bShow)
{
	bChecking = bShow;
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		Targets[Hand]->SetVisibility(bShow);
		Targets[Hand]->SetCollisionProfileName(bShow ? TEXT("BlockAll") : TEXT("NoCollision"));
		Labels[Hand]->SetVisibility(bShow);
	}
}

FVector ALevel1Breach::GetCheckTarget(int32 Hand) const
{
	return Targets[Hand]->GetComponentLocation();
}

void ALevel1Breach::UpdateCheck()
{
	if (!Rig || !Director) return;
	bool bChanged = false;
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		const UCannonComponent* Cannon = Hand == 0 ? Rig->LeftCannon.Get() : Rig->RightCannon.Get();
		if (Steps[Hand] == EWeaponCheckStep::Fire)
		{
			// Either target counts: the point is that this cannon was aimed and fired.
			if (Cannon->GetShotsFired() > ShotsSeen[Hand] && Cannon->GetLastShot().HitActor == this)
			{
				Steps[Hand] = EWeaponCheckStep::Vent;
				bChanged = true;
			}
			ShotsSeen[Hand] = Cannon->GetShotsFired();
		}
		else if (Steps[Hand] == EWeaponCheckStep::Vent && Cannon->IsVenting())
		{
			Steps[Hand] = EWeaponCheckStep::Done;
			bChanged = true;
		}
	}
	if (bChanged) UpdateLabels();

	const bool bDone = Steps[0] == EWeaponCheckStep::Done && Steps[1] == EWeaponCheckStep::Done;
	const bool bTimedOut = Director->GetPhaseElapsed() >= CheckTimeout;
	if (bTimedOut && !bDone) UE_LOG(LogETM, Warning, TEXT("Weapons check skipped after %.0f s."), CheckTimeout);
	if (bDone || bTimedOut) Director->CompletePhase();
}

void ALevel1Breach::UpdateLabels()
{
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		const TCHAR* Side = Hand == 0 ? TEXT("LEFT") : TEXT("RIGHT");
		const TCHAR* What = Steps[Hand] == EWeaponCheckStep::Fire ? TEXT("FIRE") : Steps[Hand] == EWeaponCheckStep::Vent ? TEXT("SQUEEZE GRIP TO VENT") : TEXT("READY");
		Labels[Hand]->SetText(FText::FromString(FString::Printf(TEXT("%s<br>%s"), Side, What)));
		Labels[Hand]->SetTextRenderColor(Steps[Hand] == EWeaponCheckStep::Done ? FColor(120, 255, 140) : FColor(255, 214, 90));
	}
}

void ALevel1Breach::UpdatePower(float DeltaSeconds)
{
	float Power = 0.f;
	if (Director && Director->GetState() == EEncounterState::Complete) Power = 1.f;
	else if (Director && Director->Phases.IsValidIndex(Director->GetPhaseIndex()))
	{
		const float Slot = Director->Phases.Last().SlotSeconds * Director->EarlyTransitionFraction;
		Power = ETMLevel1::RailwayPower(Director->Phases, Director->GetPhaseIndex(), Director->GetPhaseElapsed(), Slot);
	}
	// Up smoothly; a retry goes back at once.
	ShownPower = Power < ShownPower ? Power : FMath::Min(Power, ShownPower + PowerPerSecond * DeltaSeconds);

	const int32 Percent = FMath::FloorToInt32(ShownPower * 100.f + 0.01f);
	if (Percent != ShownPercent)
	{
		ShownPercent = Percent;
		if (Rig && Rig->HUD) Rig->HUD->SetObjectiveLine(FText::FromString(FString::Printf(TEXT("RAILWAY POWER %d%%"), Percent)));
	}
	const int32 Lit = FMath::FloorToInt32(ShownPower * Lights.Num() + 0.01f);
	if (Lit != LitCount)
	{
		LitCount = Lit;
		for (int32 i = 0; i < Lights.Num(); ++i) Lights[i]->GetStaticMeshComponent()->SetMaterial(0, i < Lit ? LitMaterial : DarkMaterial);
	}
}
