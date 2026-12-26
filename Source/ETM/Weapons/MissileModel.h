// Guided missile rules (P-35, T-0062), free of engine classes so they are covered by automation tests:
// the pod's magazine and reload, the homing turn, and splash falloff.
#pragma once

#include "CoreMinimal.h"

namespace ETMMissile
{
	/**
	 * A pod holds Capacity missiles, whatever the cannon's heat. The whole pod comes back at once:
	 * ReloadSeconds after the last shot while some are left, or EmptyReloadSeconds once run empty (T-0073, T-0076).
	 * Every shot restarts the wait, so firing without a pause always runs the pod down.
	 */
	struct FPod
	{
		int32 Capacity = 5;
		float ReloadSeconds = 4.f;
		float EmptyReloadSeconds = 5.f;
		int32 Count = 5;
		float ReloadTimer = 0.f; // time spent on the reload in progress

		/** How long the reload in progress takes. */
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
			Count = Capacity;
			ReloadTimer = 0.f;
			return true;
		}

		/** Takes one missile if any is loaded. Firing with one left is allowed. */
		bool TryFire()
		{
			if (Count <= 0) return false;
			--Count;
			ReloadTimer = 0.f; // every shot restarts the wait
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
