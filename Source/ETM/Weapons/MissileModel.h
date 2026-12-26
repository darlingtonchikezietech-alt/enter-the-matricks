// Guided missile rules (P-35, T-0062), free of engine classes so they are covered by automation tests:
// the pod's magazine and reload, the homing turn, and splash falloff.
#pragma once

#include "CoreMinimal.h"

namespace ETMMissile
{
	/** A pod holds Capacity missiles and refills one every ReloadSeconds, whatever the cannon's heat. */
	struct FPod
	{
		int32 Capacity = 2;
		float ReloadSeconds = 7.f;
		int32 Count = 2;
		float ReloadTimer = 0.f; // time spent on the missile being reloaded

		/** Returns true when a missile was added this step. */
		bool Step(float Dt)
		{
			if (Count >= Capacity)
			{
				ReloadTimer = 0.f;
				return false;
			}
			ReloadTimer += Dt;
			if (ReloadTimer < ReloadSeconds) return false;
			ReloadTimer -= ReloadSeconds;
			++Count;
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
			return true;
		}

		/** 0 to 1 progress on the missile being reloaded; 0 when full. */
		float GetReloadProgress() const { return Count >= Capacity ? 0.f : FMath::Clamp(ReloadTimer / FMath::Max(0.01f, ReloadSeconds), 0.f, 1.f); }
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
