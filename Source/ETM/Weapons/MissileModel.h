// Guided missile rules (P-35, T-0062), free of engine classes so they are covered by automation tests:
// the pod's magazine and reload, the homing turn, and splash falloff.
#pragma once

#include "CoreMinimal.h"

namespace ETMMissile
{
	/**
	 * A pod holds Capacity missiles, whatever the cannon's heat. While some are left it tops up one every
	 * ReloadSeconds; run it empty and the whole pod comes back at once after EmptyReloadSeconds (T-0073).
	 */
	struct FPod
	{
		int32 Capacity = 5;
		float ReloadSeconds = 7.f;
		float EmptyReloadSeconds = 10.f;
		int32 Count = 5;
		float ReloadTimer = 0.f; // time spent on the reload in progress

		/** How long the reload in progress takes: the full pod when empty, otherwise one missile. */
		float GetReloadDuration() const { return Count <= 0 ? EmptyReloadSeconds : ReloadSeconds; }

		/** Returns true when missiles were added this step. */
		bool Step(float Dt)
		{
			if (Count >= Capacity)
			{
				ReloadTimer = 0.f;
				return false;
			}
			ReloadTimer += Dt;
			if (ReloadTimer < GetReloadDuration()) return false;
			if (Count <= 0)
			{
				Count = Capacity;
			}
			else
			{
				ReloadTimer -= ReloadSeconds;
				++Count;
			}
			if (Count >= Capacity) ReloadTimer = 0.f;
			return true;
		}

		/** Takes one missile if any is loaded. Firing with one left is allowed. */
		bool TryFire()
		{
			if (Count <= 0) return false;
			// A full pod starts its reload when the first missile leaves; a part-full one keeps its progress.
			if (Count >= Capacity) ReloadTimer = 0.f;
			--Count;
			if (Count <= 0) ReloadTimer = 0.f; // the last one out starts the full reload
			return true;
		}

		/** 0 to 1 progress on the reload in progress; 0 when full. */
		float GetReloadProgress() const { return Count >= Capacity ? 0.f : FMath::Clamp(ReloadTimer / FMath::Max(0.01f, GetReloadDuration()), 0.f, 1.f); }
	};

	/** Turns Direction toward Desired by at most MaxTurnDegPerSec * Dt degrees. Both are unit vectors. */
	inline FVector SteerToward(const FVector& Direction, const FVector& Desired, float MaxTurnDegPerSec, float Dt)
	{
		const float Cos = FMath::Clamp(FVector::DotProduct(Direction, Desired), -1.f, 1.f);
		const float Angle = FMath::Acos(Cos);
		const float MaxStep = FMath::DegreesToRadians(MaxTurnDegPerSec) * Dt;
		if (Angle <= MaxStep || Angle < KINDA_SMALL_NUMBER) return Desired;
		// Rotate about the axis between them; straight behind has no unique axis, so pick one.
		FVector Axis = FVector::CrossProduct(Direction, Desired);
		if (!Axis.Normalize()) Axis = FVector::UpVector;
		return Direction.RotateAngleAxisRad(MaxStep, Axis).GetSafeNormal();
	}

	/** Splash damage at Distance from the blast: full at the centre, falling linearly to zero at Radius. */
	inline float SplashDamage(float Base, float Radius, float Distance)
	{
		if (Radius <= 0.f || Distance >= Radius) return 0.f;
		return Base * (1.f - FMath::Max(0.f, Distance) / Radius);
	}
}
