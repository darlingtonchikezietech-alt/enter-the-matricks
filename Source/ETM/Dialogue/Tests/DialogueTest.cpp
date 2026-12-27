// Dialogue: the lines and their recordings, one voice at a time, what triggers them, subtitles and ducking (T-0032).
// Run: UnrealEditor-Cmd ETM.uproject -ExecCmds="Automation RunTests ETM.Dialogue; Quit" -unattended -nullrhi
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dialogue/DialogueSubsystem.h"
#include "Combat/IntegrityComponent.h"
#include "Components/TextRenderComponent.h"
#include "Core/Flow/CampaignFlow.h"
#include "Core/Flow/CampaignFlowSubsystem.h"
#include "Encounters/EncounterDirector.h"
#include "Engine/World.h"
#include "Objectives/MissionObjective.h"
#include "Objectives/MissionStateSubsystem.h"
#include "Player/XRSeatedRigPawn.h"
#include "Kismet/GameplayStatics.h"
#include "Save/ETMSaveStore.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"
#include "Tests/AutomationCommon.h"

namespace
{
	const EAutomationTestFlags ETMDialogueTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	const ETMDialogue::FLine* L(const TCHAR* Id) { return ETMDialogue::Find(Id); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMDialogueLinesTest, "ETM.Dialogue.LinesAndRecordings", ETMDialogueTestFlags)
bool FETMDialogueLinesTest::RunTest(const FString&)
{
	const int32 Count = ETMDialogue::Lines().Num();
	TestTrue(FString::Printf(TEXT("35-45 lines (%d)"), Count), Count >= 35 && Count <= 45);
	USoundClass* Voice = LoadObject<USoundClass>(nullptr, TEXT("/Game/ETM/Audio/VO/SC_Dialogue.SC_Dialogue"));
	TSet<FString> Ids;
	for (const ETMDialogue::FLine& Line : ETMDialogue::Lines())
	{
		Ids.Add(Line.Id);
		const USoundWave* Sound = LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/ETM/Audio/VO/VO_%s.VO_%s"), Line.Id, Line.Id));
		if (!TestNotNull(*FString::Printf(TEXT("%s has a recording"), Line.Id), Sound)) continue;
		TestTrue(FString::Printf(TEXT("%s is brief (%.1f s)"), Line.Id, Sound->GetDuration()), Sound->GetDuration() > 0.5f && Sound->GetDuration() < 6.f);
		TestTrue(FString::Printf(TEXT("%s is dialogue"), Line.Id), Sound->SoundClassObject == Voice);
	}
	TestEqual(TEXT("No id used twice"), Ids.Num(), Count);

	// Ducking: while a dialogue sound plays, the class every other sound uses is turned down, and dialogue is not.
	if (!TestNotNull(TEXT("Dialogue class"), Voice)) return false;
	if (!TestEqual(TEXT("One automatic mix"), Voice->PassiveSoundMixModifiers.Num(), 1)) return false;
	const USoundMix* Duck = Voice->PassiveSoundMixModifiers[0].SoundMix;
	if (!TestTrue(TEXT("The mix changes one class"), Duck && Duck->SoundClassEffects.Num() == 1)) return false;
	const USoundClass* Ducked = Duck->SoundClassEffects[0].SoundClassObject;
	TestTrue(TEXT("It is the default class"), Ducked && Ducked->GetPathName() == TEXT("/Engine/EngineSounds/Master.Master"));
	TestTrue(TEXT("Clearly quieter, not silent"), Duck->SoundClassEffects[0].VolumeAdjuster > 0.2f && Duck->SoundClassEffects[0].VolumeAdjuster < 0.6f);
	TestTrue(TEXT("Lasts as long as the voice"), Duck->Duration < 0.f);
	TestNull(TEXT("Dialogue is not under the ducked class"), Voice->ParentClass.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMDialogueQueueTest, "ETM.Dialogue.OneVoiceAtATime", ETMDialogueTestFlags)
bool FETMDialogueQueueTest::RunTest(const FString&)
{
	using namespace ETMDialogue;
	{
		FQueue Q;
		TestTrue(TEXT("Silence: said at once"), Q.Say(*L(TEXT("M_L1_Open")), 3.f));
		TestTrue(TEXT("Current"), Q.Current() == L(TEXT("M_L1_Open")));
		TestTrue(TEXT("Holds the phase"), Q.IsRequiredPending());
		TestFalse(TEXT("A hint is dropped while someone speaks"), Q.Say(*L(TEXT("R_VentHint")), 2.f));
		TestTrue(TEXT("A story line waits"), Q.Say(*L(TEXT("R_Drones")), 2.f));
		TestFalse(TEXT("Not queued twice"), Q.Say(*L(TEXT("R_Drones")), 2.f));
		Q.Step(3.1f);
		TestNull(TEXT("A breath between lines"), Q.Current());
		TestFalse(TEXT("Phase released"), Q.IsRequiredPending());
		Q.Step(0.3f);
		TestTrue(TEXT("Then the next"), Q.Current() == L(TEXT("R_Drones")));
		Q.Step(3.f); Q.Step(1.f);
		TestTrue(TEXT("The dropped hint can come later"), Q.Say(*L(TEXT("R_VentHint")), 2.f));
		Q.Step(3.f); Q.Step(1.f);
		TestFalse(TEXT("Once per level"), Q.Say(*L(TEXT("R_Drones")), 2.f));
		TestFalse(TEXT("Too soon to repeat"), Q.Say(*L(TEXT("R_VentHint")), 2.f));
		Q.Step(60.f);
		TestTrue(TEXT("Repeats after its time"), Q.Say(*L(TEXT("R_VentHint")), 2.f));
	}
	{
		FQueue Q;
		Q.Say(*L(TEXT("M_L1_Wave2")), 4.f);
		TestTrue(TEXT("Danger cuts in"), Q.Say(*L(TEXT("R_BossFurnace")), 2.f) && Q.Current() == L(TEXT("R_BossFurnace")));
		TestTrue(TEXT("A second warning waits for the first"), Q.Say(*L(TEXT("R_Rig25")), 2.f) && Q.Current() == L(TEXT("R_BossFurnace")));
	}
	{
		FQueue Q;
		Q.Say(*L(TEXT("M_L1_Open")), 12.f);
		Q.Say(*L(TEXT("R_Drones")), 2.f);
		Q.Say(*L(TEXT("M_L1_BossDown")), 2.f);
		Q.Step(9.f);
		TestEqual(TEXT("Old news is dropped, required lines are not"), Q.GetWaiting(), 1);
	}
	TestEqual(TEXT("Rows break at spaces"), Wrap(TEXT("one two three four"), 9), FString(TEXT("one two\nthree\nfour")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMDialogueWorldTest, "ETM.Dialogue.FollowsTheGame", ETMDialogueTestFlags)
bool FETMDialogueWorldTest::RunTest(const FString&)
{
	const float Dt = 1.f / 72.f;
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	UETMDialogueSubsystem* Talk = World->GetSubsystem<UETMDialogueSubsystem>();
	UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(World);
	if (!Talk || !Flow) { AddError(TEXT("No dialogue or flow")); return false; }
	Flow->Loader = [Flow](const FString&) { Flow->NotifyWorldReady(nullptr); };
	UETMSaveStore* Store = NewObject<UETMSaveStore>();
	Store->SettingsSlot = TEXT("ETMTest_Dialogue_Settings");
	Store->bAsyncWrites = false;
	Flow->Store = Store;

	AXRSeatedRigPawn* Rig = World->SpawnActor<AXRSeatedRigPawn>(FVector::ZeroVector, FRotator::ZeroRotator);
	AMissionObjective* Objective = World->SpawnActor<AMissionObjective>(FVector(600.f, 0.f, 0.f), FRotator::ZeroRotator);
	World->GetSubsystem<UMissionStateSubsystem>()->RegisterRig(Rig->RigIntegrity, Rig->Defense);
	AEncounterDirector* Director = World->SpawnActor<AEncounterDirector>();
	Director->RigActor = Rig;
	FEncounterPhase Phase;
	Phase.Name = TEXT("Hold");
	Phase.SlotSeconds = 600.f;
	Director->Phases = { Phase };

	TArray<FString> Heard;
	const auto Run = [&](float Seconds)
	{
		for (float T = 0.f; T < Seconds; T += Dt)
		{
			Talk->Advance(Dt);
			const ETMDialogue::FLine* Line = Talk->GetCurrentLine();
			if (Line && (Heard.IsEmpty() || Heard.Last() != Line->Id)) Heard.Add(Line->Id);
		}
	};

	Run(0.5f);
	TestTrue(TEXT("Mara on the title"), Heard.Contains(TEXT("M_Title")));
	TestTrue(TEXT("Subtitle names the speaker"), Talk->GetShownSubtitle().StartsWith(TEXT("MARA: ")));
	if (Talk->GetPanel())
	{
		const FVector Offset = Talk->PanelLocation - Rig->DesignEyeLocation;
		TestTrue(TEXT("Panel 1-2 m from the eye"), Offset.Size() > 100.f && Offset.Size() < 200.f);
		TestTrue(TEXT("Below the lanes"), FMath::RadiansToDegrees(FMath::Atan2(-Offset.Z, Offset.X)) > 12.f);
	}

	Flow->StartCampaign();
	Flow->Tick(2.f); Flow->Tick(2.f); Flow->Tick(2.f);
	Director->StartEncounter(1);
	Run(20.f);
	const int32 Boot = Heard.Find(TEXT("R_Boot")), Open = Heard.Find(TEXT("M_L1_Open"));
	TestTrue(TEXT("RIG-6 confirms the weapons, then Mara gives the objective"), Boot != INDEX_NONE && Open > Boot);
	TestTrue(TEXT("Panel empty in silence"), Talk->GetShownSubtitle().IsEmpty());

	// A big hit says the worst step only.
	Heard.Reset();
	Objective->Integrity->ApplyIntegrityDamage(Objective->Integrity->GetMax() * 0.6f);
	Run(8.f);
	TestEqual(TEXT("One line for one hit"), Heard, TArray<FString>{ TEXT("M_Objective50") });

	// Settings: size, and off.
	FETMSettings Settings;
	Settings.SubtitleScale = 1.5f;
	Store->SetSettings(Settings);
	Rig->RigIntegrity->ApplyIntegrityDamage(Rig->RigIntegrity->GetMax() * 0.55f);
	Run(0.5f);
	TestTrue(TEXT("RIG-6 reports the frame"), Talk->GetShownSubtitle().Replace(TEXT("\n"), TEXT(" ")) == TEXT("RIG-6: Frame integrity, fifty percent."));
	TestEqual(TEXT("Size follows the setting"), Talk->GetPanel()->WorldSize, Talk->PanelTextSize * 1.5f);
	Settings.bSubtitles = false;
	Store->SetSettings(Settings);
	Run(6.f);
	Rig->RigIntegrity->ApplyIntegrityDamage(Rig->RigIntegrity->GetMax() * 0.3f);
	Run(0.5f);
	TestTrue(TEXT("Still spoken with subtitles off"), Talk->GetCurrentLine() == L(TEXT("R_Rig25")));
	TestTrue(TEXT("But not shown"), Talk->GetShownSubtitle().IsEmpty());

	// Losing and trying again.
	Heard.Reset();
	Rig->RigIntegrity->ApplyIntegrityDamage(1000.f);
	Run(6.f);
	World->GetSubsystem<UMissionStateSubsystem>()->RetryFromLastCheckpoint();
	Run(6.f);
	TestEqual(TEXT("Mara calls out, then sends the player again"), Heard, TArray<FString>{ TEXT("R_Rig25"), TEXT("M_FailRig"), TEXT("M_Retry") });

	Flow->Loader = nullptr;
	UGameplayStatics::DeleteGameInSlot(Store->SettingsSlot, 0);
	UGameplayStatics::DeleteGameInSlot(Store->SettingsSlot + TEXT("_bak"), 0);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FETMDialogueHoldTest, "ETM.Dialogue.PhaseWaitsThenMovesOn", ETMDialogueTestFlags)
bool FETMDialogueHoldTest::RunTest(const FString&)
{
	const float Dt = 1.f / 72.f;
	FTestWorldWrapper Wrapper;
	Wrapper.CreateTestWorld(EWorldType::Game);
	Wrapper.BeginPlayInTestWorld();
	UWorld* World = Wrapper.GetTestWorld();
	UETMDialogueSubsystem* Talk = World->GetSubsystem<UETMDialogueSubsystem>();
	UETMCampaignFlow* Flow = UETMCampaignFlowSubsystem::FindFlow(World);
	if (!Talk || !Flow) { AddError(TEXT("No dialogue or flow")); return false; }
	Flow->Store = nullptr;
	Flow->Loader = [Flow](const FString&) { Flow->NotifyWorldReady(nullptr); };
	Flow->StartCampaign();
	Flow->Tick(2.f); Flow->Tick(2.f); Flow->Tick(2.f);

	// Two empty phases with short slots: only the opening lines can keep the first one open.
	World->SpawnActor<AMissionObjective>(FVector(600.f, 0.f, 0.f), FRotator::ZeroRotator);
	AEncounterDirector* Director = World->SpawnActor<AEncounterDirector>();
	FEncounterPhase First, Second;
	First.Name = TEXT("First");
	First.SlotSeconds = 1.f;
	Second.Name = TEXT("Second");
	Second.SlotSeconds = 600.f;
	Director->Phases = { First, Second };
	Director->StartEncounter(1);

	bool bMovedEarly = false, bHeardOpening = false;
	for (float T = 0.f; T < 20.f && Director->GetPhaseIndex() == 0; T += Dt)
	{
		Wrapper.TickTestWorld(Dt);
		const ETMDialogue::FLine* Line = Talk->GetCurrentLine();
		if (Line == L(TEXT("M_L1_Open"))) bHeardOpening = true;
		if (Director->GetPhaseIndex() != 0 && Line && Line->Urgency == ETMDialogue::EUrgency::Required) bMovedEarly = true;
	}
	TestTrue(TEXT("The opening was heard"), bHeardOpening);
	TestFalse(TEXT("The phase waited for it"), bMovedEarly);
	TestEqual(TEXT("Then moved on"), Director->GetPhaseIndex(), 1);

	Flow->Loader = nullptr;
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
