// UETMPlayOptions: the player's settings as the running world sees them. The save store pushes them in when a
// world begins play and after every change; everything that behaves differently by setting reads them here, at the
// moment it needs them. A world nobody has pushed settings into plays with the defaults (Standard, all aids off).
// Spec: bible section 6 (difficulty), section 11 (comfort and accessibility), P-39. Owned by T-0082.
#pragma once

#include "CoreMinimal.h"
#include "Save/SaveTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "PlayOptions.generated.h"

class USoundBase;
struct FEncounterPhase;

UCLASS()
class ETM_API UETMPlayOptions : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** The options of that object's world, or the defaults if it has none. */
	static const FETMSettings& Get(const UObject* WorldContext);
	void Set(const FETMSettings& NewOptions);

	/** Assisted: attack warnings last this many times longer. 1 on the other difficulties. */
	static float WarningScale(const UObject* WorldContext);
	/** Veteran: boss core openings and enemy staggers last this fraction of the normal time. 1 otherwise. */
	static float RecoveryScale(const UObject* WorldContext);
	/** Effect sounds go through here so the effects volume reaches all of them. */
	static void PlaySoundAt(const UObject* WorldContext, USoundBase* Sound, const FVector& Location, float Volume = 1.f, float Pitch = 1.f);
	/** Sets the effects volume on an actor's own looping sounds. */
	static void ApplyEffectsVolume(const AActor* Actor);

private:
	FETMSettings Options;
};

namespace ETMDifficulty
{
	// P-39: the bible names these rules but gives no numbers.
	constexpr float AssistedWarningScale = 1.4f;
	constexpr float VeteranRecoveryScale = 0.8f;
	constexpr float VeteranQuietSeconds = 0.5f;

	/** Veteran: one more enemy in every cutter and drone group outside boss fights, and a shorter lull. The caps on active enemies and attacks stay. */
	ETM_API void ApplyToSchedule(TArray<FEncounterPhase>& Phases, EETMDifficulty Difficulty);
}
