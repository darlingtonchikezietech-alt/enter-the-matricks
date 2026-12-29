// Aim smoothing and target assistance (bible section 11, P-39). Pure functions, covered by Settings/Tests.
#pragma once

#include "CoreMinimal.h"

namespace ETMAimAid
{
	/** Time constant at full smoothing: the cannon is two thirds of the way to the hand after this long. */
	constexpr float MaxSmoothingSeconds = 0.18f;
	/** Assistance reaches this far around the hand's aim... */
	constexpr float AssistConeDeg = 5.f;
	/** ...and closes at most this share of the gap, so the player still has to aim. */
	constexpr float AssistPull = 0.7f;

	/** Moves Current towards Wanted. Strength 0 follows the hand exactly. */
	inline FVector Smooth(const FVector& Current, const FVector& Wanted, float Strength, float DeltaTime)
	{
		if (Strength <= 0.f || Current.IsNearlyZero()) return Wanted;
		const float Alpha = 1.f - FMath::Exp(-DeltaTime / (Strength * MaxSmoothingSeconds));
		return FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenVectors(Current, Wanted), Alpha).RotateVector(Current).GetSafeNormal();
	}

	/** Bends Aim towards a target direction: strongest when nearly on it, nothing at the edge of the cone, so it never snaps. */
	inline FVector Assist(const FVector& Aim, const FVector& ToTarget, float ConeDeg = AssistConeDeg, float Pull = AssistPull)
	{
		const FVector From = Aim.GetSafeNormal();
		const FVector To = ToTarget.GetSafeNormal();
		const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(From, To)), -1.f, 1.f)));
		if (To.IsNearlyZero() || Angle >= ConeDeg) return From;
		const float Amount = Pull * (1.f - FMath::Square(Angle / ConeDeg));
		return FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenVectors(From, To), Amount).RotateVector(From).GetSafeNormal();
	}
}
