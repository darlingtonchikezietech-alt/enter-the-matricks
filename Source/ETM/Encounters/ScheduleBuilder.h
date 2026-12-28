// Short forms for writing a level's storyboard as code (T-0026, T-0029).
#pragma once

#include "CoreMinimal.h"
#include "Encounters/EncounterTypes.h"
#include "Enemies/Base/EnemyBase.h"

namespace ETMSchedule
{
	/** Entrances in every arena, as the rig sees them. */
	constexpr int32 Left = 0, Centre = 1, Right = 2;

	template <typename T>
	FEncounterSpawnGroup Group(int32 Count, int32 Entrance, float Delay)
	{
		FEncounterSpawnGroup G;
		G.EnemyClass = T::StaticClass();
		G.Count = Count;
		G.EntranceIndex = Entrance;
		G.StartDelay = Delay;
		G.Interval = 1.f;
		return G;
	}

	inline FEncounterPhase Row(FName Name, float Slot, int32 MaxActive, const TCHAR* Line, TArray<FEncounterSpawnGroup> Groups)
	{
		FEncounterPhase P;
		P.Name = Name;
		P.SlotSeconds = Slot;
		P.MaxActive = MaxActive;
		P.StartLine = Line;
		P.Groups = MoveTemp(Groups);
		// Owner headset test, 28 Dec 2026: waiting in a cleared room is dull. The slots are pacing targets, not holds.
		P.bNoMinimumTime = true;
		P.MaxQuietSeconds = 1.f;
		return P;
	}

	inline void Checkpoint(FEncounterPhase& P, const TCHAR* Name)
	{
		P.bCheckpointOnStart = true;
		P.CheckpointName = Name;
	}

	/** A boss's row: its death ends it, its adds keep their times, and they attack one at a time besides the boss. */
	inline void MakeBossRow(FEncounterPhase& P)
	{
		P.bBossPhase = true;
		P.bCompleteWhenCleared = false;
		P.MaxQuietSeconds = 0.f; // a pause from the adds is part of the fight
		P.MaxConcurrentAttacks = 1;
		Checkpoint(P, TEXT("Boss"));
		P.bBossCheckpoint = true;
	}
}
