#include "Platform/SoakPilotSubsystem.h"
#include "Platform/InterruptionSubsystem.h"
#include "Bosses/Base/BossBase.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/CampaignFlowSubsystem.h"
#include "Core/Flow/ETMMenuPanel.h"
#include "Core/Game/ETMSandboxGameMode.h"
#include "Combat/IntegrityComponent.h"
#include "Encounters/EncounterDirector.h"
#include "Encounters/Level1Breach.h"
#include "Enemies/Base/EnemyBase.h"
#include "Input/RigPlayerController.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "Save/ETMSaveStore.h"
#include "Weapons/CannonComponent.h"
#include "ETM.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorldAndArgs GSoakCommand(
	TEXT("ETM.Soak"),
	TEXT("ETM.Soak 1 [Standard|Assisted|Veteran] [Continue] [Lose]: the game plays itself on a loop for performance runs. ETM.Soak 0: stop."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
		UETMSoakPilotSubsystem* Pilot = Instance ? Instance->GetSubsystem<UETMSoakPilotSubsystem>() : nullptr;
		if (!Pilot) return;
		const FString Difficulty = Args.Num() > 1 ? Args[1] : FString();
		Pilot->PilotSettings.Difficulty = Difficulty == TEXT("Assisted") ? EETMDifficulty::Assisted
			: Difficulty == TEXT("Veteran") ? EETMDifficulty::Veteran : EETMDifficulty::Standard;
		Pilot->bOwnSave = Args.Contains(TEXT("Continue"));
		Pilot->bLosing = Args.Contains(TEXT("Lose"));
		Pilot->SetActive(Args.Num() == 0 || Args[0] != TEXT("0"));
	}));
#endif

void UETMSoakPilotSubsystem::Deinitialize()
{
	if (bActive) SetActive(false);
	Super::Deinitialize();
}

void UETMSoakPilotSubsystem::SetActive(bool bInActive)
{
	if (bInActive == bActive) return;
	bActive = bInActive;
	UE_LOG(LogETM, Display, TEXT("Soak pilot: %s"), bActive ? TEXT("on") : TEXT("off"));

	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(World);
	if (bActive)
	{
		StageSeconds = 0.f;
		SettingsWorld.Reset();
		if (Flow)
		{
			SetAsideStore = Flow->Store;
			if (bOwnSave)
			{
				OwnStore = NewObject<UETMSaveStore>(this);
				OwnStore->SettingsSlot = TEXT("ETM_Soak_Settings");
				OwnStore->ProgressSlot = TEXT("ETM_Soak_Progress");
				OwnStore->ResultsSlot = TEXT("ETM_Soak_Results");
				OwnStore->LoadAll();
			}
			Flow->Store = OwnStore; // usually none: the pilot's scores are not the player's
			Flow->DifficultyOverride = PilotSettings.Difficulty;
			LastStage = Flow->GetStage();
		}
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaSeconds)
		{
			UWorld* Now = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
			Advance(Now, UETMCampaignFlowSubsystem::FindFlow(Now), DeltaSeconds);
			return true;
		}));
		return;
	}
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	if (Flow && SetAsideStore) Flow->Store = SetAsideStore;
	if (Flow) Flow->DifficultyOverride.Reset();
	if (SetAsideStore) SetAsideStore->ApplySettings(World);
	SetAsideStore = nullptr;
	if (OwnStore) OwnStore->BindToMission(nullptr);
	OwnStore = nullptr;
	Release(World);
}

void UETMSoakPilotSubsystem::Release(UWorld* World) const
{
	if (!World) return;
	for (TActorIterator<ARigPlayerController> It(World); It; ++It) It->SetInputOverride(TOptional<ETMInput::FRawInput>());
	for (TActorIterator<AXRSeatedRigPawn> It(World); It; ++It)
	{
		It->SetAimOverride(true, FVector::ZeroVector);
		It->SetAimOverride(false, FVector::ZeroVector);
	}
	if (UETMInterruptionSubsystem* Pause = World->GetSubsystem<UETMInterruptionSubsystem>()) Pause->bWatchTracking = true;
}

void UETMSoakPilotSubsystem::Advance(UWorld* World, UETMCampaignFlow* Flow, float DeltaSeconds)
{
	if (!World || !Flow) return;
	if (SettingsWorld != World && World->HasBegunPlay())
	{
		SettingsWorld = World;
		LostPhases.Reset();
		LosingPhase = INDEX_NONE;
		UETMSaveStore::ApplySettingsTo(World, PilotSettings);
		if (SetAsideStore) SetAsideStore->BindToMission(nullptr); // nor are its checkpoints
		if (OwnStore) OwnStore->BindToMission(World->GetSubsystem<UMissionStateSubsystem>());
	}
	if (UETMInterruptionSubsystem* Pause = World->GetSubsystem<UETMInterruptionSubsystem>())
	{
		Pause->bWatchTracking = false; // the controllers are lying on a desk
		if (Pause->HasReason(EETMPauseReason::Menu)) Pause->ResumeFromMenu();
	}
	// A lost level: press RETRY, as a player would.
	AETMSandboxGameMode* Mode = World->GetAuthGameMode<AETMSandboxGameMode>();
	if (Mode && Mode->GetPanel() && LastStage == EETMFlowStage::Level) Mode->GetPanel()->Press(TEXT("Retry"));
	PlayFlow(Flow, DeltaSeconds);
	PlayRig(World, DeltaSeconds);
	if (bLosing) Lose(World, DeltaSeconds);
}

void UETMSoakPilotSubsystem::PlayFlow(UETMCampaignFlow* Flow, float DeltaSeconds)
{
	const EETMFlowStage Stage = Flow->GetStage();
	if (Stage != LastStage)
	{
		if (LastStage == EETMFlowStage::Level && (Stage == EETMFlowStage::LevelResults || Stage == EETMFlowStage::Ending))
		{
			++LevelsFinished;
			UE_LOG(LogETM, Display, TEXT("Soak pilot: %d levels finished"), LevelsFinished);
		}
		LastStage = Stage;
		StageSeconds = 0.f;
	}
	StageSeconds += DeltaSeconds;
	if (StageSeconds < MenuSeconds) return;

	switch (Stage)
	{
	case EETMFlowStage::Title: if (!Flow->ResumeCampaign()) Flow->StartCampaign(); break;
	case EETMFlowStage::LevelResults: Flow->Continue(); break;
	case EETMFlowStage::Ending: Flow->SkipEnding(); break;
	case EETMFlowStage::CampaignResults:
	case EETMFlowStage::Practice: Flow->ReturnToTitle(); break;
	default: break;
	}
}

void UETMSoakPilotSubsystem::Lose(UWorld* World, float DeltaSeconds)
{
	UMissionStateSubsystem* Mission = World->GetSubsystem<UMissionStateSubsystem>();
	TActorIterator<AEncounterDirector> Director(World);
	TActorIterator<AXRSeatedRigPawn> Rig(World);
	if (LastStage != EETMFlowStage::Level || !Mission || !Director || !Rig || Director->GetState() != EEncounterState::Running) return;
	const int32 Phase = Director->GetPhaseIndex();
	if (Phase != LosingPhase)
	{
		LosingPhase = Phase;
		LosingSeconds = 0.f;
	}
	LosingSeconds += DeltaSeconds;
	if (LosingSeconds < LoseAfterSeconds || LostPhases.Contains(Phase)) return;
	LostPhases.Add(Phase);
	LosingPhase = INDEX_NONE;
	UE_LOG(LogETM, Display, TEXT("Soak pilot: losing phase %d (%s) on purpose"), Phase, *Director->Phases[Phase].Name.ToString());
	AMissionObjective* Objective = Mission->GetObjective();
	if (Phase % 2 == 1 && Objective) Objective->Integrity->ApplyIntegrityDamage(1.e6f);
	else Rig->RigIntegrity->ApplyIntegrityDamage(1.e6f);
}

AEnemyBase* UETMSoakPilotSubsystem::PickTarget(const UWorld* World, const UCannonComponent* Cannon)
{
	if (!World || !Cannon) return nullptr;
	const FVector From = Cannon->GetComponentLocation();
	const FVector Aim = Cannon->GetBarrelDirection();
	AEnemyBase* Best = nullptr;
	float BestScore = -2.f;
	for (TActorIterator<AEnemyBase> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (!It->IsThreat()) continue;
		// A boss's shut armour takes nothing, so leave it until something is open.
		const ABossBase* Boss = Cast<ABossBase>(*It);
		if (Boss && !Boss->HasOpenTarget()) continue;
		const float Score = FVector::DotProduct(Aim, (It->GetAimPoint() - From).GetSafeNormal());
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = *It;
		}
	}
	return Best;
}

void UETMSoakPilotSubsystem::PlayRig(UWorld* World, float DeltaSeconds)
{
	TActorIterator<ARigPlayerController> First(World);
	ARigPlayerController* Controller = First ? *First : nullptr;
	AXRSeatedRigPawn* Rig = Controller ? Cast<AXRSeatedRigPawn>(Controller->GetPawn()) : nullptr;
	if (!Rig) return;

	ETMInput::FRawInput Raw;
	const bool bPlaying = LastStage == EETMFlowStage::Level;
	SinceMissile += DeltaSeconds;
	bool bAnyTarget = false;
	TActorIterator<ALevel1Breach> Script(World);
	const ALevel1Breach* Check = bPlaying && Script && Script->IsCheckRunning() ? *Script : nullptr;
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		const bool bLeft = Hand == 0;
		const UCannonComponent* Cannon = bLeft ? Rig->LeftCannon.Get() : Rig->RightCannon.Get();
		const AEnemyBase* Target = bPlaying ? PickTarget(World, Cannon) : nullptr;
		if (Target)
		{
			bAnyTarget = true;
			Rig->SetAimOverride(bLeft, Target->GetAimPoint() - Cannon->GetComponentLocation());
		}
		// Fire in bursts as a careful player does: vent from 85% heat down to 25%.
		const float Heat = Cannon->GetHeatNormalized();
		if (Heat > 0.85f) bVenting[Hand] = true;
		else if (Heat < 0.25f) bVenting[Hand] = false;
		(bLeft ? Raw.LeftTrigger : Raw.RightTrigger) = Target && !bVenting[Hand] ? 1.f : 0.f;
		(bLeft ? Raw.LeftGrip : Raw.RightGrip) = bVenting[Hand] ? 1.f : 0.f;
		if (Check)
		{
			// Level 1's weapons check: hit the target, then vent.
			Rig->SetAimOverride(bLeft, Check->GetCheckTarget(Hand) - Cannon->GetComponentLocation());
			(bLeft ? Raw.LeftTrigger : Raw.RightTrigger) = Check->GetStep(Hand) == EWeaponCheckStep::Fire ? 1.f : 0.f;
			(bLeft ? Raw.LeftGrip : Raw.RightGrip) = Check->GetStep(Hand) == EWeaponCheckStep::Vent ? 1.f : 0.f;
		}
	}
	// A short press of B and Y together now and then.
	if (bAnyTarget && SinceMissile >= MissileInterval) Raw.bLeftSecondary = Raw.bRightSecondary = true;
	if (SinceMissile >= MissileInterval + 0.1f) SinceMissile = 0.f;
	Controller->SetInputOverride(Raw);
}
