#include "Dialogue/DialogueModel.h"

namespace ETMDialogue
{
	namespace
	{
		constexpr ESpeaker M = ESpeaker::Mara;
		constexpr ESpeaker R = ESpeaker::Rig6;
		constexpr EUrgency Hint = EUrgency::Hint;
		constexpr EUrgency Story = EUrgency::Story;
		constexpr EUrgency Required = EUrgency::Required;
		constexpr EUrgency Urgent = EUrgency::Urgent;

		// Tools/Voice reads this table, one line per row, to make the placeholder recordings. Keep the layout.
		const FLine Table[] = {
			// --- Mara: objectives and people ---
			{ TEXT("M_Title"),       M, Story,    0.f,  TEXT("Operator, this is Mara Venn. Shoot start when you're ready.") },
			{ TEXT("M_L1_Open"),     M, Required, 0.f,  TEXT("RIG-6 still has weapons. Keep the transfer chamber alive, and I can move the train.") },
			{ TEXT("M_L1_Wave2"),    M, Story,    0.f,  TEXT("Good. The conveyor side is moving now. Watch your right.") },
			{ TEXT("M_L1_Boss"),     M, Required, 0.f,  TEXT("Something big is behind that blast door. Get ready.") },
			{ TEXT("M_L1_Door"),     M, Story,    0.f,  TEXT("They're at the main door. Don't let them reach the transfer gear.") },
			{ TEXT("M_L1_Midpoint"), M, Story,    0.f,  TEXT("The first carriages are moving. Keep that power on.") },
			{ TEXT("M_L1_LastWave"), M, Story,    0.f,  TEXT("The blast door is bending. Clear them out, then cool your guns.") },
			{ TEXT("M_L1_BossHalf"), M, Story,    0.f,  TEXT("It's breaking up. Don't let go now.") },
			{ TEXT("M_L1_BossDown"), M, Required, 0.f,  TEXT("It's down. The assault route is cut.") },
			{ TEXT("M_L1_Clear"),    M, Story,    0.f,  TEXT("Full power on the railway. The train is moving.") },
			{ TEXT("M_L1_Relocate"), M, Story,    0.f,  TEXT("I'm moving your rig to the junction. One more stand.") },
			{ TEXT("M_L2_Open"),     M, Required, 0.f,  TEXT("This junction is the last way out. Hold it until the train is through.") },
			{ TEXT("M_L2_Wave2"),    M, Story,    0.f,  TEXT("Half the carriages are clear. A little longer.") },
			{ TEXT("M_L2_Boss"),     M, Required, 0.f,  TEXT("That machine is giving the orders. Bring it down.") },
			{ TEXT("M_L2_BossDown"), M, Required, 0.f,  TEXT("Signal's dead. They're losing each other.") },
			{ TEXT("M_L2_Clear"),    M, Story,    0.f,  TEXT("Last carriage is clear. You bought us a tomorrow.") },
			{ TEXT("M_Campaign"),    M, Story,    0.f,  TEXT("Everyone is through, Operator. Come home.") },
			{ TEXT("M_Drain"),       M, Story,    45.f, TEXT("Something is draining the line. Cut it loose.") },
			{ TEXT("M_Objective75"), M, Story,    0.f,  TEXT("They're hitting the transfer gear. Keep them off it.") },
			{ TEXT("M_Objective50"), M, Story,    0.f,  TEXT("Transfer power is at half. Push them back.") },
			{ TEXT("M_Objective25"), M, Urgent,   0.f,  TEXT("We're losing the line! Clear it now!") },
			{ TEXT("M_FailRig"),     M, Urgent,   5.f,  TEXT("Operator? Operator, answer me!") },
			{ TEXT("M_FailLine"),    M, Urgent,   5.f,  TEXT("The line is down. We can restart it. Stay with me.") },
			{ TEXT("M_Retry"),       M, Story,    5.f,  TEXT("Systems are back. Go again.") },
			{ TEXT("M_FirstKills"),  M, Hint,     0.f,  TEXT("Good shooting. Keep that lane clear.") },
			// --- RIG-6: what the machine sees ---
			{ TEXT("R_Boot"),        R, Required, 0.f,  TEXT("RIG-6 online. Fire each cannon at its target.") },
			{ TEXT("R_CheckVent"),   R, Story,    0.f,  TEXT("Good hits. Release the triggers and squeeze both grips to vent.") },
			{ TEXT("R_CheckDone"),   R, Required, 0.f,  TEXT("Both weapon channels confirmed.") },
			{ TEXT("R_L2Boot"),      R, Required, 0.f,  TEXT("Stabilizers locked. Weapons aligned.") },
			{ TEXT("R_Practice"),    R, Story,    0.f,  TEXT("Practice range. Weapons free.") },
			{ TEXT("R_VentHint"),    R, Hint,     60.f, TEXT("Heat high. Release the trigger and squeeze the grip to vent.") },
			{ TEXT("R_OverheatLeft"),  R, Story,  15.f, TEXT("Left cannon overheated.") },
			{ TEXT("R_OverheatRight"), R, Story,  15.f, TEXT("Right cannon overheated.") },
			{ TEXT("R_FirstLock"),   R, Hint,     0.f,  TEXT("Missile lock ready.") },
			{ TEXT("R_PodEmpty"),    R, Hint,     30.f, TEXT("Missile pod empty. Reloading.") },
			{ TEXT("R_BraceHeld"),   R, Hint,     40.f, TEXT("Brace absorbed the hit.") },
			{ TEXT("R_Rig75"),       R, Story,    0.f,  TEXT("Frame integrity, seventy five percent.") },
			{ TEXT("R_Rig50"),       R, Story,    0.f,  TEXT("Frame integrity, fifty percent.") },
			{ TEXT("R_Rig25"),       R, Urgent,   0.f,  TEXT("Frame critical. Brace.") },
			{ TEXT("R_Drones"),      R, Story,    0.f,  TEXT("Fliers detected. Brace when they fire.") },
			{ TEXT("R_Bulwark"),     R, Story,    0.f,  TEXT("Heavy shield detected. Target the side nodes.") },
			{ TEXT("R_Lance"),       R, Story,    0.f,  TEXT("Long range walker. Interrupt its charge.") },
			{ TEXT("R_Cradle"),      R, Story,    0.f,  TEXT("Bomber overhead. Shoot its pods.") },
			{ TEXT("R_BossNodes"),   R, Story,    0.f,  TEXT("Core armor sealed. Destroy the side nodes.") },
			{ TEXT("R_BossFurnace"), R, Urgent,   20.f, TEXT("Furnace charging. Shoot the chamber.") },
			{ TEXT("R_BossArtillery"), R, Urgent, 20.f, TEXT("Artillery charging. Brace.") },
			{ TEXT("R_SyncNodes"),   R, Story,    0.f,  TEXT("Two sync nodes. Break both together.") },
			{ TEXT("R_SyncLost"),    R, Story,    15.f, TEXT("Too slow. The nodes have repaired.") },
			{ TEXT("R_Sweep"),       R, Urgent,   20.f, TEXT("Sweep charging. Brace.") },
			{ TEXT("R_Emitter"),     R, Urgent,   20.f, TEXT("Shoot the sweep emitter.") },
			{ TEXT("R_CoreOpen"),    R, Urgent,   12.f, TEXT("Core exposed. Fire.") },
		};
	}

	TConstArrayView<FLine> Lines() { return Table; }

	const FLine* Find(FName Id)
	{
		for (const FLine& Line : Table) if (Id == Line.Id) return &Line;
		return nullptr;
	}

	FString Subtitle(const FLine& Line)
	{
		return FString::Printf(TEXT("%s: %s"), Line.Speaker == ESpeaker::Mara ? TEXT("MARA") : TEXT("RIG-6"), Line.Text);
	}

	FString Wrap(const FString& Text, int32 MaxChars)
	{
		TArray<FString> Words;
		Text.ParseIntoArray(Words, TEXT(" "));
		FString Out, Row;
		for (const FString& Word : Words)
		{
			if (!Row.IsEmpty() && Row.Len() + 1 + Word.Len() > MaxChars)
			{
				Out += Row + TEXT("\n");
				Row.Reset();
			}
			Row += (Row.IsEmpty() ? TEXT("") : TEXT(" ")) + Word;
		}
		return Out + Row;
	}

	bool FQueue::Say(const FLine& Line, float Seconds)
	{
		if (const double* Said = LastSaid.Find(&Line))
		{
			if (Line.RepeatSeconds <= 0.f || Now - *Said < Line.RepeatSeconds) return false;
		}
		if (Speaking.Line == &Line || Waiting.ContainsByPredicate([&Line](const FEntry& E) { return E.Line == &Line; })) return false;

		const FEntry Entry{ &Line, Seconds, 0.f };
		if (!Speaking.Line && Waiting.IsEmpty() && Pause <= 0.f) { Start(Entry); return true; }
		if (Line.Urgency == EUrgency::Hint) return false;
		if (Line.Urgency == EUrgency::Urgent)
		{
			// Danger does not wait, except behind another warning.
			if (Speaking.Line && Speaking.Line->Urgency == EUrgency::Urgent) { Waiting.Insert(Entry, 0); return true; }
			Start(Entry);
			return true;
		}
		if (Waiting.Num() >= MaxWaiting && Line.Urgency != EUrgency::Required) return false;
		Waiting.Add(Entry);
		return true;
	}

	void FQueue::Start(const FEntry& Entry)
	{
		Speaking = Entry;
		LastSaid.Add(Entry.Line, Now);
		Pause = 0.f;
		bChanged = true;
	}

	bool FQueue::Step(float Dt)
	{
		Now += Dt;
		for (FEntry& Entry : Waiting) Entry.Age += Dt;
		Waiting.RemoveAll([this](const FEntry& E) { return E.Line->Urgency != EUrgency::Required && E.Age > StaleSeconds; });
		if (Speaking.Line)
		{
			Speaking.Seconds -= Dt;
			if (Speaking.Seconds <= 0.f)
			{
				Speaking = FEntry();
				Pause = Gap;
				bChanged = true;
			}
		}
		else if (Pause > 0.f) Pause -= Dt;
		if (!Speaking.Line && Pause <= 0.f && Waiting.Num() > 0)
		{
			const FEntry Next = Waiting[0];
			Waiting.RemoveAt(0);
			Start(Next);
		}
		const bool bResult = bChanged;
		bChanged = false;
		return bResult;
	}

	bool FQueue::IsRequiredPending() const
	{
		return (Speaking.Line && Speaking.Line->Urgency == EUrgency::Required)
			|| Waiting.ContainsByPredicate([](const FEntry& E) { return E.Line->Urgency == EUrgency::Required; });
	}
}
