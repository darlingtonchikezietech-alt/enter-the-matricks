#include "UI/MissileHudComponent.h"
#include "Player/XRSeatedRigPawn.h"
#include "Weapons/CannonComponent.h"
#include "Weapons/MissileLockComponent.h"
#include "Weapons/MissilePodComponent.h"
#include "Enemies/Base/EnemyBase.h"
#include "Camera/CameraComponent.h"
#include "Components/TextRenderComponent.h"

namespace
{
	// One colour per arm (T-0073). Both stay clear of the arena's amber and red; the text also says L or R.
	const FColor ArmColours[2] = { FColor(40, 220, 255), FColor(255, 50, 210) }; // left cyan, right magenta
}

UMissileHudComponent::UMissileHudComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UMissileHudComponent::BeginPlay()
{
	Super::BeginPlay();
	SetupHud();
}

UTextRenderComponent* UMissileHudComponent::MakeText(const TCHAR* Name, USceneComponent* Parent, const FVector& Location, float Size, const FColor& Colour, bool bWorldSpace)
{
	UTextRenderComponent* Text = NewObject<UTextRenderComponent>(GetOwner(), MakeUniqueObjectName(GetOwner(), UTextRenderComponent::StaticClass(), Name));
	Text->SetupAttachment(Parent);
	if (bWorldSpace)
	{
		Text->SetUsingAbsoluteLocation(true);
		Text->SetUsingAbsoluteRotation(true);
	}
	Text->SetRelativeLocation(Location);
	Text->SetWorldSize(Size);
	Text->SetHorizontalAlignment(EHTA_Center);
	Text->SetVerticalAlignment(EVRTA_TextCenter);
	Text->SetTextRenderColor(Colour);
	Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Text->SetCastShadow(false);
	Text->RegisterComponent();
	return Text;
}

void UMissileHudComponent::SetupHud()
{
	if (bBuilt) return;
	Rig = Cast<AXRSeatedRigPawn>(GetOwner());
	if (!Rig || !Rig->LeftCannon || !Rig->RightCannon) return;
	bBuilt = true;
	for (int32 i = 0; i < 2; ++i)
	{
		UCannonComponent* Cannon = i == 0 ? Rig->LeftCannon.Get() : Rig->RightCannon.Get();
		FArm& Arm = Arms[i];
		Arm.PodText = MakeText(TEXT("HudMissilePod"), Cannon, PodTextOnCannon, 4.f, ArmColours[i], false);
		Arm.PodText->SetRelativeRotation(FRotator(30.f, 180.f, 0.f)); // tilted up toward the player's eyes
		Arm.Reticle = MakeText(TEXT("HudMissileReticle"), this, FVector::ZeroVector, 30.f, ArmColours[i], true);
		Arm.Reticle->SetVisibility(false);
	}
	AdvanceHud();
}

void UMissileHudComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AdvanceHud();
}

void UMissileHudComponent::AdvanceHud()
{
	if (!bBuilt || !Rig) return;
	const FVector Head = Rig->Camera ? Rig->Camera->GetComponentLocation() : Rig->GetActorLocation();
	UpdateArm(Arms[0], true, Head);
	UpdateArm(Arms[1], false, Head);
}

void UMissileHudComponent::UpdateArm(FArm& Arm, bool bLeft, const FVector& Head)
{
	const UMissilePodComponent* Pod = bLeft ? Rig->LeftMissilePod.Get() : Rig->RightMissilePod.Get();
	const UMissileLockComponent* Lock = bLeft ? Rig->LeftMissileLock.Get() : Rig->RightMissileLock.Get();

	// Pod count, with the countdown to the next missile, or to the whole pod when it is empty.
	if (Pod && Arm.PodText)
	{
		// An empty pod says so in words, not only with a zero (T-0064).
		FString Text = Pod->GetMissileCount() > 0 ? FString::Printf(TEXT("MSL %d"), Pod->GetMissileCount()) : FString(TEXT("EMPTY"));
		if (Pod->GetMissileCount() < Pod->GetCapacity())
		{
			Text += FString::Printf(TEXT("  +%ds"), FMath::CeilToInt(Pod->GetReloadSecondsLeft() - 0.01f));
		}
		if (Text != Arm.PodString)
		{
			Arm.PodString = Text;
			Arm.PodText->SetText(FText::FromString(Text));
		}
	}

	// Lock reticle on the enemy being locked: brackets close in with progress, "[L LOCK]" or "[R LOCK]" when locked.
	AEnemyBase* Target = Lock ? Lock->GetCandidate() : nullptr;
	const bool bShow = Target && Arm.Reticle;
	if (bShow)
	{
		const float Progress = Lock->GetLockProgress();
		const bool bLocked = Lock->IsLocked();
		FString Text;
		if (bLocked)
		{
			Text = bLeft ? TEXT("[L LOCK]") : TEXT("[R LOCK]");
		}
		else
		{
			const int32 Gap = FMath::Clamp(FMath::RoundToInt((1.f - Progress) * 6.f) + 1, 1, 7);
			Text = TEXT("[") + FString::ChrN(Gap, TEXT(' ')) + TEXT("]");
		}
		if (Text != Arm.ReticleString)
		{
			Arm.ReticleString = Text;
			Arm.Reticle->SetText(FText::FromString(Text));
		}
		// Both arms on one enemy: the left reticle sits a little higher so the two never overlap.
		FVector Centre = Target->GetAimPoint();
		const float Distance = FVector::Dist(Head, Centre);
		const float Size = FMath::Clamp(Distance / 100.f * ReticleSizePerMetre, 12.f, 120.f);
		if (bLeft) Centre.Z += Size * 0.9f;
		Arm.Reticle->SetWorldLocationAndRotation(Centre, (Head - Centre).Rotation());
		Arm.Reticle->SetWorldSize(Size);
	}
	if (bShow != Arm.bReticleShown && Arm.Reticle)
	{
		Arm.bReticleShown = bShow;
		Arm.Reticle->SetVisibility(bShow);
		if (!bShow) Arm.ReticleString.Reset();
	}
}

FString UMissileHudComponent::GetPodText(bool bLeft) const { return Arms[bLeft ? 0 : 1].PodString; }
FString UMissileHudComponent::GetReticleText(bool bLeft) const { return Arms[bLeft ? 0 : 1].ReticleString; }
bool UMissileHudComponent::IsReticleShown(bool bLeft) const { return Arms[bLeft ? 0 : 1].bReticleShown; }

FColor UMissileHudComponent::GetPodColour(bool bLeft) const
{
	const FArm& Arm = Arms[bLeft ? 0 : 1];
	return Arm.PodText ? Arm.PodText->TextRenderColor : FColor::Black;
}

FColor UMissileHudComponent::GetReticleColour(bool bLeft) const
{
	const FArm& Arm = Arms[bLeft ? 0 : 1];
	return Arm.Reticle ? Arm.Reticle->TextRenderColor : FColor::Black;
}

FVector UMissileHudComponent::GetReticleLocation(bool bLeft) const
{
	const FArm& Arm = Arms[bLeft ? 0 : 1];
	return Arm.Reticle ? Arm.Reticle->GetComponentLocation() : FVector::ZeroVector;
}
