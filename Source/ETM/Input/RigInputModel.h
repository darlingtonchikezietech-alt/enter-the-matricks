// Turns raw controller values into rig commands under either control scheme, and keeps the
// accidental-vent counters. No engine input classes are used here, so every rule can be covered
// by automation tests (Input/Tests/RigInputTest.cpp).
// Spec: bible section 4 "Input mapping", P-11, P-12. Owned by T-0012.
#pragma once

#include "CoreMinimal.h"
#include "Input/RigInputTypes.h"

namespace ETMInput
{
	struct FTuning
	{
		float GripVentThreshold = 0.85f;  // P-12: vent only above this analog grip value...
		float GripVentHoldSeconds = 0.1f; // ...held for this long
		float GripVentRelease = 0.75f;    // closes below this, so a grip hovering at the threshold does not flicker
		float TriggerPress = 0.5f;
		float TriggerRelease = 0.4f;
		float ShortVentSeconds = 0.3f;    // a vent shorter than this counts as suspect in the statistics
	};

	/** One frame of controller state. Left stick and right stick axes are deliberately absent (P-11). */
	struct FRawInput
	{
		float LeftTrigger = 0.f;
		float RightTrigger = 0.f;
		float LeftGrip = 0.f;
		float RightGrip = 0.f;
		bool bLeftPrimary = false;     // X
		bool bRightPrimary = false;    // A
		bool bLeftSecondary = false;   // Y
		bool bRightSecondary = false;  // B
		bool bLeftStickClick = false;
		bool bRightStickClick = false;
		bool bMenu = false;
	};

	/** What the rig should do this frame. The "Pressed" fields are true for one frame only. */
	struct FCommands
	{
		bool bFireLeft = false;
		bool bFireRight = false;
		bool bVentLeft = false;
		bool bVentRight = false;
		bool bBracePressed = false;
		bool bConfirmPressed = false;
		bool bPausePressed = false;
		/** P-35: B fires the right missile pod, Y the left, in both schemes, unless a prompt takes B/Y as confirm. */
		bool bMissileLeftPressed = false;
		bool bMissileRightPressed = false;
	};

	/** P-12 grip gate: opens after the grip has stayed above the threshold for the hold time. */
	struct FGripGate
	{
		float TimeAbove = 0.f;
		bool bOpen = false;

		bool Step(float Grip, float Dt, const FTuning& T)
		{
			if (bOpen)
			{
				if (Grip < T.GripVentRelease)
				{
					bOpen = false;
					TimeAbove = 0.f;
				}
			}
			else if (Grip >= T.GripVentThreshold)
			{
				TimeAbove += Dt;
				bOpen = TimeAbove >= T.GripVentHoldSeconds;
			}
			else
			{
				TimeAbove = 0.f;
			}
			return bOpen;
		}
	};

	/** Analog trigger with a little hysteresis so a half-pulled trigger does not chatter. */
	struct FTriggerLatch
	{
		bool bHeld = false;

		bool Step(float Value, const FTuning& T)
		{
			bHeld = bHeld ? Value >= T.TriggerRelease : Value >= T.TriggerPress;
			return bHeld;
		}
	};

	class FRouter
	{
	public:
		FTuning Tuning;

		ERigControlScheme GetScheme() const { return Scheme; }

		/** Switching scheme closes both vents and forgets button history, so nothing carries across. */
		void SetScheme(ERigControlScheme NewScheme)
		{
			if (NewScheme == Scheme) return;
			CloseVent(0);
			CloseVent(1);
			Scheme = NewScheme;
			Gates[0] = Gates[1] = FGripGate();
			bPrevBrace = bPrevConfirm = bPrevMenu = true; // a button held through the switch must be released first
			bPrevSecondary[0] = bPrevSecondary[1] = true;
		}

		/**
		 * While a contextual objective prompt is shown, B/Y confirm it instead of firing missiles (bible section 4).
		 * A button held across the change must be released first, so one press never does both: Step records the
		 * raw B/Y state every frame, so a held button already counts as "was down".
		 */
		void SetPromptActive(bool bActive) { bPromptActive = bActive; }
		bool IsPromptActive() const { return bPromptActive; }

		const FRigVentStats& GetStats(ERigControlScheme ForScheme) const { return Stats[static_cast<int32>(ForScheme)]; }
		void ResetStats() { Stats[0] = Stats[1] = FRigVentStats(); }

		/** Toggle-to-vent (bible section 11): one press opens the vent, the next closes it, and firing closes it too. */
		bool bToggleVent = false;
		/** Each hand works the other side's cannon and missile pod. */
		bool bSwapHands = false;
		/** The settings are open on the pause panel, so the buttons move through them instead (T-0082). */
		bool bPauseSettingsOpen = false;

		/**
		 * One frame while the world is paused (T-0059). Nothing reaches the rig: vents close, triggers drop and
		 * no statistics run. Button history keeps up, so a button held through the pause does not fire on resume.
		 * Returns the pause-panel choice for this frame; bMenuPressed reports the menu button separately.
		 */
		ERigPauseMenuAction StepPaused(const FRawInput& In, bool& bMenuPressed)
		{
			CloseVent(0);
			CloseVent(1);
			Gates[0] = Gates[1] = FGripGate();
			Triggers[0] = Triggers[1] = FTriggerLatch();

			bVentLatched[0] = bVentLatched[1] = false;
			bPrevVentInput[0] = bPrevVentInput[1] = true;

			const bool bTrigger = FMath::Max(In.LeftTrigger, In.RightTrigger) >= (bPrevPauseTrigger ? Tuning.TriggerRelease : Tuning.TriggerPress);
			const bool bPrimary = In.bLeftPrimary || In.bRightPrimary;
			const bool bSecondary = In.bLeftSecondary || In.bRightSecondary;

			ERigPauseMenuAction Action = ERigPauseMenuAction::None;
			if (In.bLeftStickClick && !bPrevPauseStick[0]) Action = ERigPauseMenuAction::Settings;
			else if (bPauseSettingsOpen)
			{
				if (bTrigger && !bPrevPauseTrigger) Action = In.LeftTrigger > In.RightTrigger ? ERigPauseMenuAction::SettingsLess : ERigPauseMenuAction::SettingsMore;
				else if (bPrimary && !bPrevPausePrimary) Action = ERigPauseMenuAction::SettingsDown;
				else if (bSecondary && !bPrevPauseSecondary) Action = ERigPauseMenuAction::SettingsUp;
			}
			else if (bTrigger && !bPrevPauseTrigger) Action = ERigPauseMenuAction::Resume;
			else if (bPrimary && !bPrevPausePrimary) Action = ERigPauseMenuAction::Recenter;
			else if (bSecondary && !bPrevPauseSecondary) Action = ERigPauseMenuAction::ForwardReAnchor;
			else if (In.bRightStickClick && !bPrevPauseStick[1]) Action = ERigPauseMenuAction::MainMenu;
			bMenuPressed = In.bMenu && !bPrevMenu;

			bPrevPauseTrigger = bTrigger;
			bPrevPausePrimary = bPrimary;
			bPrevPauseSecondary = bSecondary;
			bPrevPauseStick[0] = In.bLeftStickClick;
			bPrevPauseStick[1] = In.bRightStickClick;
			bPrevBrace = IsBraceDown(In);
			bPrevConfirm = bSecondary;
			bPrevSecondary[0] = In.bLeftSecondary;
			bPrevSecondary[1] = In.bRightSecondary;
			bPrevMenu = In.bMenu;
			return Action;
		}

		/** Call when the world pauses: anything already held must be released before it counts on the panel. */
		void BeginPause()
		{
			bPrevPauseTrigger = bPrevPausePrimary = bPrevPauseSecondary = bPrevPauseStick[0] = bPrevPauseStick[1] = true;
		}

		/** Advances one frame and returns the commands for it. */
		FCommands Step(const FRawInput& Hands, float Dt)
		{
			const FRawInput In = bSwapHands ? Swapped(Hands) : Hands;
			FCommands Out;
			FRigVentStats& S = Stats[static_cast<int32>(Scheme)];
			S.PlaySeconds += Dt;

			Out.bFireLeft = Triggers[0].Step(In.LeftTrigger, Tuning);
			Out.bFireRight = Triggers[1].Step(In.RightTrigger, Tuning);

			bool bBrace = false;
			if (Scheme == ERigControlScheme::GripVent)
			{
				// The trigger wins (T-0072): players clench the handles while they shoot, and in a headset run a
				// grip held at 1.0 silenced the gun through five trigger pulls. Gripping vents between bursts.
				const bool bGripLeft = Gates[0].Step(In.LeftGrip, Dt, Tuning);
				const bool bGripRight = Gates[1].Step(In.RightGrip, Dt, Tuning);
				Out.bVentLeft = bGripLeft && !Out.bFireLeft;
				Out.bVentRight = bGripRight && !Out.bFireRight;
			}
			else
			{
				Out.bVentLeft = In.bLeftPrimary;
				Out.bVentRight = In.bRightPrimary;
			}
			if (bToggleVent)
			{
				const bool bInput[2] = { Scheme == ERigControlScheme::GripVent ? Gates[0].bOpen : In.bLeftPrimary,
					Scheme == ERigControlScheme::GripVent ? Gates[1].bOpen : In.bRightPrimary };
				Out.bVentLeft = StepVentLatch(0, bInput[0], Out.bFireLeft);
				Out.bVentRight = StepVentLatch(1, bInput[1], Out.bFireRight);
			}
			else
			{
				bVentLatched[0] = bVentLatched[1] = false;
			}
			bBrace = IsBraceDown(In);

			TrackVent(0, Out.bVentLeft, Out.bFireLeft, Dt, S);
			TrackVent(1, Out.bVentRight, Out.bFireRight, Dt, S);

			// B/Y: the objective interaction while its prompt is shown (bible section 4), otherwise the missile pods
			// (P-35). Both schemes leave B/Y free: A/X are brace (grip scheme) or vent (button scheme).
			const bool bConfirm = bPromptActive && (In.bRightSecondary || In.bLeftSecondary);
			if (!bPromptActive)
			{
				Out.bMissileLeftPressed = In.bLeftSecondary && !bPrevSecondary[0];
				Out.bMissileRightPressed = In.bRightSecondary && !bPrevSecondary[1];
			}

			Out.bBracePressed = bBrace && !bPrevBrace;
			Out.bConfirmPressed = bConfirm && !bPrevConfirm;
			Out.bPausePressed = In.bMenu && !bPrevMenu;
			bPrevBrace = bBrace;
			bPrevConfirm = In.bRightSecondary || In.bLeftSecondary;
			bPrevSecondary[0] = In.bLeftSecondary;
			bPrevSecondary[1] = In.bRightSecondary;
			bPrevMenu = In.bMenu;
			return Out;
		}

	private:
		static FRawInput Swapped(const FRawInput& In)
		{
			FRawInput Out = In;
			::Swap(Out.LeftTrigger, Out.RightTrigger);
			::Swap(Out.LeftGrip, Out.RightGrip);
			::Swap(Out.bLeftPrimary, Out.bRightPrimary);
			::Swap(Out.bLeftSecondary, Out.bRightSecondary);
			::Swap(Out.bLeftStickClick, Out.bRightStickClick);
			return Out;
		}

		bool StepVentLatch(int32 Hand, bool bInput, bool bFiring)
		{
			if (bInput && !bPrevVentInput[Hand]) bVentLatched[Hand] = !bVentLatched[Hand];
			bPrevVentInput[Hand] = bInput;
			if (bFiring) bVentLatched[Hand] = false; // the trigger wins, as with a held grip (T-0072)
			return bVentLatched[Hand];
		}

		bool IsBraceDown(const FRawInput& In) const
		{
			return Scheme == ERigControlScheme::GripVent ? (In.bLeftPrimary || In.bRightPrimary) : (In.bLeftStickClick || In.bRightStickClick);
		}

		void TrackVent(int32 Hand, bool bVenting, bool bFiring, float Dt, FRigVentStats& S)
		{
			if (bVenting && !bVentOpen[Hand])
			{
				bVentOpen[Hand] = true;
				VentTime[Hand] = 0.f;
				bVentSuspect[Hand] = bFiring;
				++S.VentActivations;
				if (bFiring) ++S.VentsWhileFiring;
			}
			else if (bVenting)
			{
				VentTime[Hand] += Dt;
			}
			else if (bVentOpen[Hand])
			{
				FinishVent(Hand, S);
			}
		}

		void FinishVent(int32 Hand, FRigVentStats& S)
		{
			bVentOpen[Hand] = false;
			if (VentTime[Hand] < Tuning.ShortVentSeconds)
			{
				++S.ShortVents;
				bVentSuspect[Hand] = true;
			}
			if (bVentSuspect[Hand]) ++S.SuspectVents;
		}

		void CloseVent(int32 Hand)
		{
			if (bVentOpen[Hand]) FinishVent(Hand, Stats[static_cast<int32>(Scheme)]);
		}

		ERigControlScheme Scheme = ERigControlScheme::GripVent;
		FGripGate Gates[2];
		FTriggerLatch Triggers[2];
		FRigVentStats Stats[2];
		float VentTime[2] = { 0.f, 0.f };
		bool bVentOpen[2] = { false, false };
		bool bVentSuspect[2] = { false, false };
		bool bPrevBrace = false;
		bool bPrevConfirm = false;
		bool bPrevMenu = false;
		bool bPrevSecondary[2] = { false, false }; // Y, B: missile edges
		bool bPromptActive = false;
		bool bPrevPauseTrigger = true;
		bool bPrevPausePrimary = true;
		bool bPrevPauseSecondary = true;
		bool bPrevPauseStick[2] = { true, true };
		bool bVentLatched[2] = { false, false };
		bool bPrevVentInput[2] = { false, false };
	};
}
