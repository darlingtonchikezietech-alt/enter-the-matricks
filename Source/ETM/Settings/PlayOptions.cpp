#include "Settings/PlayOptions.h"
#include "Components/AudioComponent.h"
#include "Encounters/EncounterTypes.h"
#include "Objectives/MissionObjective.h" // before Shardling.h, which sets a weak pointer to it
#include "Enemies/Archetypes/NeedleDrone.h"
#include "Enemies/Archetypes/Shardling.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

const FETMSettings& UETMPlayOptions::Get(const UObject* WorldContext)
{
	static const FETMSettings Defaults;
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UETMPlayOptions* Here = World ? World->GetSubsystem<UETMPlayOptions>() : nullptr;
	return Here ? Here->Options : Defaults;
}

void UETMPlayOptions::Set(const FETMSettings& NewOptions)
{
	Options = NewOptions;
	for (TActorIterator<AEnemyBase> It(GetWorld()); It; ++It) ApplyEffectsVolume(*It);
}

float UETMPlayOptions::WarningScale(const UObject* WorldContext)
{
	return Get(WorldContext).Difficulty == EETMDifficulty::Assisted ? ETMDifficulty::AssistedWarningScale : 1.f;
}

float UETMPlayOptions::RecoveryScale(const UObject* WorldContext)
{
	return Get(WorldContext).Difficulty == EETMDifficulty::Veteran ? ETMDifficulty::VeteranRecoveryScale : 1.f;
}

void UETMPlayOptions::PlaySoundAt(const UObject* WorldContext, USoundBase* Sound, const FVector& Location, float Volume, float Pitch)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const float Loudness = Volume * Get(WorldContext).EffectsVolume;
	if (Sound && World && World->bAllowAudioPlayback && Loudness > 0.f)
	{
		UGameplayStatics::PlaySoundAtLocation(WorldContext, Sound, Location, Loudness, Pitch);
	}
}

void UETMPlayOptions::ApplyEffectsVolume(const AActor* Actor)
{
	if (!Actor) return;
	const float Volume = Get(Actor).EffectsVolume;
	Actor->ForEachComponent<UAudioComponent>(false, [Volume](UAudioComponent* Audio) { Audio->SetVolumeMultiplier(Volume); });
}

void ETMDifficulty::ApplyToSchedule(TArray<FEncounterPhase>& Phases, EETMDifficulty Difficulty)
{
	if (Difficulty != EETMDifficulty::Veteran) return;
	for (FEncounterPhase& Phase : Phases)
	{
		if (Phase.bBossPhase) continue;
		if (Phase.MaxQuietSeconds > 0.f) Phase.MaxQuietSeconds = FMath::Min(Phase.MaxQuietSeconds, VeteranQuietSeconds);
		for (FEncounterSpawnGroup& Group : Phase.Groups)
		{
			const UClass* Enemy = Group.EnemyClass;
			if (Enemy && (Enemy->IsChildOf(AShardling::StaticClass()) || Enemy->IsChildOf(ANeedleDrone::StaticClass()))) ++Group.Count;
		}
	}
}
