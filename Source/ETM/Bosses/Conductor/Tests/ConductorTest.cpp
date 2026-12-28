// Automation tests for the Conductor boss (T-0028).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Bosses.Conductor; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/ETMTestWorld.h"
#include "Bosses/Conductor/Conductor.h"
#include "Bosses/Conductor/ConductorEffectsComponent.h"
#include "Combat/DefenseComponent.h"
#include "Combat/IntegrityComponent.h"
#include "Encounters/EncounterDirector.h"
#include "Enemies/Archetypes/Shardling.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Weapons/CannonHeatModel.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	const EAutomationTestFlags ETMConductorTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	constexpr float Step72 = 1.f / 72.f;
	constexpr float WeakShot = 50.f; // a cannon shot on a weak point: 25 base x2 (P-02, P-34)

	struct FConductorWorld : FETMTestWorld
	{
		AActor* RigActor = nullptr;
		UIntegrityComponent* Rig = nullptr;
		UDefenseComponent* Brace = nullptr;
		AConductor* Boss = nullptr;

		explicit FConductorWorld(float RigHealth = 300.f) : FETMTestWorld(TEXT("ETMConductorTestWorld"))
		{
			RigActor = World->SpawnActor<AActor>();
			USceneComponent* Root = NewObject<USceneComponent>(RigActor);
			RigActor->SetRootComponent(Root);
			Root->RegisterComponent();
			Brace = NewObject<UDefenseComponent>(RigActor);
			Brace->RegisterComponent();
			Rig = NewObject<UIntegrityComponent>(RigActor);
			Rig->MaxIntegrity = RigHealth;
			Rig->RegisterComponent();
			Rig->SetDefenseComponent(Brace);
			Rig->ResetToMax();
			Boss = World->SpawnActor<AConductor>(FVector(2400.f, 0.f, 650.f), FRotator(0.f, 180.f, 0.f));
			Boss->Target = RigActor;
		}

		void Run(float Seconds) const
		{
			for (float T = 0.f; T < Seconds - KINDA_SMALL_NUMBER; T += Step72) Boss->SimulateStep(Step72);
		}

		template <typename F>
		bool RunUntil(F&& Condition, float MaxSeconds) const
		{
			for (float T = 0.f; T < MaxSeconds; T += Step72)
			{
				if (Condition()) return true;
				Boss->SimulateStep(Step72);
			}
			return Condition();
		}

		float Shoot(FName Target, float Damage) const
		{
			UPrimitiveComponent* Mesh = Boss->GetTargetMesh(Target);
			FHitResult Hit;
			Hit.Component = Mesh;
			Hit.ImpactPoint = Mesh->GetComponentLocation();
			return UGameplayStatics::ApplyPointDamage(Boss, Damage, FVector::ForwardVector, Hit, nullptr, RigActor, nullptr);
		}

		void Activate() const
		{
			Boss->Activate(Boss->GetActorTransform());
			Run(Boss->SpawnDuration + 0.05f);
		}

		bool Open(FName Target) const { return Boss->IsTargetExposed(Target); }
		bool PairOpens(float MaxSeconds = 15.f) const { return RunUntil([this] { return Open(AConductor::NodeAPart) && Open(AConductor::NodeBPart); }, MaxSeconds); }
		bool CoreCloses() const { return RunUntil([this] { return !Open(AConductor::CorePart); }, 6.f); }
		void BreakPair() const
		{
			PairOpens();
			Shoot(AConductor::NodeAPart, 240.f);
			Shoot(AConductor::NodeBPart, 240.f);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMConductorValuesTest, "ETM.Bosses.Conductor.ValuesAndArmour", ETMConductorTestFlags)
bool FETMConductorValuesTest::RunTest(const FString&)
{
	FConductorWorld W;
	W.Boss->Activate(W.Boss->GetActorTransform());
	W.Run(0.1f);
	TestTrue(TEXT("Comes out of the shaft: starts back and high"), W.Boss->GetActorLocation().X > 3000.f && W.Boss->GetActorLocation().Z > 950.f);
	W.Run(W.Boss->SpawnDuration);
	TestTrue(TEXT("Fights over the centre entrance"), W.Boss->GetActorLocation().Equals(FVector(2400.f, 0.f, 650.f), 0.1f));

	for (const FName Node : { AConductor::NodeAPart, AConductor::NodeBPart }) TestEqual(TEXT("Node 240 HP"), W.Boss->GetPartHealth(Node), 240.f);
	TestEqual(TEXT("Emitter 160 HP (P-06)"), W.Boss->GetPartHealth(AConductor::EmitterPart), 160.f);
	TestEqual(TEXT("Core 8000 HP (P-34)"), W.Boss->GetCoreHealth(), 8000.f);
	TestEqual(TEXT("Sweep 40"), W.Boss->SweepDamage, 40.f);
	TestEqual(TEXT("Sweep warning 2 s"), W.Boss->SweepWarningSeconds, 2.f);
	for (const FName Target : { AConductor::NodeAPart, AConductor::NodeBPart, AConductor::EmitterPart, AConductor::CorePart })
	{
		TestTrue(TEXT("Every target is a weak point (P-02)"), W.Boss->GetTargetMesh(Target)->ComponentHasTag(TEXT("ETM.WeakPoint")));
		TestEqual(TEXT("Shut targets take nothing"), W.Shoot(Target, 500.f), 0.f);
	}
	TestTrue(TEXT("Hull is immune armour"), W.Boss->Hull->ComponentHasTag(TEXT("ETM.Immune")));
	UGameplayStatics::ApplyDamage(W.Boss, 500.f, nullptr, W.RigActor, nullptr);
	TestEqual(TEXT("Each refused hit is a deflection"), W.Boss->GetDeflectedCount(), 5);

	// One node for each hand in every pair, well apart, and inside the cannons' reach.
	for (int32 Pair = 0; Pair < AConductor::PairCount; ++Pair)
	{
		const FVector A = AConductor::GetNodeLocation(Pair, true), B = AConductor::GetNodeLocation(Pair, false);
		TestTrue(FString::Printf(TEXT("Pair %d is split left and right"), Pair), A.Y < -300.f && B.Y > 300.f);
		TestTrue(FString::Printf(TEXT("Pair %d hangs clear of the ground"), Pair), FMath::Min(A.Z, B.Z) + W.Boss->EntranceHeight > 400.f);
		if (Pair > 0) TestFalse(TEXT("Positions change"), A.Equals(AConductor::GetNodeLocation(Pair - 1, true), 50.f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMConductorPairingTest, "ETM.Bosses.Conductor.PairingWindowAndReset", ETMConductorTestFlags)
bool FETMConductorPairingTest::RunTest(const FString&)
{
	for (const bool bAssisted : { false, true })
	{
		const float Window = bAssisted ? 10.f : 6.f;
		const FString Mode = bAssisted ? TEXT("Assisted: ") : TEXT("Standard: ");
		FConductorWorld W;
		W.Boss->bAssisted = bAssisted;
		W.Activate();
		TestTrue(Mode + TEXT("both nodes open together"), W.PairOpens(3.f));
		W.Run(20.f);
		TestTrue(Mode + TEXT("they wait for the player"), W.Open(AConductor::NodeAPart) && W.Open(AConductor::NodeBPart));
		TestFalse(Mode + TEXT("no sweeps while learning"), W.Boss->IsSweeping());
		W.Shoot(AConductor::NodeBPart, 200.f);
		W.Shoot(AConductor::NodeAPart, 240.f);
		TestTrue(Mode + TEXT("one broken, one open"), !W.Open(AConductor::NodeAPart) && W.Open(AConductor::NodeBPart));
		TestEqual(Mode + TEXT("window"), W.Boss->GetPairRemaining(), Window);

		// Just inside the window: damage on the second node persists. Then it runs out.
		W.Run(Window - 0.1f);
		TestTrue(Mode + TEXT("still open near the end"), W.Open(AConductor::NodeBPart));
		TestEqual(Mode + TEXT("damage kept during the attempt"), W.Boss->GetPartHealth(AConductor::NodeBPart), 40.f);
		W.Run(0.2f);
		TestTrue(Mode + TEXT("too late: both shut"), !W.Boss->HasOpenTarget() && W.Boss->GetPairsLost() == 1);
		W.Run(2.7f);
		TestFalse(Mode + TEXT("shut for 3 s"), W.Boss->HasOpenTarget());
		W.Run(0.4f);
		TestTrue(Mode + TEXT("both back"), W.Open(AConductor::NodeAPart) && W.Open(AConductor::NodeBPart));
		TestTrue(Mode + TEXT("whole again (P-07)"), W.Boss->GetPartHealth(AConductor::NodeAPart) == 240.f && W.Boss->GetPartHealth(AConductor::NodeBPart) == 240.f);

		// In time, in either order: the core opens for 5 s.
		W.Shoot(AConductor::NodeBPart, 240.f);
		W.Run(Window - 0.2f);
		W.Shoot(AConductor::NodeAPart, 240.f);
		TestTrue(Mode + TEXT("core open"), W.Open(AConductor::CorePart));
		TestEqual(Mode + TEXT("for 5 s"), W.Boss->GetCoreOpenRemaining(), 5.f);
		TestEqual(Mode + TEXT("phase 2"), W.Boss->GetBossPhase(), EConductorPhase::Command);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMConductorSweepTest, "ETM.Bosses.Conductor.SweepsAndEmitter", ETMConductorTestFlags)
bool FETMConductorSweepTest::RunTest(const FString&)
{
	FConductorWorld W(10000.f);
	W.Activate();
	UConductorEffectsComponent* Fx = W.Boss->Effects;
	const auto SweepStarts = [&W] { return W.RunUntil([&W] { return W.Boss->IsSweeping(); }, 12.f); };

	// The first sweep comes while the core is open: brace and keep firing.
	W.BreakPair();
	TestTrue(TEXT("Sweep starts"), SweepStarts());
	TestTrue(TEXT("While the core is open"), W.Open(AConductor::CorePart));
	TestFalse(TEXT("No emitter while node pairs are left"), W.Open(AConductor::EmitterPart));
	W.Run(0.5f);
	TestEqual(TEXT("Warning says to brace"), Fx->GetWarningText(), FString(TEXT("! SWEEP: BRACE !")));
	TestTrue(TEXT("Bar shows at the boss"), Fx->IsBarVisible() && Fx->GetBarLocation().X > 2000.f);
	W.Run(1.4f);
	TestEqual(TEXT("Nothing before the warning ends"), W.Rig->GetCurrent(), 10000.f);
	TestTrue(TEXT("The bar has nearly arrived, never on the face"), Fx->GetBarLocation().X < 900.f && Fx->GetBarLocation().X > 250.f);
	W.Run(0.2f);
	TestEqual(TEXT("Sweep hits the rig for 40"), 10000.f - W.Rig->GetCurrent(), 40.f);
	TestTrue(TEXT("Cleared after the impact"), Fx->GetImpactsShown() == 1 && !Fx->IsBarVisible() && Fx->GetWarningText().IsEmpty());

	// Next one 10 s after the first began, braced: 10.
	const float Before = W.Rig->GetCurrent();
	W.Run(7.7f);
	TestFalse(TEXT("Not before 10 s"), W.Boss->IsSweeping());
	TestTrue(TEXT("About every 10 s"), W.RunUntil([&W] { return W.Boss->IsSweeping(); }, 0.6f));
	W.Run(1.5f);
	W.Brace->TryActivateBrace();
	W.Run(0.6f);
	TestTrue(TEXT("Braced sweep costs 10"), FMath::IsNearlyEqual(Before - W.Rig->GetCurrent(), 10.f, 0.01f));

	// All three pairs spent: from now on the sweep warning opens the emitter.
	W.BreakPair();
	TestEqual(TEXT("Second exposure"), W.Boss->GetCoreExposureCount(), 2);
	W.CoreCloses();
	TestEqual(TEXT("Phase 3"), W.Boss->GetBossPhase(), EConductorPhase::Sever);
	W.BreakPair();
	W.CoreCloses();
	TestEqual(TEXT("All pairs broken"), W.Boss->GetPairsBroken(), 3);
	W.RunUntil([&W] { return !W.Boss->IsSweeping(); }, 3.f);
	TestTrue(TEXT("Sweep with an emitter"), SweepStarts() && W.Open(AConductor::EmitterPart));
	W.Run(0.1f);
	TestTrue(TEXT("Warning names the emitter"), Fx->GetWarningText().Contains(TEXT("EMITTER")));
	TestTrue(TEXT("Missiles aim at the emitter"), W.Boss->GetAimPoint().Equals(W.Boss->Emitter->GetComponentLocation(), 0.1f));

	// Left alone it lands, and the core stays shut. Broken, it never lands, and the core opens for 5 s.
	const int32 Exposures = W.Boss->GetCoreExposureCount();
	const float BeforeHit = W.Rig->GetCurrent();
	W.RunUntil([&W] { return !W.Boss->IsSweeping(); }, 3.f);
	TestTrue(TEXT("Unbroken: it lands"), W.Rig->GetCurrent() < BeforeHit && W.Boss->GetCoreExposureCount() == Exposures && !W.Boss->HasOpenTarget());
	TestTrue(TEXT("It comes round again"), SweepStarts());
	W.Run(0.5f);
	const float BeforeBreak = W.Rig->GetCurrent();
	for (int32 Shot = 0; Shot < 4; ++Shot) W.Shoot(AConductor::EmitterPart, WeakShot);
	TestEqual(TEXT("Boss staggers"), W.Boss->GetState(), EEnemyState::Staggered);
	TestTrue(TEXT("Core opens for 5 s"), W.Open(AConductor::CorePart) && FMath::IsNearlyEqual(W.Boss->GetCoreOpenRemaining(), 5.f, 0.01f));
	W.Run(4.f);
	TestEqual(TEXT("The broken sweep never lands"), W.Rig->GetCurrent(), BeforeBreak);
	TestTrue(TEXT("The next emitter is whole"), W.RunUntil([&W] { return W.Open(AConductor::EmitterPart); }, 15.f) && W.Boss->GetPartHealth(AConductor::EmitterPart) == 160.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMConductorAccuracyTest, "ETM.Bosses.Conductor.FallsAtAnyAccuracy", ETMConductorTestFlags)
bool FETMConductorAccuracyTest::RunTest(const FString&)
{
	// Two real heat-model cannons, no missiles, one aim point at a time, each shot worth its expected damage. The
	// bible: about 2.3 exposures at 70% accuracy, and 3.2 at 50%, where only the emitter can open the last one (P-06).
	struct FCase { float Accuracy; int32 Least; int32 Most; float Limit; };
	for (const FCase& Case : { FCase{ 0.7f, 2, 3, 120.f }, FCase{ 0.5f, 3, 5, 180.f }, FCase{ 0.2f, 4, 20, 600.f } })
	{
		FConductorWorld W(100000.f);
		W.Activate();
		const ETM::FHeatTuning Tuning;
		ETM::FHeatState Cannons[2];
		float Took = 0.f;
		for (; Took < Case.Limit && W.Boss->GetState() != EEnemyState::Dying; Took += Step72)
		{
			for (ETM::FHeatState& Cannon : Cannons)
			{
				for (int32 Sub = 0; Sub < 4; ++Sub)
				{
					const bool bOpen = W.Boss->HasOpenTarget();
					if (!ETM::StepHeat(Cannon, Tuning, Step72 / 4.f, bOpen, !bOpen) || !bOpen) continue;
					for (const FName Target : { AConductor::CorePart, AConductor::EmitterPart, AConductor::NodeAPart, AConductor::NodeBPart })
					{
						if (!W.Open(Target)) continue;
						W.Shoot(Target, Case.Accuracy * WeakShot);
						break;
					}
				}
			}
			W.Boss->SimulateStep(Step72);
		}
		const int32 Exposures = W.Boss->GetCoreExposureCount();
		const FString What = FString::Printf(TEXT("%.0f%% accuracy: %d exposures, %.0f s, %d pairs lost"), Case.Accuracy * 100.f, Exposures, Took, W.Boss->GetPairsLost());
		AddInfo(What);
		TestEqual(What + TEXT(": the core falls"), W.Boss->GetState(), EEnemyState::Dying);
		TestTrue(What + FString::Printf(TEXT(" (expected %d-%d)"), Case.Least, Case.Most), Exposures >= Case.Least && Exposures <= Case.Most);
	}

	// Ignored for five minutes at every stage, it always offers another opening.
	FConductorWorld W(100000.f);
	W.Activate();
	W.PairOpens();
	W.Shoot(AConductor::NodeAPart, 240.f);
	W.Run(300.f);
	TestTrue(TEXT("Nodes still on offer"), W.PairOpens(1.f));
	for (int32 Pair = 0; Pair < AConductor::PairCount; ++Pair) { W.BreakPair(); W.CoreCloses(); }
	int32 Emitters = 0;
	bool bWas = false;
	for (float T = 0.f; T < 300.f; T += Step72)
	{
		W.Boss->SimulateStep(Step72);
		if (W.Open(AConductor::EmitterPart) && !bWas) ++Emitters;
		bWas = W.Open(AConductor::EmitterPart);
	}
	TestTrue(FString::Printf(TEXT("Emitter about every 10 s (%d in 5 min)"), Emitters), Emitters >= 28 && Emitters <= 31);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMConductorDirectorTest, "ETM.Bosses.Conductor.DirectorRetryAndDeath", ETMConductorTestFlags)
bool FETMConductorDirectorTest::RunTest(const FString&)
{
	FConductorWorld W;
	UMissionStateSubsystem* Mission = W.World->GetSubsystem<UMissionStateSubsystem>();
	W.World->SpawnActor<AMissionObjective>(FVector(200.f, 0.f, 0.f), FRotator::ZeroRotator);
	Mission->RegisterRig(W.Rig, W.Brace);
	AActor* Sleeping = W.World->SpawnActor<AActor>();
	Sleeping->Tags.Add(W.Boss->SilhouetteTag);

	AEncounterDirector* Director = W.World->SpawnActor<AEncounterDirector>();
	Director->RigActor = W.RigActor;
	Director->Entrances.Add(W.World->SpawnActor<ATargetPoint>(FVector(2400.f, 0.f, 0.f), FRotator(0.f, 180.f, 0.f)));
	FEncounterPhase Fight;
	Fight.Name = TEXT("Conductor");
	Fight.bBossPhase = true;
	Fight.bNoMinimumTime = true;
	Fight.bCompleteWhenCleared = false;
	Fight.bCheckpointOnStart = true;
	Fight.bBossCheckpoint = true;
	Fight.CheckpointName = TEXT("Boss");
	FEncounterSpawnGroup Adds;
	Adds.EnemyClass = AShardling::StaticClass();
	Adds.Count = 20;
	Adds.Interval = 0.5f;
	Fight.Groups = { Adds };
	FEncounterPhase Exit;
	Exit.Name = TEXT("Exit");
	Exit.SlotSeconds = 30.f;
	Director->Phases = { Fight, Exit };
	W.Boss->SetDirector(Director);

	TestFalse(TEXT("Waits parked"), W.Boss->IsActive());
	TestTrue(TEXT("Encounter starts"), Director->StartEncounter(11));
	TestTrue(TEXT("Its phase wakes it"), W.Boss->IsActive());
	TestTrue(TEXT("The sleeping shape in the map is gone"), Sleeping->IsHidden());

	W.Run(W.Boss->SpawnDuration + 0.1f);
	W.BreakPair();
	W.Shoot(AConductor::CorePart, 3000.f);
	W.Rig->ApplyIntegrityDamage(5000.f);
	TestEqual(TEXT("Mission failed"), Mission->GetState(), EMissionState::Failed);
	TestTrue(TEXT("Retry"), Mission->RetryFromLastCheckpoint());
	TestTrue(TEXT("Back whole (P-04)"), W.Boss->IsActive() && W.Boss->GetCoreHealth() == 8000.f && W.Boss->GetPairsBroken() == 0);
	W.Run(W.Boss->SpawnDuration + 0.05f);
	TestEqual(TEXT("From the first phase"), W.Boss->GetBossPhase(), EConductorPhase::Synchronize);
	TestTrue(TEXT("In the same place"), W.Boss->GetActorLocation().Equals(FVector(2400.f, 0.f, 650.f), 0.1f));

	for (float T = 0.f; T < 3.f; T += Step72) Director->AdvanceDirector(Step72);
	TestTrue(TEXT("Adds are out"), Director->GetLiveCount() > 0);
	W.BreakPair();
	// P-37: one opening costs the core at most half its health, whatever hits it, and then it shuts.
	W.Shoot(AConductor::CorePart, 100000.f);
	TestTrue(TEXT("Shut at half, still in the fight"), !W.Open(AConductor::CorePart) && W.Boss->IsThreat() && W.Boss->GetCoreHealth() == 4000.f);
	TestEqual(TEXT("More fire deflects"), W.Shoot(AConductor::CorePart, 600.f), 0.f);
	W.Run(0.1f);
	TestEqual(TEXT("The fight moves on to the next pair"), W.Boss->GetBossPhase(), EConductorPhase::Sever);
	W.BreakPair();
	TestEqual(TEXT("Core damage is kept"), W.Boss->GetCoreHealth(), 4000.f);
	W.Shoot(AConductor::CorePart, 100000.f);
	TestEqual(TEXT("It dies"), W.Boss->GetBossPhase(), EConductorPhase::Destroyed);
	TestEqual(TEXT("Its machines fall with it"), Director->GetLiveCount(), 0);
	for (float T = 0.f; T < 2.f; T += Step72) Director->AdvanceDirector(Step72);
	TestEqual(TEXT("Its death ends the phase"), Director->GetPhaseIndex(), 1);
	TestEqual(TEXT("No more arrive"), Director->GetLiveCount(), 0);

	W.Run(1.f);
	TestTrue(TEXT("Blasts run over it"), W.Boss->Effects->GetDeathBlasts() == 3 && !W.Boss->IsHidden());
	W.Run(1.6f);
	TestTrue(TEXT("The last blast takes it away"), W.Boss->Effects->GetDeathBlasts() == 7 && W.Boss->IsHidden());
	W.Run(2.f);
	TestTrue(TEXT("Parked, not destroyed"), IsValid(W.Boss) && !W.Boss->IsActive());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
