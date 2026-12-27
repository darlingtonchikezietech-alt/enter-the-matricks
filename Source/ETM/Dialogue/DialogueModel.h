// The spoken lines and the rules for when one may be heard (T-0032), free of actors so tests can cover them.
// Bible section 3 (who speaks, keep it brief), section 11 (radio, limited voices), section 9 P-13 (required lines
// hold a phase open).
#pragma once

#include "CoreMinimal.h"

namespace ETMDialogue
{
	enum class ESpeaker : uint8 { Mara, Rig6 };
	enum class EUrgency : uint8
	{
		Hint,     // dropped if anyone is speaking; may come up again
		Story,    // waits its turn for a few seconds
		Required, // waits as long as it takes and holds the phase open until heard (P-13)
		Urgent,   // cuts off anything less urgent
	};

	struct FLine
	{
		const TCHAR* Id;
		ESpeaker Speaker;
		EUrgency Urgency;
		/** Seconds before the same line may be said again. 0: once per level. */
		float RepeatSeconds;
		const TCHAR* Text;
	};

	ETM_API TConstArrayView<FLine> Lines();
	ETM_API const FLine* Find(FName Id);
	/** "MARA: ..." The label carries the speaker, never the colour alone. */
	ETM_API FString Subtitle(const FLine& Line);
	/** Breaks a subtitle into rows of at most MaxChars, at spaces. */
	ETM_API FString Wrap(const FString& Text, int32 MaxChars);
	/** How long a line stays up when there is no recording. */
	inline float ReadingSeconds(const FLine& Line) { return 1.f + FCString::Strlen(Line.Text) / 15.f; }

	/** One voice at a time. */
	struct ETM_API FQueue
	{
		float Gap = 0.25f;        // between two lines
		float StaleSeconds = 8.f; // a Story line older than this is no longer news
		int32 MaxWaiting = 3;

		/** Asks for a line that lasts Seconds. Returns false if it will not be heard. */
		bool Say(const FLine& Line, float Seconds);
		/** Advances time. Returns true when a different line (or silence) is now current. */
		bool Step(float Dt);
		const FLine* Current() const { return Speaking.Line; }
		/** True while a Required line is being said or waiting. */
		bool IsRequiredPending() const;
		int32 GetWaiting() const { return Waiting.Num(); }

	private:
		struct FEntry { const FLine* Line = nullptr; float Seconds = 0.f; float Age = 0.f; };
		void Start(const FEntry& Entry);

		FEntry Speaking;
		TArray<FEntry> Waiting;
		TMap<const FLine*, double> LastSaid;
		double Now = 0.0;
		float Pause = 0.f;
		bool bChanged = false;
	};
}
