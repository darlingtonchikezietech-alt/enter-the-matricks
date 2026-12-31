#include "Core/Flow/CampaignFlow.h"
#include "Bosses/Base/BossBase.h"
#include "Combat/DefenseComponent.h"
#include "Encounters/EncounterDirector.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "Save/ETMSaveStore.h"
#include "ETM.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/PackageName.h"

// ---------------------------------------------------------------------------------------------
// Player choices
// ---------------------------------------------------------------------------------------------

bool UETMCampaignFlow::StartCampaign()
{
	if (Stage != EETMFlowStage::Title) return false;
	// An older checkpoint stays until this campaign reaches its first one, so a slip on the title loses nothing.
	Resume.Reset();
	Results.Reset();
	BeginTransition(EETMFlowStage::Level, 0);
	return true;
}

int32 UETMCampaignFlow::GetSavedLevel() const
{
	if (!Store || !Store->HasSavedCheckpoint()) return INDEX_NONE;
	const FString& Map = Store->GetSavedCheckpoint().MapName;
	return LevelMaps.IndexOfByPredicate([&Map](const FString& Path) { return FPackageName::GetShortName(Path) == Map; });
}

bool UETMCampaignFlow::ResumeCampaign()
{
	const int32 SavedLevel = GetSavedLevel();
	if (Stage != EETMFlowStage::Title || SavedLevel == INDEX_NONE) return false;
	Resume = Store->GetSavedCheckpoint();
	Results = Resume->Finished;
	UE_LOG(LogETM, Display, TEXT("Campaign flow: continuing level %d from '%s'"), SavedLevel + 1, *Resume->Checkpoint.Name.ToString());
	BeginTransition(EETMFlowStage::Level, SavedLevel);
	return true;
}

bool UETMCampaignFlow::StartPractice()
{
	if (Stage != EETMFlowStage::Title) return false;
	BeginTransition(EETMFlowStage::Practice, 0);
	return true;
}

bool UETMCampaignFlow::Continue()
{
	if (Stage != EETMFlowStage::LevelResults) return false;
	// Between missions, maintenance equipment relocates the rig during a brief fade (bible section 3).
	BeginTransition(EETMFlowStage::Level, LevelIndex + 1);
	return true;
}

bool UETMCampaignFlow::SkipEnding()
{
	if (Stage != EETMFlowStage::Ending) return false;
	EndingRemaining = 0.f;
	SetStage(EETMFlowStage::CampaignResults);
	return true;
}

bool UETMCampaignFlow::ReturnToTitle()
{
	if (!CanReturnToTitle()) return false;
	BeginTransition(EETMFlowStage::Title, 0);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Transitions
// ---------------------------------------------------------------------------------------------

void UETMCampaignFlow::SetStage(EETMFlowStage NewStage)
{
	if (NewStage == Stage) return;
	Stage = NewStage;
	if (Stage == EETMFlowStage::Ending) EndingRemaining = EndingSeconds;
	UE_LOG(LogETM, Display, TEXT("Campaign flow: stage %d, level %d"), static_cast<int32>(Stage), LevelIndex);
	OnStageChanged.Broadcast(Stage, LevelIndex);
}

void UETMCampaignFlow::BeginTransition(EETMFlowStage Target, int32 TargetLevel)
{
	StopTracking();
	TransitionTarget = Target;
	TransitionLevel = FMath::Clamp(TargetLevel, 0, ETMFlow::LevelCount - 1);
	Fade = EFade::Out;
	SetStage(EETMFlowStage::Transition);
}

FString UETMCampaignFlow::MapFor(EETMFlowStage Target, int32 TargetLevel) const
{
	switch (Target)
	{
	case EETMFlowStage::Level: return LevelMaps.IsValidIndex(TargetLevel) ? LevelMaps[TargetLevel] : TitleMap;
	case EETMFlowStage::Practice: return PracticeMap;
	default: return TitleMap;
	}
}

void UETMCampaignFlow::Tick(float DeltaSeconds)
{
	const float Step = DeltaSeconds / FMath::Max(0.05f, FadeSeconds);
	switch (Fade)
	{
	case EFade::Out:
		FadeAlpha = FMath::Min(1.f, FadeAlpha + Step);
		if (FadeAlpha >= 1.f)
		{
			// Fully black: switch to the target so the next world builds it, then load.
			Fade = EFade::Loading;
			LevelIndex = TransitionLevel;
			const FString Map = MapFor(TransitionTarget, TransitionLevel);
			UE_LOG(LogETM, Display, TEXT("Campaign flow: loading %s"), *Map);
			if (Loader) Loader(Map); else NotifyWorldReady(nullptr);
		}
		break;
	case EFade::In:
		FadeAlpha = FMath::Max(0.f, FadeAlpha - Step);
		if (FadeAlpha <= 0.f) Fade = EFade::None;
		break;
	default:
		break;
	}

	if (Stage == EETMFlowStage::Ending && EndingRemaining > 0.f)
	{
		EndingRemaining = FMath::Max(0.f, EndingRemaining - DeltaSeconds);
		if (EndingRemaining <= 0.f) SetStage(EETMFlowStage::CampaignResults);
	}
}

void UETMCampaignFlow::NotifyWorldReady(UWorld* World)
{
	if (Fade != EFade::Loading) return;
	Fade = EFade::In;
	SetStage(TransitionTarget);
}

// ---------------------------------------------------------------------------------------------
// Levels and results
// ---------------------------------------------------------------------------------------------

void UETMCampaignFlow::BeginLevel(UWorld* World, AXRSeatedRigPawn* Rig)
{
	StopTracking();
	Run = FETMMissionResult();
	Run.Level = ETMFlow::LevelId(LevelIndex);
	Run.Difficulty = GetDifficulty();
	if (Resume.IsSet())
	{
		// Continued after closing the game: still one run, with its shots, retries and time so far.
		if (Resume->Run.Level == Run.Level)
		{
			Run = Resume->Run;
			Run.Difficulty = FMath::Min(Run.Difficulty, GetDifficulty());
		}
		Resume.Reset();
	}
	if (Store) Store->OnSettingsChanged.AddUniqueDynamic(this, &UETMCampaignFlow::HandleSettingsChanged);
	DescribeRunTo(Store);
	RunWorld = World;
	RunRig = Rig;
	HandleCheckpoint(FMissionCheckpoint()); // the level starts from one
	RunStartTime = (World ? World->GetTimeSeconds() : 0.0) - Run.DurationSeconds;
	bTracking = true;
	if (Rig)
	{
		if (Rig->LeftCannon) Rig->LeftCannon->OnFired.AddUniqueDynamic(this, &UETMCampaignFlow::HandleShot);
		if (Rig->RightCannon) Rig->RightCannon->OnFired.AddUniqueDynamic(this, &UETMCampaignFlow::HandleShot);
		if (Rig->Defense) Rig->Defense->OnBraceAbsorbedDamage.AddUniqueDynamic(this, &UETMCampaignFlow::HandleBraceAbsorbed);
	}
	if (World)
	{
		for (TActorIterator<AEncounterDirector> It(World); It; ++It) It->OnEnemySpawned.AddUniqueDynamic(this, &UETMCampaignFlow::HandleEnemySpawned);
		for (TActorIterator<ABossBase> It(World); It; ++It) HandleEnemySpawned(*It, 0, 0); // placed before the level starts
	}
	if (UMissionStateSubsystem* Mission = World ? World->GetSubsystem<UMissionStateSubsystem>() : nullptr)
	{
		Mission->OnRetryStarted.AddUniqueDynamic(this, &UETMCampaignFlow::HandleRetry);
		Mission->OnCheckpointRecorded.AddUniqueDynamic(this, &UETMCampaignFlow::HandleCheckpoint);
		RunMission = Mission;
	}
}

FETMMissionResult UETMCampaignFlow::GetCurrentRun() const
{
	FETMMissionResult Out = Run;
	if (bTracking && RunWorld.IsValid()) Out.DurationSeconds = static_cast<float>(RunWorld->GetTimeSeconds() - RunStartTime);
	return Out;
}

bool UETMCampaignFlow::NotifyLevelComplete(UWorld* World)
{
	if (Stage != EETMFlowStage::Level) return false;
	FETMMissionResult Result = GetCurrentRun();
	Result.bCompleted = true;
	Result.When = FDateTime::Now();
	Result.Score = ETMFlow::ComputeScore(Result);
	StopTracking();
	if (Results.Num() <= LevelIndex) Results.SetNum(LevelIndex + 1);
	Results[LevelIndex] = Result;
	if (Store)
	{
		Store->RecordResult(Result);
		// Closing the game at the results must lead to the next level, not back into this one.
		if (LevelIndex + 1 < ETMFlow::LevelCount && LevelMaps.IsValidIndex(LevelIndex + 1))
		{
			Run = FETMMissionResult();
			DescribeRunTo(Store);
			FMissionCheckpoint Next;
			Next.Name = TEXT("Start");
			Next.bValid = true;
			Store->SaveCheckpoint(Next, FPackageName::GetShortName(LevelMaps[LevelIndex + 1]));
		}
		else Store->ClearCheckpoint();
	}
	UE_LOG(LogETM, Display, TEXT("Level %d complete in %s, accuracy %.0f%%, score %d"), LevelIndex + 1,
		*ETMFlow::FormatTime(Result.DurationSeconds), Result.GetAccuracy() * 100.f, Result.Score);

	// Level 1: brief results, then the relocation fade. Level 2: the ending, then the campaign results.
	SetStage(LevelIndex + 1 < ETMFlow::LevelCount ? EETMFlowStage::LevelResults : EETMFlowStage::Ending);
	return true;
}

void UETMCampaignFlow::DescribeRunTo(UETMSaveStore* To)
{
	if (!To) return;
	To->DescribeRun = [WeakThis = TWeakObjectPtr<UETMCampaignFlow>(this)](FETMSavedCheckpoint& Saved)
	{
		if (!WeakThis.IsValid()) return;
		if (WeakThis->bTracking) Saved.MapName = FPackageName::GetShortName(WeakThis->MapFor(EETMFlowStage::Level, WeakThis->LevelIndex));
		Saved.Run = WeakThis->GetCurrentRun();
		Saved.Finished = WeakThis->Results;
		Saved.Finished.SetNum(FMath::Min(Saved.Finished.Num(), WeakThis->bTracking ? WeakThis->LevelIndex : WeakThis->LevelIndex + 1));
	};
}

int32 UETMCampaignFlow::GetCampaignScore() const
{
	int32 Total = 0;
	for (const FETMMissionResult& R : Results) Total += R.Score;
	return Total;
}

void UETMCampaignFlow::StopTracking()
{
	if (!bTracking) return;
	bTracking = false;
	if (Store) Store->OnSettingsChanged.RemoveAll(this);
	if (AXRSeatedRigPawn* Rig = RunRig.Get())
	{
		if (Rig->LeftCannon) Rig->LeftCannon->OnFired.RemoveAll(this);
		if (Rig->RightCannon) Rig->RightCannon->OnFired.RemoveAll(this);
		if (Rig->Defense) Rig->Defense->OnBraceAbsorbedDamage.RemoveAll(this);
	}
	if (UMissionStateSubsystem* Mission = RunMission.Get())
	{
		Mission->OnRetryStarted.RemoveAll(this);
		Mission->OnCheckpointRecorded.RemoveAll(this);
	}
	RunRig.Reset();
	RunMission.Reset();
}

void UETMCampaignFlow::HandleShot(const FCannonShot& Shot)
{
	if (RunMission.IsValid() && RunMission->GetState() == EMissionState::Failed) return; // aimed at the failure panel's buttons
	++Run.ShotsFired;
	if (Shot.bHit && Shot.Damage > 0.f) ++Run.ShotsHit;
	if (Shot.bHit && Shot.bWeakPoint && Shot.Damage > 0.f) ++Run.WeakPointHits;
}

void UETMCampaignFlow::HandleBraceAbsorbed(float Absorbed, float Passed)
{
	Run.DamagePrevented += FMath::Max(0.f, Absorbed);
}

void UETMCampaignFlow::HandleEnemySpawned(AEnemyBase* Enemy, int32 PhaseIndex, int32 GroupIndex)
{
	if (Enemy && Enemy->bInterruptsScore) Enemy->OnAttackInterrupted.AddUniqueDynamic(this, &UETMCampaignFlow::HandleAttackInterrupted);
}

void UETMCampaignFlow::HandleAttackInterrupted(AEnemyBase* Enemy, float PreventedDamage)
{
	// P-30: the damage of an attack stopped before it landed. Enemies stay bound in the pool, so check the run.
	if (bTracking) Run.DamagePrevented += FMath::Max(0.f, PreventedDamage);
}

EETMDifficulty UETMCampaignFlow::GetDifficulty() const
{
	if (DifficultyOverride.IsSet()) return DifficultyOverride.GetValue();
	return Store ? Store->GetSettings().Difficulty : EETMDifficulty::Standard;
}

void UETMCampaignFlow::HandleSettingsChanged(const FETMSettings& Settings)
{
	Run.Difficulty = FMath::Min(Run.Difficulty, Settings.Difficulty);
}

void UETMCampaignFlow::HandleCheckpoint(const FMissionCheckpoint& Checkpoint)
{
	WeakPointHitsAtCheckpoint = Run.WeakPointHits;
	DamagePreventedAtCheckpoint = Run.DamagePrevented;
}

void UETMCampaignFlow::HandleRetry(const FMissionCheckpoint& Checkpoint)
{
	++Run.Retries;
	// The lost attempt still counts for accuracy and time, but its points go.
	Run.WeakPointHits = WeakPointHitsAtCheckpoint;
	Run.DamagePrevented = DamagePreventedAtCheckpoint;
	// Saved at once, so closing the game does not wipe a retry from the score.
	if (Store && Store->HasSavedCheckpoint()) Store->SaveCheckpoint(Checkpoint, Store->GetSavedCheckpoint().MapName);
}
