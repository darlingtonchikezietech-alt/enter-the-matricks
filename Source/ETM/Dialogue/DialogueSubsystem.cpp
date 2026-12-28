#include "Dialogue/DialogueSubsystem.h"
#include "ETM.h"
#include "Combat/DefenseComponent.h"
#include "Combat/IntegrityComponent.h"
#include "Components/AudioComponent.h"
#include "Components/TextRenderComponent.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/CampaignFlowSubsystem.h"
#include "Encounters/EncounterDirector.h"
#include "Encounters/Level1Breach.h"
#include "Enemies/Archetypes/Bulwark.h"
#include "Enemies/Archetypes/CradleBomber.h"
#include "Enemies/Archetypes/LanceWalker.h"
#include "Enemies/Archetypes/NeedleDrone.h"
#include "Enemies/Archetypes/Siphon.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "Save/ETMSaveStore.h"
#include "Sound/SoundBase.h"
#include "Weapons/CannonComponent.h"
#include "Weapons/MissileLockComponent.h"
#include "Weapons/MissilePodComponent.h"

namespace
{
	constexpr float WatchSeconds = 0.1f;

	const FETMSettings& SettingsFor(const UWorld* World)
	{
		static const FETMSettings Defaults;
		const UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(World);
		return Flow && Flow->Store ? Flow->Store->GetSettings() : Defaults;
	}
}

bool UETMDialogueSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UETMDialogueSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// Now, behind the loading fade, so a first line never causes a hitch in combat.
	if (!InWorld.bAllowAudioPlayback) return;
	for (const ETMDialogue::FLine& Line : ETMDialogue::Lines())
	{
		const FString Name = FString::Printf(TEXT("VO_%s"), Line.Id);
		if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/ETM/Audio/VO/%s.%s"), *Name, *Name)))
		{
			Recordings.Add(Line.Id, Sound);
		}
	}
}

AXRSeatedRigPawn* UETMDialogueSubsystem::FindRig() const
{
	TActorIterator<AXRSeatedRigPawn> It(GetWorld());
	return It ? *It : nullptr;
}

bool UETMDialogueSubsystem::Say(FName Id)
{
	const ETMDialogue::FLine* Line = ETMDialogue::Find(Id);
	if (!ensureMsgf(Line, TEXT("No dialogue line '%s'"), *Id.ToString())) return false;
	const TObjectPtr<USoundBase>* Sound = Recordings.Find(Id);
	return Queue.Say(*Line, Sound && *Sound ? (*Sound)->GetDuration() + 0.2f : ETMDialogue::ReadingSeconds(*Line));
}

void UETMDialogueSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	Advance(DeltaTime);
}

void UETMDialogueSubsystem::Advance(float DeltaTime)
{
	Watch(DeltaTime);
	if (Queue.Step(DeltaTime)) Present(Queue.Current());
}

void UETMDialogueSubsystem::Present(const ETMDialogue::FLine* Line)
{
	const FETMSettings& Settings = SettingsFor(GetWorld());
	if (Voice)
	{
		Voice->Stop();
		Voice = nullptr;
	}
	if (Line)
	{
		UE_LOG(LogETM, Display, TEXT("Dialogue: %s"), Line->Id);
		const TObjectPtr<USoundBase>* Sound = Recordings.Find(Line->Id);
		if (Sound && *Sound && Settings.DialogueVolume > 0.f)
		{
			Voice = UGameplayStatics::CreateSound2D(GetWorld(), *Sound, Settings.DialogueVolume);
			if (Voice)
			{
				Voice->bIsUISound = false; // stops with the game when it is paused
				Voice->Play();
			}
		}
	}

	AXRSeatedRigPawn* Rig = FindRig();
	if (!Panel && Rig && Line)
	{
		Panel = NewObject<UTextRenderComponent>(Rig, TEXT("Subtitles"));
		Panel->SetupAttachment(Rig->GetRootComponent());
		Panel->SetRelativeLocationAndRotation(PanelLocation, FRotator(16.f, 180.f, 0.f)); // tilted up at the eyes
		Panel->SetHorizontalAlignment(EHTA_Center);
		Panel->SetVerticalAlignment(EVRTA_TextCenter);
		Panel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Panel->SetCastShadow(false);
		Panel->RegisterComponent();
	}
	if (!Panel) return;
	const bool bShow = Line && Settings.bSubtitles;
	Panel->SetVisibility(bShow);
	if (!bShow) return;
	Panel->SetWorldSize(PanelTextSize * Settings.SubtitleScale);
	Panel->SetTextRenderColor(Line->Speaker == ETMDialogue::ESpeaker::Mara ? FColor(235, 235, 235) : FColor(150, 215, 255));
	Panel->SetText(FText::FromString(ETMDialogue::Wrap(ETMDialogue::Subtitle(*Line), PanelRowChars)));
}

FString UETMDialogueSubsystem::GetShownSubtitle() const
{
	return Panel && Panel->IsVisible() ? Panel->Text.ToString() : FString();
}

// ---------------------------------------------------------------------------------------------
// Watching the game
// ---------------------------------------------------------------------------------------------

void UETMDialogueSubsystem::Watch(float DeltaTime)
{
	TActorIterator<AEncounterDirector> DirectorIt(GetWorld());
	AEncounterDirector* Director = DirectorIt ? *DirectorIt : nullptr;

	WatchTimer += DeltaTime;
	if (WatchTimer >= WatchSeconds)
	{
		WatchTimer = 0.f;
		const UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(GetWorld());
		const EETMFlowStage Stage = Flow ? Flow->GetStage() : EETMFlowStage::Transition;
		if (Stage != SeenStage)
		{
			SeenStage = Stage;
			switch (Stage)
			{
			case EETMFlowStage::Title: Say(TEXT("M_Title")); break;
			case EETMFlowStage::Practice: Say(TEXT("R_Practice")); break;
			case EETMFlowStage::LevelResults:
				Say(TEXT("M_L1_Relocate")); break;
			case EETMFlowStage::Ending: Say(TEXT("M_L2_Clear")); break;
			case EETMFlowStage::CampaignResults: Say(TEXT("M_Campaign")); break;
			default: break;
			}
		}
		if (Stage == EETMFlowStage::Level || Stage == EETMFlowStage::Practice)
		{
			if (Stage == EETMFlowStage::Level && Director) WatchLevel(Director, Flow->GetLevelIndex());
			if (const AXRSeatedRigPawn* Rig = FindRig()) WatchRig(Rig);
			WatchEnemies();
			WatchBoss();
		}
	}

	// P-13: the phase stays open until its required lines are heard.
	if (Director)
	{
		const bool bHold = Queue.IsRequiredPending();
		if (bHold || bHoldingPhase) Director->SetDialoguePending(bHold);
		bHoldingPhase = bHold;
	}
}

void UETMDialogueSubsystem::WatchLevel(AEncounterDirector* Director, int32 LevelIndex)
{
	if (Director->GetState() == EEncounterState::Running && Director->GetPhaseIndex() != SeenPhase)
	{
		// Only forwards: a retry goes back to a phase already introduced.
		const bool bNew = Director->GetPhaseIndex() > SeenPhase;
		SeenPhase = Director->GetPhaseIndex();
		if (bNew && SeenPhase == 0)
		{
			Say(LevelIndex == 0 ? TEXT("R_Boot") : TEXT("R_L2Boot"));
			Say(LevelIndex == 0 ? TEXT("M_L1_Open") : TEXT("M_L2_Open"));
		}
		if (bNew)
		{
			WatchBoss(); // his death starts the next phase in the same frame: his line comes first
			const FName Line = Director->Phases.IsValidIndex(SeenPhase) ? Director->Phases[SeenPhase].StartLine : NAME_None;
			if (!Line.IsNone()) Say(Line);
		}
	}

	TActorIterator<ALevel1Breach> Level1(GetWorld());
	if (Level1)
	{
		const EWeaponCheckStep A = Level1->GetStep(0), B = Level1->GetStep(1);
		if (A == EWeaponCheckStep::Done && B == EWeaponCheckStep::Done) Say(TEXT("R_CheckDone"));
		else if (A != EWeaponCheckStep::Fire && B != EWeaponCheckStep::Fire) Say(TEXT("R_CheckVent"));
	}

	const UMissionStateSubsystem* Mission = GetWorld()->GetSubsystem<UMissionStateSubsystem>();
	if (!Mission) return;
	if (Mission->GetState() != SeenMission)
	{
		if (Mission->GetState() == EMissionState::Failed)
		{
			Say(Mission->GetFailReason() == EMissionFailReason::RigDestroyed ? TEXT("M_FailRig") : TEXT("M_FailLine"));
		}
		else if (SeenMission == EMissionState::Failed) Say(TEXT("M_Retry"));
		SeenMission = Mission->GetState();
	}
	if (SeenMission != EMissionState::Running) return;
	const AMissionObjective* Objective = Mission->GetObjective();
	const float Left = Objective && Objective->Integrity ? Objective->Integrity->GetNormalized() : 1.f;
	// The worst one only: a big hit must not read out every step on the way down.
	if (Left < 0.25f) Say(TEXT("M_Objective25"));
	else if (Left < 0.5f) Say(TEXT("M_Objective50"));
	else if (Left < 0.75f) Say(TEXT("M_Objective75"));
}

void UETMDialogueSubsystem::WatchRig(const AXRSeatedRigPawn* Rig)
{
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		const UCannonComponent* Cannon = Hand == 0 ? Rig->LeftCannon : Rig->RightCannon;
		const bool bHot = Cannon->IsOverheated();
		if (bHot && !bSeenOverheat[Hand]) Say(Hand == 0 ? TEXT("R_OverheatLeft") : TEXT("R_OverheatRight"));
		else if (!bHot && Cannon->GetHeatNormalized() > 0.8f) Say(TEXT("R_VentHint"));
		bSeenOverheat[Hand] = bHot;
		const UMissilePodComponent* Pod = Hand == 0 ? Rig->LeftMissilePod : Rig->RightMissilePod;
		if (Pod->GetMissileCount() == 0) Say(TEXT("R_PodEmpty"));
		const UMissileLockComponent* Lock = Hand == 0 ? Rig->LeftMissileLock : Rig->RightMissileLock;
		if (Lock->IsLocked()) Say(TEXT("R_FirstLock"));
	}
	const float Absorbed = Rig->Defense->GetDamageAbsorbed();
	if (Absorbed > SeenAbsorbed) Say(TEXT("R_BraceHeld"));
	SeenAbsorbed = Absorbed;

	const float Left = Rig->RigIntegrity->GetNormalized();
	if (Rig->RigIntegrity->IsDepleted()) return; // the failure line covers it
	if (Left < 0.25f) Say(TEXT("R_Rig25"));
	else if (Left < 0.5f) Say(TEXT("R_Rig50"));
	else if (Left < 0.75f) Say(TEXT("R_Rig75"));
}

void UETMDialogueSubsystem::WatchEnemies()
{
	TSet<TWeakObjectPtr<AActor>> Now;
	for (TActorIterator<AEnemyBase> It(GetWorld()); It; ++It)
	{
		if (!It->IsThreat() || It->IsA<ABossBase>()) continue;
		Now.Add(*It);
		if (It->IsA<ANeedleDrone>()) Say(TEXT("R_Drones"));
		else if (It->IsA<ABulwark>()) Say(TEXT("R_Bulwark"));
		else if (It->IsA<ALanceWalker>()) Say(TEXT("R_Lance"));
		else if (It->IsA<ACradleBomber>()) Say(TEXT("R_Cradle"));
		else if (const ASiphon* Siphon = Cast<ASiphon>(*It)) { if (Siphon->IsDraining()) Say(TEXT("M_Drain")); }
	}
	for (const TWeakObjectPtr<AActor>& Enemy : LiveEnemies) if (!Now.Contains(Enemy)) ++SeenKills;
	LiveEnemies = MoveTemp(Now);
	if (SeenStage == EETMFlowStage::Level && SeenKills >= 5) Say(TEXT("M_FirstKills"));
}

void UETMDialogueSubsystem::WatchBoss()
{
	TActorIterator<AGatebreaker> Gatebreaker(GetWorld());
	if (Gatebreaker) WatchGatebreaker(*Gatebreaker);
	TActorIterator<AConductor> Conductor(GetWorld());
	if (Conductor) WatchConductor(*Conductor);
}

void UETMDialogueSubsystem::WatchConductor(const AConductor* Boss)
{
	if (Boss->GetBossPhase() != SeenConductorPhase)
	{
		SeenConductorPhase = Boss->GetBossPhase();
		if (SeenConductorPhase == EConductorPhase::Synchronize) Say(TEXT("R_SyncNodes"));
		else if (SeenConductorPhase == EConductorPhase::Destroyed) Say(TEXT("M_L2_BossDown"));
	}
	if (SeenConductorPhase == EConductorPhase::Dormant || SeenConductorPhase == EConductorPhase::Destroyed) return;
	if (Boss->GetPairsLost() > SeenPairsLost) Say(TEXT("R_SyncLost"));
	SeenPairsLost = Boss->GetPairsLost();
	const bool bSweep = Boss->IsSweeping();
	if (bSweep && !bSeenSweep) Say(Boss->IsTargetExposed(AConductor::EmitterPart) ? TEXT("R_Emitter") : TEXT("R_Sweep"));
	bSeenSweep = bSweep;
	const bool bOpen = Boss->IsTargetExposed(AConductor::CorePart);
	if (bOpen && !bSeenCoreOpen) Say(TEXT("R_CoreOpen"));
	bSeenCoreOpen = bOpen;
}

void UETMDialogueSubsystem::WatchGatebreaker(const AGatebreaker* Boss)
{
	if (Boss->GetBossPhase() != SeenBossPhase)
	{
		SeenBossPhase = Boss->GetBossPhase();
		switch (SeenBossPhase)
		{
		case EGatebreakerPhase::Anchor: Say(TEXT("R_BossNodes")); break;
		case EGatebreakerPhase::Collapse: Say(TEXT("M_L1_BossHalf")); break;
		case EGatebreakerPhase::Destroyed: Say(TEXT("M_L1_BossDown")); break;
		default: break;
		}
	}
	if (SeenBossPhase == EGatebreakerPhase::Dormant || SeenBossPhase == EGatebreakerPhase::Destroyed) return;
	if (Boss->GetCurrentAttack() != SeenAttack)
	{
		SeenAttack = Boss->GetCurrentAttack();
		if (SeenAttack == EGatebreakerAttack::Furnace) Say(TEXT("R_BossFurnace"));
		else if (SeenAttack == EGatebreakerAttack::Artillery) Say(TEXT("R_BossArtillery"));
	}
	const bool bOpen = Boss->IsTargetExposed(AGatebreaker::CorePart);
	if (bOpen && !bSeenCoreOpen) Say(TEXT("R_CoreOpen"));
	bSeenCoreOpen = bOpen;
}
