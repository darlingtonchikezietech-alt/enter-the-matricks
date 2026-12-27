// Automation test: a draining Siphon can be seen and shot from the rig in both arenas (T-0069).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Enemies.Archetypes.Siphon; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Enemies/Archetypes/Siphon.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "Weapons/CannonComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMSiphonLatchInViewTest, "ETM.Enemies.Archetypes.Siphon.LatchesInView",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FETMSiphonLatchInViewTest::RunTest(const FString&)
{
	const float Dt = 1.f / 72.f;
	// The equipment boxes of make_l1_greybox.py and make_l2_greybox.py, centred on the objective at (350, 0).
	const FVector Boxes[] = { FVector(160.f, 220.f, 90.f), FVector(180.f, 240.f, 90.f) };
	for (const FVector& Box : Boxes)
	{
		for (const float LaneYaw : { -45.f, 0.f, 45.f })
		{
			const FString Case = FString::Printf(TEXT("box %.0f, lane %.0f: "), Box.X, LaneYaw);
			FTestWorldWrapper Wrapper;
			Wrapper.CreateTestWorld(EWorldType::Game);
			Wrapper.BeginPlayInTestWorld();
			UWorld* World = Wrapper.GetTestWorld();
			const auto Cube = [World](const FVector& At, const FVector& Size)
			{
				AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator);
				Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
				Actor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
				Actor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
				Actor->SetActorScale3D(Size / 100.f);
			};
			Cube(FVector(0.f, 0.f, -5.f), FVector(8000.f, 8000.f, 10.f));
			Cube(FVector(350.f, 0.f, Box.Z / 2.f), Box);

			AMissionObjective* Objective = World->SpawnActor<AMissionObjective>(FVector(350.f, 0.f, 0.f), FRotator::ZeroRotator);
			World->GetSubsystem<UMissionStateSubsystem>()->RegisterObjective(Objective);
			AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
			const FVector Start = FRotator(0.f, LaneYaw, 0.f).Vector() * 2000.f;
			ASiphon* Siphon = World->SpawnActor<ASiphon>(Start, FRotator::ZeroRotator);
			Siphon->Activate(FTransform(Start));
			for (float T = 0.f; T < 20.f && !Siphon->IsDraining(); T += Dt) Siphon->SimulateStep(Dt);
			TestTrue(Case + TEXT("latched"), Siphon->IsDraining());

			// Seen: nothing between the seated eye and the body.
			const FVector Body = Siphon->Body->GetComponentLocation();
			const FVector Eye = Rig->GetActorTransform().TransformPosition(Rig->DesignEyeLocation);
			FHitResult Hit;
			FCollisionQueryParams Params;
			Params.AddIgnoredActor(Rig);
			World->LineTraceSingleByChannel(Hit, Eye, Body, ECC_Visibility, Params);
			TestTrue(Case + TEXT("visible from the seat"), Hit.GetActor() == Siphon);

			// Shot: each cannon's real barrel line, rig frame and aim limits included, ends on the body.
			for (UCannonComponent* Cannon : { Rig->LeftCannon.Get(), Rig->RightCannon.Get() })
			{
				for (int32 i = 0; i < 3; ++i) // the muzzle moves as the cannon turns, so aim again from where it ended up
				{
					Cannon->SetAimDirection((Body - Cannon->GetMuzzleLocation()).GetSafeNormal());
					Cannon->AdvanceCannon(1.f);
				}
				FVector Impact;
				Cannon->GetBarrelImpactPoint(Impact);
				TestTrue(FString::Printf(TEXT("%s%s can hit it (%.0f cm off)"), *Case, *Cannon->GetName(), FVector::Dist(Impact, Body)), FVector::Dist(Impact, Body) < 55.f);
			}
			Wrapper.DestroyTestWorld(false);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
