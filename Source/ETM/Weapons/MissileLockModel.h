// Missile lock-on rules (P-35, T-0061), free of engine classes so every rule is covered by automation tests.
// A cannon locks the enemy it has been aimed at for AcquireSeconds; the lock holds while aim strays for less
// than BreakSeconds, and clears at once when the target stops being a valid threat (killed, pooled, destroyed).
#pragma once

#include "CoreMinimal.h"

namespace ETMMissileLock
{
	struct FSettings
	{
		float AcquireSeconds = 0.5f; // P-35: hold aim this long to lock
		float BreakSeconds = 0.3f;   // P-35: a lock survives aim leaving the target for less than this
	};

	/** Targets are opaque keys here (the component passes actor pointers); null means "nothing aimed at". */
	struct FState
	{
		const void* Candidate = nullptr;
		float CandidateTime = 0.f;
		const void* Locked = nullptr;
		float OffTargetTime = 0.f;

		/**
		 * One frame. Aimed is what the cannon points at now; bLockedValid says whether the locked target is still
		 * a valid threat. Returns true when Locked changed (acquired, broken or lost).
		 */
		bool Step(const void* Aimed, bool bLockedValid, float Dt, const FSettings& S)
		{
			if (Locked)
			{
				if (!bLockedValid)
				{
					Clear();
					// Whatever is aimed at now starts building its own lock from this frame.
					Candidate = Aimed;
					return true;
				}
				if (Aimed == Locked)
				{
					OffTargetTime = 0.f;
					return false;
				}
				OffTargetTime += Dt;
				if (OffTargetTime >= S.BreakSeconds)
				{
					Clear();
					Candidate = Aimed;
					return true;
				}
				return false;
			}

			if (!Aimed)
			{
				Candidate = nullptr;
				CandidateTime = 0.f;
				return false;
			}
			if (Aimed != Candidate)
			{
				Candidate = Aimed;
				CandidateTime = 0.f;
			}
			CandidateTime += Dt;
			if (CandidateTime >= S.AcquireSeconds)
			{
				Locked = Candidate;
				OffTargetTime = 0.f;
				CandidateTime = 0.f;
				return true;
			}
			return false;
		}

		void Clear()
		{
			Candidate = nullptr;
			CandidateTime = 0.f;
			Locked = nullptr;
			OffTargetTime = 0.f;
		}

		/** 0 to 1 while a lock builds (for the reticle), 1 while locked. */
		float GetProgress(const FSettings& S) const
		{
			if (Locked) return 1.f;
			return Candidate ? FMath::Clamp(CandidateTime / FMath::Max(0.01f, S.AcquireSeconds), 0.f, 1.f) : 0.f;
		}
	};
}
