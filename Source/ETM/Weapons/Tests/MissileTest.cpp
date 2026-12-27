// Automation tests for the guided missile (P-35, T-0062): pod reload, homing turn, splash falloff, and real
// missiles in a test world (straight flight, homing on a lock, direct and splash damage, range limit, no damage
// to the rig or the objective).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Weapons.Missile; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Weapons/MissileModel.h"
#include "Weapons/ETMMissile.h"
#include "Weapons/MissilePodComponent.h"
#include "Weapons/MissileLockComponent.h"
#include "Weapons/CannonComponent.h"
#include "Enemies/Archetypes/Shardling.h"
#include "Objectives/MissionObjective.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Tests/AutomationCommon.h"

namespace
{
	const EAutomationTestFlags ETMMissileTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	const float MissileFrame = 1.f / 72.f;

	/** A rig stand-in: a cannon at the origin pointing down +X inside a blocking box, with a lock and a pod. */
	struct FMissileRig
	{
		AActor* Rig = nullptr;
		UCannonComponent* Cannon = nullptr;
		UMissileLockComponent* Lock = nullptr;
		UMissilePodComponent* Pod = nullptr;

		explicit FMissileRig(UWorld* World)
		{
			Rig = World->SpawnActor<AActor>();
			UBoxComponent* Frame = NewObject<UBoxComponent>(Rig);
			Frame->SetBoxExtent(FVector(150.f)); // encloses the muzzle and the launch point
			Frame->SetCollisionProfileName(TEXT("BlockAll"));
			Rig->SetRootComponent(Frame);
			Frame->RegisterComponent();
			Cannon = NewObject<UCannonComponent>(Rig);
			Cannon->SetupAttachment(Frame);
			Cannon->RegisterComponent();
			Lock = NewObject<UMissileLockComponent>(Rig);
			Lock->SetCannon(Cannon);
			Lock->RegisterComponent();
			Pod = NewObject<UMissilePodComponent>(Rig);
			Pod->SetCannon(Cannon);
			Pod->SetLock(Lock);
			Pod->RegisterComponent();
		}

		void Aim(const FVector& Direction) const
		{
			Cannon->SetAimDirection(Direction);
			Cannon->AdvanceCannon(1.f);
		}
	};

	AShardling* SpawnTough(UWorld* World, const FVector& At, float Health = 2000.f)
	{
		AShardling* Enemy = World->SpawnActor<AShardling>(At, FRotator::ZeroRotator);
		Enemy->MaxHealth = Health;
		Enemy->Activate(FTransform(FRotator(0.f, 180.f, 0.f), At));
		return Enemy;
	}

	/** A slab of blocking floor whose top is at TopZ. */
	void SpawnFloor(UWorld* World, const FVector& Centre, const FVector& HalfSize, float TopZ)
	{
		AActor* Floor = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Floor);
		Box->SetBoxExtent(HalfSize);
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		Floor->SetRootComponent(Box);
		Box->RegisterComponent();
		Floor->SetActorLocation(FVector(Centre.X, Centre.Y, TopZ - HalfSize.Z));
	}

	FVector CentreOf(const AActor* Actor) { return Actor->GetComponentsBoundingBox(false).GetCenter(); }

	/** Flies the missile until it detonates or Seconds pass. */
	void Fly(AETMMissile* Missile, float Seconds)
	{
		for (float T = 0.f; T < Seconds && !Missile->HasDetonated(); T += MissileFrame) Missile->AdvanceFlight(MissileFrame);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMMissileRulesTest, "ETM.Weapons.Missile.Rules", ETMMissileTestFlags)
bool FETMMissileRulesTest::RunTest(const FString&)
{
	// Pod: 5 missiles. Run empty, nothing comes back until all five do, 5 s later (T-0076).
	ETMMissile::FPod Pod;
	for (int32 Shot = 1; Shot <= 5; ++Shot) TestTrue(FString::Printf(TEXT("Shot %d of 5 fires"), Shot), Pod.TryFire());
	TestFalse(TEXT("Empty pod cannot fire"), Pod.TryFire());
	for (int i = 0; i < 9 * 36; ++i) Pod.Step(MissileFrame);
	TestEqual(TEXT("Nothing back after 4.5 s"), Pod.Count, 0);
	TestTrue(TEXT("Reload progress shows"), Pod.GetReloadProgress() > 0.8f);
	for (int i = 0; i < 36 + 2; ++i) Pod.Step(MissileFrame);
	TestEqual(TEXT("All five back together after 5 s"), Pod.Count, 5);

	// With some left the pod is full 4 s after the last shot; every shot restarts the wait (T-0076).
	Pod.TryFire();
	Pod.TryFire();
	for (int i = 0; i < 3 * 72; ++i) Pod.Step(MissileFrame);
	Pod.TryFire();
	for (int i = 0; i < 3 * 72; ++i) Pod.Step(MissileFrame);
	TestEqual(TEXT("A shot restarts the wait"), Pod.Count, 2);
	for (int i = 0; i < 72 + 2; ++i) Pod.Step(MissileFrame);
	TestEqual(TEXT("Full 4 s after the last shot"), Pod.Count, 5);
	Pod.TryFire();
	for (int i = 0; i < 3 * 72; ++i) Pod.Step(MissileFrame);
	while (Pod.TryFire()) {}
	TestTrue(TEXT("Emptying starts the full reload from zero"), Pod.GetReloadProgress() == 0.f && Pod.GetReloadDuration() == 5.f);
	for (int i = 0; i < 5 * 72 + 2; ++i) Pod.Step(MissileFrame);
	TestEqual(TEXT("Full again"), Pod.Count, 5);
	for (int i = 0; i < 20 * 72; ++i) Pod.Step(MissileFrame);
	TestEqual(TEXT("Never overfills"), Pod.Count, 5);
	TestEqual(TEXT("No reload progress when full"), Pod.GetReloadProgress(), 0.f);

	// Homing turn is capped per frame.
	const FVector Turned = ETMMissile::SteerToward(FVector::ForwardVector, FVector::RightVector, 150.f, 0.1f);
	TestTrue(TEXT("Turns 15 degrees in 0.1 s at 150 deg/s"), FMath::IsNearlyEqual(FMath::RadiansToDegrees(FMath::Acos(Turned.X)), 15.f, 0.1f));
	TestTrue(TEXT("Turns toward the target side"), Turned.Y > 0.f);
	TestTrue(TEXT("Small corrections land exactly"), ETMMissile::SteerToward(FVector::ForwardVector, FRotator(0.f, 5.f, 0.f).Vector(), 150.f, 0.1f).Equals(FRotator(0.f, 5.f, 0.f).Vector(), 1e-4f));
	TestTrue(TEXT("Target straight behind still turns"), ETMMissile::SteerToward(FVector::ForwardVector, -FVector::ForwardVector, 150.f, 0.1f).X < 0.99f);

	// Splash falls off linearly to zero at 3 m.
	TestEqual(TEXT("Full splash at the centre"), ETMMissile::SplashDamage(120.f, 300.f, 0.f), 120.f);
	TestEqual(TEXT("Half splash at 1.5 m"), ETMMissile::SplashDamage(120.f, 300.f, 150.f), 60.f);
	TestEqual(TEXT("No splash at 3 m"), ETMMissile::SplashDamage(120.f, 300.f, 300.f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMMissileFlightTest, "ETM.Weapons.Missile.Flight", ETMMissileTestFlags)
bool FETMMissileFlightTest::RunTest(const FString&)
{
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	FMissileRig Rig(World);

	// 1. Unlocked: flies straight through the rig's own frame, hits the enemy ahead, 300 direct.
	AShardling* Ahead = SpawnTough(World, FVector(1500.f, 0.f, 0.f));
	Rig.Aim((CentreOf(Ahead) - Rig.Cannon->GetMuzzleLocation()).GetSafeNormal());
	AETMMissile* Straight = Rig.Pod->Fire();
	TestNotNull(TEXT("Pod fires"), Straight);
	if (!Straight) return false;
	TestNull(TEXT("No lock: no target"), Straight->GetTarget());
	TestEqual(TEXT("Pod has four left"), Rig.Pod->GetMissileCount(), 4);
	Fly(Straight, 0.25f);
	TestFalse(TEXT("Still flying after 0.25 s (50 m/s, 15 m away)"), Straight->HasDetonated());
	Fly(Straight, 0.5f);
	TestTrue(TEXT("Detonates on the enemy"), Straight->HasDetonated() && Straight->GetDirectHitActor() == Ahead);
	TestEqual(TEXT("Direct hit does 300"), Ahead->GetHealth(), 1700.f, 0.5f);

	// 2. Locked: aimed 20 degrees left of a target it has locked, the missile curves onto it.
	AShardling* Side = SpawnTough(World, FVector(1400.f, 700.f, 0.f));
	Rig.Aim((CentreOf(Side) - Rig.Cannon->GetMuzzleLocation()).GetSafeNormal());
	for (int i = 0; i < 40; ++i) Rig.Lock->AdvanceLock(MissileFrame);
	TestTrue(TEXT("Lock acquired on the side enemy"), Rig.Lock->GetLockedTarget() == Side);
	const FVector ToSide = (CentreOf(Side) - Rig.Cannon->GetMuzzleLocation()).GetSafeNormal();
	Rig.Aim(ToSide.RotateAngleAxis(-20.f, FVector::UpVector)); // aim away, but within the 0.3 s break time
	AETMMissile* Homing = Rig.Pod->Fire();
	TestTrue(TEXT("Missile carries the lock"), Homing && Homing->GetTarget() == Side);
	if (!Homing) return false;
	Fly(Homing, 1.5f);
	TestTrue(TEXT("Homing missile curves onto its target"), Homing->GetDirectHitActor() == Side);
	for (int32 Shot = 3; Shot <= 5; ++Shot) TestNotNull(TEXT("Shots 3 to 5 fire"), Rig.Pod->Fire());
	TestFalse(TEXT("Pod empty after five"), Rig.Pod->Fire() != nullptr);

	// 3. Range: into empty space it detonates in the air at 60 m.
	Rig.Pod->Refill();
	Rig.Aim(FVector(0.f, -1.f, 0.3f).GetSafeNormal());
	AETMMissile* Far = Rig.Pod->Fire();
	if (!Far) return false;
	Fly(Far, 1.15f);
	TestFalse(TEXT("Still flying at 57 m"), Far->HasDetonated());
	Fly(Far, 0.25f);
	TestTrue(TEXT("Detonates at 60 m"), Far->HasDetonated() && FMath::IsNearlyEqual(Far->GetDistanceTravelled(), 6000.f, 1.f));

	// 4. Reload runs on the pod's own clock.
	for (int i = 0; i < 4 * 72 + 2; ++i) Rig.Pod->AdvanceReload(MissileFrame);
	TestEqual(TEXT("Full again after 4 s"), Rig.Pod->GetMissileCount(), 5);

	Wrapper.DestroyTestWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMMissileSplashTest, "ETM.Weapons.Missile.Splash", ETMMissileTestFlags)
bool FETMMissileSplashTest::RunTest(const FString&)
{
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	FMissileRig Rig(World);

	// A cluster: the struck enemy, one 1.5 m to its side, one 5 m away; the objective right beside the blast.
	AShardling* Struck = SpawnTough(World, FVector(1500.f, 0.f, 0.f));
	AShardling* Near = SpawnTough(World, FVector(1500.f, 150.f, 0.f));
	AShardling* Far = SpawnTough(World, FVector(1500.f, -500.f, 0.f));
	AMissionObjective* Objective = World->SpawnActor<AMissionObjective>(FVector(1500.f, 0.f, -200.f), FRotator::ZeroRotator);
	const float ObjectiveBefore = Objective ? Objective->GetIntegrityNormalized() : 1.f;

	Rig.Aim((CentreOf(Struck) - Rig.Cannon->GetMuzzleLocation()).GetSafeNormal());
	AETMMissile* Missile = Rig.Pod->Fire();
	if (!Missile) return false;
	Fly(Missile, 2.f);

	TestTrue(TEXT("Struck enemy hit directly"), Missile->GetDirectHitActor() == Struck);
	TestEqual(TEXT("Struck enemy takes 300 only (no splash on top)"), Struck->GetHealth(), 1700.f, 0.5f);
	const float NearLoss = 2000.f - Near->GetHealth();
	TestTrue(TEXT("Neighbour takes splash"), NearLoss > 0.f && NearLoss <= 120.f);
	TestEqual(TEXT("Enemy 5 m away untouched"), Far->GetHealth(), 2000.f);
	if (Objective) TestEqual(TEXT("Objective never damaged"), Objective->GetIntegrityNormalized(), ObjectiveBefore);

	// A blast on the floor next to a weak enemy: splash only, weak points do not double it.
	Rig.Pod->Refill();
	// Close to the rig so the shot comes in steep and lands on the floor about 70 cm short of the enemy.
	AShardling* Lone = SpawnTough(World, FVector(600.f, 600.f, 0.f), 80.f);
	SpawnFloor(World, FVector(600.f, 560.f, 0.f), FVector(150.f, 150.f, 10.f), -50.f);
	Rig.Aim((FVector(600.f, 520.f, -50.f) - Rig.Cannon->GetMuzzleLocation()).GetSafeNormal());
	AETMMissile* Miss = Rig.Pod->Fire();
	if (!Miss) return false;
	Fly(Miss, 3.f);
	TestTrue(TEXT("Near miss detonates without a direct hit"), Miss->HasDetonated() && Miss->GetDirectHitActor() == nullptr);
	TestTrue(TEXT("Near miss still splashes the enemy"), Lone->GetHealth() < 80.f);

	Wrapper.DestroyTestWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
