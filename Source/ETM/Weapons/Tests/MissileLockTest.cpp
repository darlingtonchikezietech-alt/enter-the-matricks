// Automation tests for missile lock-on (P-35, T-0061): the timing rules, and the component finding the enemy a
// real cannon points at (aim cone, range, walls, target death).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Weapons.MissileLock; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Weapons/MissileLockModel.h"
#include "Weapons/MissileLockComponent.h"
#include "Weapons/CannonComponent.h"
#include "Enemies/Archetypes/Shardling.h"
#include "Objectives/MissionObjective.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Tests/AutomationCommon.h"

namespace
{
	const EAutomationTestFlags ETMLockTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	const float LockFrame = 1.f / 72.f;

	/** Steps the model with the same aim for Seconds; returns true if Locked changed on any frame. */
	bool HoldAim(ETMMissileLock::FState& State, const void* Aimed, float Seconds, const ETMMissileLock::FSettings& S, bool bLockedValid = true)
	{
		bool bChanged = false;
		for (float T = 0.f; T < Seconds - KINDA_SMALL_NUMBER; T += LockFrame) bChanged |= State.Step(Aimed, bLockedValid, LockFrame, S);
		return bChanged;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMMissileLockRulesTest, "ETM.Weapons.MissileLock.Rules", ETMLockTestFlags)
bool FETMMissileLockRulesTest::RunTest(const FString&)
{
	const ETMMissileLock::FSettings S;
	ETMMissileLock::FState State;
	int A = 0, B = 0; // two targets
	const void* TargetA = &A;
	const void* TargetB = &B;

	HoldAim(State, TargetA, 0.45f, S);
	TestNull(TEXT("No lock before 0.5 s"), State.Locked);
	TestTrue(TEXT("Progress builds toward the lock"), State.GetProgress(S) > 0.8f && State.GetProgress(S) < 1.f);
	TestTrue(TEXT("Lock at 0.5 s"), HoldAim(State, TargetA, 0.07f, S) && State.Locked == TargetA);
	TestEqual(TEXT("Progress full while locked"), State.GetProgress(S), 1.f);

	// Wobble: aim leaves the target for 0.2 s and comes back. The lock holds.
	TestFalse(TEXT("Brief wobble keeps the lock"), HoldAim(State, TargetB, 0.2f, S));
	HoldAim(State, TargetA, 0.1f, S);
	TestTrue(TEXT("Still locked after the wobble"), State.Locked == TargetA);
	// Off target for 0.3 s: the lock breaks, and the new target starts from zero.
	TestTrue(TEXT("Lock breaks after 0.3 s off target"), HoldAim(State, TargetB, 0.32f, S) && State.Locked == nullptr);
	TestTrue(TEXT("New target not locked straight away"), State.GetProgress(S) < 0.5f);
	HoldAim(State, TargetB, 0.5f, S);
	TestTrue(TEXT("New target locks after its own 0.5 s"), State.Locked == TargetB);

	// The locked target dies: the lock clears that frame.
	TestTrue(TEXT("Dead target loses the lock at once"), State.Step(TargetB, false, LockFrame, S) && State.Locked == nullptr);

	// Switching between targets before either locks restarts the count.
	State.Clear();
	HoldAim(State, TargetA, 0.3f, S);
	HoldAim(State, TargetB, 0.3f, S);
	TestNull(TEXT("Switching targets restarts the count"), State.Locked);
	HoldAim(State, nullptr, 0.1f, S);
	TestEqual(TEXT("Aiming at nothing resets progress"), State.GetProgress(S), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMMissileLockComponentTest, "ETM.Weapons.MissileLock.Component", ETMLockTestFlags)
bool FETMMissileLockComponentTest::RunTest(const FString&)
{
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();

	// A cannon at the origin pointing down +X, and its lock.
	AActor* Rig = World->SpawnActor<AActor>();
	UCannonComponent* Cannon = NewObject<UCannonComponent>(Rig);
	Rig->SetRootComponent(Cannon);
	Cannon->RegisterComponent();
	UMissileLockComponent* Lock = NewObject<UMissileLockComponent>(Rig);
	Lock->SetCannon(Cannon);
	Lock->RegisterComponent();
	const auto Aim = [Cannon](float YawDeg)
	{
		Cannon->SetAimDirection(FRotator(0.f, YawDeg, 0.f).Vector());
		Cannon->AdvanceCannon(1.f); // let the servo arrive
	};
	const auto Run = [Lock](float Seconds) { for (float T = 0.f; T < Seconds - KINDA_SMALL_NUMBER; T += LockFrame) Lock->AdvanceLock(LockFrame); };

	// A Shardling 15 m ahead, standing still (the world is not ticked).
	AShardling* Enemy = World->SpawnActor<AShardling>(FVector(1500.f, 0.f, 0.f), FRotator::ZeroRotator);
	Enemy->Activate(FTransform(FRotator(0.f, 180.f, 0.f), FVector(1500.f, 0.f, 0.f)));
	const FVector Centre = Enemy->GetComponentsBoundingBox(false).GetCenter();
	const float EnemyYaw = FMath::RadiansToDegrees(FMath::Atan2(Centre.Y, Centre.X));

	Aim(EnemyYaw);
	TestTrue(TEXT("Barrel on the enemy finds it"), Lock->FindAimedEnemy() == Enemy);
	Aim(EnemyYaw + 3.f);
	TestTrue(TEXT("3 degrees off is inside the aim cone"), Lock->FindAimedEnemy() == Enemy);
	Aim(EnemyYaw + 10.f);
	TestNull(TEXT("10 degrees off is outside the cone"), Lock->FindAimedEnemy());

	Aim(EnemyYaw);
	Run(0.4f);
	TestFalse(TEXT("Not locked at 0.4 s"), Lock->IsLocked());
	TestTrue(TEXT("Candidate is the enemy"), Lock->GetCandidate() == Enemy);
	Run(0.15f);
	TestTrue(TEXT("Locked after 0.5 s on target"), Lock->GetLockedTarget() == Enemy);

	Aim(EnemyYaw + 20.f);
	Run(0.4f);
	TestFalse(TEXT("Lock breaks when aim stays off it"), Lock->IsLocked());

	// Dead enemies cannot be locked, and a kill clears a lock.
	Aim(EnemyYaw);
	Run(0.55f);
	TestTrue(TEXT("Locked again"), Lock->IsLocked());
	Enemy->Kill();
	Run(LockFrame);
	TestFalse(TEXT("Killing the target clears the lock"), Lock->IsLocked());
	TestNull(TEXT("A dying enemy is not a target"), Lock->FindAimedEnemy());

	// A wall between the cannon and a live enemy hides it.
	AShardling* Hidden = World->SpawnActor<AShardling>(FVector(1500.f, 600.f, 0.f), FRotator::ZeroRotator);
	Hidden->Activate(FTransform(FRotator(0.f, 180.f, 0.f), FVector(1500.f, 600.f, 0.f)));
	const FVector HiddenCentre = Hidden->GetComponentsBoundingBox(false).GetCenter();
	const float HiddenYaw = FMath::RadiansToDegrees(FMath::Atan2(HiddenCentre.Y, HiddenCentre.X));
	Aim(HiddenYaw);
	TestTrue(TEXT("Second enemy found in the open"), Lock->FindAimedEnemy() == Hidden);
	AStaticMeshActor* Wall = World->SpawnActor<AStaticMeshActor>(HiddenCentre * 0.5f, FRotator(0.f, HiddenYaw, 0.f));
	Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Wall->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Wall->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
	Wall->SetActorScale3D(FVector(0.2f, 3.f, 5.f));
	TestNull(TEXT("A wall hides the enemy from the lock"), Lock->FindAimedEnemy());

	// Out of range.
	Wall->Destroy();
	Lock->MaxRangeCm = 1000.f;
	TestNull(TEXT("Beyond range is not a target"), Lock->FindAimedEnemy());

	Wrapper.DestroyTestWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
