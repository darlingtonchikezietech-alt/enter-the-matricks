// Continuing a saved campaign, and the failure panel (T-0083). Each "session" below stands for one start of the game.
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Core.Continue; Quit" -unattended -nullrdr
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Bosses/Base/BossBase.h"
#include "Combat/IntegrityComponent.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/ETMMenuPanel.h"
#include "Core/Game/ETMSandboxGameMode.h"
#include "Encounters/EncounterDirector.h"
#include "Encounters/Level1Breach.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "Save/ETMSaveStore.h"
#include "Weapons/CannonComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	const EAutomationTestFlags ETMContinueTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	const float Dt = 1.f / 72.f;
	const TCHAR* ContinueSlot = TEXT("ETMTest_Continue");

	void DeleteSlots()
	{
		for (const TCHAR* Suffix : { TEXT("_Settings"), TEXT("_Progress"), TEXT("_Results") })
		{
			UGameplayStatics::DeleteGameInSlot(FString(ContinueSlot) + Suffix, 0);
			UGameplayStatics::DeleteGameInSlot(FString(ContinueSlot) + Suffix + TEXT("_bak"), 0);
		}
	}

	/** One start of the game: a store read from disk and a fresh flow on the title. */
	struct FSession
	{
		TStrongObjectPtr<UETMSaveStore> Store{ NewObject<UETMSaveStore>() };
		TStrongObjectPtr<UETMCampaignFlow> Flow{ NewObject<UETMCampaignFlow>() };

		FSession()
		{
			Store->SettingsSlot = FString(ContinueSlot) + TEXT("_Settings");
			Store->ProgressSlot = FString(ContinueSlot) + TEXT("_Progress");
			Store->ResultsSlot = FString(ContinueSlot) + TEXT("_Results");
			Store->bAsyncWrites = false;
			Store->LoadAll();
			Flow->LevelMaps = { TEXT("/Game/L1"), TEXT("/Game/L2") };
			Flow->Store = Store.Get();
			UETMCampaignFlow* F = Flow.Get();
			Flow->Loader = [F](const FString&) { F->NotifyWorldReady(nullptr); };
		}
		void Fade() { for (float T = 0.f; T < 2.f; T += Dt) Flow->Tick(Dt); }
	};

	/** The world a stage is played in. The save is connected after it is built, as the save subsystem does. */
	struct FStageWorld
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AETMSandboxGameMode* Mode = nullptr;
		AXRSeatedRigPawn* Rig = nullptr;
		UMissionStateSubsystem* Mission = nullptr;
		AEncounterDirector* Director = nullptr;

		explicit FStageWorld(FSession& S)
		{
			Wrapper.CreateTestWorld(EWorldType::Game);
			Wrapper.BeginPlayInTestWorld();
			World = Wrapper.GetTestWorld();
			Mode = World->GetAuthGameMode<AETMSandboxGameMode>();
			Mission = World->GetSubsystem<UMissionStateSubsystem>();
			Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector::ZeroVector, FRotator::ZeroRotator);
			Mission->RegisterRig(Rig->RigIntegrity, Rig->Defense);
			Mode->SetFlow(S.Flow.Get());
			Mode->BuildSandbox();
			Director = Mode->GetSandboxDirector();
			S.Store->BindToMission(Mission);
		}
		~FStageWorld() { Wrapper.DestroyTestWorld(true); }
		void Step(float Seconds) { for (float T = 0.f; T < Seconds; T += Dt) Wrapper.TickTestWorld(Dt); }
		bool Press(const TCHAR* Id)
		{
			Step(1.f);
			const bool bPressed = Mode->GetPanel() && Mode->GetPanel()->Press(Id);
			Step(0.05f);
			return bPressed;
		}
		/** Aims a cannon at a button and fires it, as the player does. */
		bool Shoot(const TCHAR* Id)
		{
			Step(1.f);
			UBoxComponent* Box = Mode->GetPanel() ? Mode->GetPanel()->GetButtonBox(Id) : nullptr;
			if (!Box) return false;
			UCannonComponent* Cannon = Rig->RightCannon;
			Rig->SetAimOverride(false, Box->GetComponentLocation() - Cannon->GetComponentLocation());
			Step(1.f);
			const int32 Before = Cannon->GetShotsFired();
			Cannon->SetTriggerHeld(true);
			Step(0.05f);
			Cannon->SetTriggerHeld(false);
			Rig->SetAimOverride(false, FVector::ZeroVector);
			return Cannon->GetShotsFired() > Before;
		}
		void PlayTo(int32 Phase)
		{
			if (Mode->GetLevel1() && Director->GetPhaseIndex() == 0) Director->CompletePhase(); // the weapons check; a wave ends by being cleared
			for (float T = 0.f; T < 400.f && Director->GetPhaseIndex() < Phase; T += Dt)
			{
				Wrapper.TickTestWorld(Dt);
				for (AEnemyBase* Enemy : Director->GetLiveEnemies()) Enemy->Kill();
			}
		}
		int32 BossPhase() const { return Director->Phases.IndexOfByPredicate([](const FEncounterPhase& P) { return P.bBossPhase; }); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMContinueTest, "ETM.Core.Continue.AcrossRestarts", ETMContinueTestFlags)
bool FETMContinueTest::RunTest(const FString&)
{
	DeleteSlots();
	FETMMissionResult AtBoss;

	// --- Session 1: no save, so no CONTINUE. Play to the boss, miss a few shots, lose once, then the game closes. ---
	{
		FSession S;
		{
			FStageWorld W(S);
			TestEqual(TEXT("Nothing saved: three buttons"), W.Mode->GetPanel()->GetButtonIds(), TArray<FName>{ TEXT("Start"), TEXT("Practice"), TEXT("Settings") });
			TestFalse(TEXT("Nothing to continue"), S.Flow->ResumeCampaign());
			TestTrue(TEXT("START"), W.Press(TEXT("Start")));
		}
		S.Fade();
		FStageWorld W(S);
		if (!TestNotNull(TEXT("A level is running"), W.Director) || !TestTrue(TEXT("It has a boss"), W.Mode->GetBoss() != nullptr)) return false;
		W.PlayTo(1);
		for (int32 i = 0; i < 4; ++i) W.Rig->LeftCannon->OnFired.Broadcast(FCannonShot());
		W.PlayTo(W.BossPhase());
		TestEqual(TEXT("Reached the boss"), W.Director->GetPhaseIndex(), W.BossPhase());
		TestTrue(TEXT("Boss checkpoint on disk"), FSession().Store->GetSavedCheckpoint().Checkpoint.bBossCheckpoint);

		// Lose: the panel says why, and waits.
		W.Rig->RigIntegrity->ApplyIntegrityDamage(10000.f);
		W.Step(W.Mode->FailurePanelSeconds + 10.f);
		TestEqual(TEXT("Waits for the player"), W.Mission->GetState(), EMissionState::Failed);
		if (!TestNotNull(TEXT("Failure panel"), W.Mode->GetPanel())) return false;
		TestEqual(TEXT("Says what was lost"), W.Mode->GetPanel()->GetTitleString(), FString(TEXT("RIG-6 DESTROYED")));
		TestTrue(TEXT("Says where a retry starts"), W.Mode->GetPanel()->GetBodyString().Contains(TEXT("the boss")));
		TestEqual(TEXT("RETRY and MAIN MENU"), W.Mode->GetPanel()->GetButtonIds(), TArray<FName>{ TEXT("Retry"), TEXT("Title") });
		TestFalse(TEXT("Nothing stands in front of it"), W.Mode->GetBoss()->IsActive());
		TestTrue(TEXT("Shooting RETRY, with the rig destroyed"), W.Shoot(TEXT("Retry")));
		W.Step(0.1f);
		TestEqual(TEXT("Playing again"), W.Mission->GetState(), EMissionState::Running);
		TestTrue(TEXT("At the boss"), W.Director->GetPhaseIndex() == W.BossPhase() && W.Mode->GetBoss()->IsActive());
		TestNull(TEXT("The panel is gone"), W.Mode->GetPanel());
		AtBoss = S.Flow->GetCurrentRun();
		TestEqual(TEXT("One retry"), AtBoss.Retries, 1);
	}

	// --- Session 2: CONTINUE goes back to the boss with the same run. MAIN MENU after losing keeps it. ---
	{
		FSession S;
		{
			FStageWorld W(S);
			AETMMenuPanel* Panel = W.Mode->GetPanel();
			TestEqual(TEXT("Four buttons"), Panel->GetButtonIds(), TArray<FName>{ TEXT("Resume"), TEXT("Start"), TEXT("Practice"), TEXT("Settings") });
			TestTrue(TEXT("Says where"), Panel->GetBodyString().Contains(TEXT("Level 1, the boss")));
			for (const FName Id : Panel->GetButtonIds())
			{
				for (UCannonComponent* Cannon : { W.Rig->LeftCannon.Get(), W.Rig->RightCannon.Get() })
				{
					const FRotator Aim = (Panel->GetButtonBox(Id)->GetComponentLocation() - Cannon->GetComponentLocation()).Rotation();
					TestTrue(FString::Printf(TEXT("%s reachable (pitch %.1f, yaw %.1f)"), *Id.ToString(), Aim.Pitch, Aim.Yaw),
						Aim.Pitch > -25.f && Aim.Pitch < 40.f && FMath::Abs(Aim.Yaw) < 60.f);
				}
			}
			TestTrue(TEXT("CONTINUE"), W.Press(TEXT("Resume")));
		}
		S.Fade();
		FStageWorld W(S);
		if (!TestNotNull(TEXT("A level is running"), W.Director) || !TestTrue(TEXT("It has a boss"), W.Mode->GetBoss() != nullptr)) return false;
		TestEqual(TEXT("Straight to the boss"), W.Director->GetPhaseIndex(), W.BossPhase());
		TestTrue(TEXT("The boss is in play"), W.Mode->GetBoss() && W.Mode->GetBoss()->IsActive());
		TestEqual(TEXT("Rig at full health for it"), W.Rig->RigIntegrity->GetCurrent(), W.Rig->RigIntegrity->GetMax());
		const FETMMissionResult Run = S.Flow->GetCurrentRun();
		TestEqual(TEXT("Same run: shots"), Run.ShotsFired, 4);
		TestEqual(TEXT("Same run: retries"), Run.Retries, 1);
		TestTrue(FString::Printf(TEXT("Same run: time (%.1f of %.1f s)"), Run.DurationSeconds, AtBoss.DurationSeconds), Run.DurationSeconds > 10.f && Run.DurationSeconds <= AtBoss.DurationSeconds + 0.1f);

		W.Mode->GetSandboxObjective()->Integrity->ApplyIntegrityDamage(10000.f);
		W.Step(W.Mode->FailurePanelSeconds + 0.1f);
		TestTrue(TEXT("The other way to lose"), W.Mode->GetPanel() && W.Mode->GetPanel()->GetTitleString() == TEXT("EVACUATION LINE LOST"));
		TestTrue(TEXT("Shooting MAIN MENU"), W.Shoot(TEXT("Title")));
		W.Step(0.1f);
		S.Fade();
		TestEqual(TEXT("On the title"), S.Flow->GetStage(), EETMFlowStage::Title);
		TestTrue(TEXT("Can still continue"), S.Flow->CanResumeCampaign());
	}

	// --- Session 3: finish Level 1, and close the game at the results. ---
	{
		FSession S;
		TestTrue(TEXT("Continue"), S.Flow->ResumeCampaign());
		S.Fade();
		FStageWorld W(S);
		if (!TestNotNull(TEXT("A level is running"), W.Director) || !TestTrue(TEXT("It has a boss"), W.Mode->GetBoss() != nullptr)) return false;
		W.Director->OnEncounterComplete.Broadcast();
		TestEqual(TEXT("Results"), S.Flow->GetStage(), EETMFlowStage::LevelResults);
	}

	// --- Session 4: CONTINUE leads to the start of Level 2. Its first checkpoint keeps Level 1's result. ---
	{
		FSession S;
		TestEqual(TEXT("Level 2 is next"), S.Flow->GetSavedLevel(), 1);
		TestTrue(TEXT("Continue"), S.Flow->ResumeCampaign());
		S.Fade();
		FStageWorld W(S);
		if (!TestNotNull(TEXT("A level is running"), W.Director) || !TestTrue(TEXT("It has a boss"), W.Mode->GetBoss() != nullptr)) return false;
		TestEqual(TEXT("From its beginning"), W.Director->GetPhaseIndex(), 0);
		TestEqual(TEXT("A new run"), S.Flow->GetCurrentRun().ShotsFired, 0);
		TestEqual(TEXT("Level 1's shots kept"), S.Flow->GetLevelResult(0).ShotsFired, 4);
		TestTrue(TEXT("Level 1's score kept"), S.Flow->GetCampaignScore() > 0);
		W.PlayTo(W.BossPhase());
		TestEqual(TEXT("At the Conductor"), W.Director->GetPhaseIndex(), W.BossPhase());
	}

	// --- Session 5: finish the campaign. Nothing is left to continue, and both results are in. ---
	{
		FSession S;
		TestTrue(TEXT("Continue"), S.Flow->ResumeCampaign());
		S.Fade();
		FStageWorld W(S);
		if (!TestNotNull(TEXT("A level is running"), W.Director) || !TestTrue(TEXT("It has a boss"), W.Mode->GetBoss() != nullptr)) return false;
		TestEqual(TEXT("At the Conductor again"), W.Director->GetPhaseIndex(), W.BossPhase());
		W.Director->OnEncounterComplete.Broadcast();
		TestEqual(TEXT("The ending"), S.Flow->GetStage(), EETMFlowStage::Ending);
		TestTrue(TEXT("Both levels scored"), S.Flow->GetLevelResult(0).bCompleted && S.Flow->GetLevelResult(1).bCompleted);
	}
	TestFalse(TEXT("Nothing left to continue"), FSession().Flow->CanResumeCampaign());
	DeleteSlots();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMContinueSafetyTest, "ETM.Core.Continue.NewCampaignAndOldSaves", ETMContinueTestFlags)
bool FETMContinueSafetyTest::RunTest(const FString&)
{
	DeleteSlots();
	FMissionCheckpoint Midpoint;
	Midpoint.Name = TEXT("Midpoint");
	Midpoint.PhaseIndex = 4;
	Midpoint.RigIntegrity = 200.f;
	Midpoint.ObjectiveIntegrity = 300.f;
	Midpoint.bValid = true;
	{
		FSession S;
		S.Store->SaveCheckpoint(Midpoint, TEXT("L1"));
		S.Flow->StartCampaign();
		S.Fade();
		FStageWorld W(S);
		if (!TestNotNull(TEXT("A level is running"), W.Director) || !TestTrue(TEXT("It has a boss"), W.Mode->GetBoss() != nullptr)) return false;
		TestEqual(TEXT("A new campaign starts at the beginning"), W.Director->GetPhaseIndex(), 0);
		TestEqual(TEXT("The old save is safe until the first checkpoint"), FSession().Store->GetSavedCheckpoint().Checkpoint.Name, FName(TEXT("Midpoint")));
		W.PlayTo(1);
		TestEqual(TEXT("Then it is replaced"), FSession().Store->GetSavedCheckpoint().Checkpoint.Name, FName(TEXT("Start")));
	}

	// A checkpoint from a build whose schedule was different: the level starts from its beginning, at full health.
	AddExpectedError(TEXT("does not match this level"), EAutomationExpectedErrorFlags::Contains, 2);
	for (const int32 WrongPhase : { 2, 99 })
	{
		FSession S;
		Midpoint.PhaseIndex = WrongPhase;
		S.Store->SaveCheckpoint(Midpoint, TEXT("L1"));
		TestTrue(TEXT("Continue"), S.Flow->ResumeCampaign());
		S.Fade();
		FStageWorld W(S);
		if (!TestNotNull(TEXT("A level is running"), W.Director) || !TestTrue(TEXT("It has a boss"), W.Mode->GetBoss() != nullptr)) return false;
		TestEqual(TEXT("From the beginning"), W.Director->GetPhaseIndex(), 0);
		TestEqual(TEXT("At full health"), W.Rig->RigIntegrity->GetCurrent(), W.Rig->RigIntegrity->GetMax());
	}

	// A checkpoint in a map that is not a campaign level offers nothing.
	{
		FSession S;
		S.Store->SaveCheckpoint(Midpoint, TEXT("Entry"));
		TestFalse(TEXT("Not a level"), S.Flow->CanResumeCampaign());
	}
	DeleteSlots();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
