#include "Player/XRSeatedRigPawn.h"
#include "Player/SeatedCalibration.h"
#include "Player/AimAidModel.h"
#include "Bosses/Base/BossBase.h"
#include "Settings/PlayOptions.h"
#include "Player/CalibrationSaveGame.h"
#include "ETM.h"
#include "Camera/CameraComponent.h"
#include "MotionControllerComponent.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CoreDelegates.h"
#include "Weapons/CannonComponent.h"
#include "Weapons/Feedback/CannonFeedbackComponent.h"
#include "Weapons/MissileLockComponent.h"
#include "Weapons/MissilePodComponent.h"
#include "UI/MissileHudComponent.h"
#include "Weapons/Feedback/MissileFeedbackComponent.h"
#include "UI/HUDPresenterComponent.h"
#include "Save/ETMSaveStore.h"
#include "Combat/DefenseComponent.h"
#include "Combat/IntegrityComponent.h"

AXRSeatedRigPawn::AXRSeatedRigPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics; // aim before cannons tick

	// The view comes from the headset only: no controller rotation is ever applied to the pawn.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	VROrigin = CreateDefaultSubobject<USceneComponent>(TEXT("VROrigin"));
	VROrigin->SetupAttachment(RootComponent);

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(VROrigin);
	Camera->bLockToHmd = true; // headset controls the viewpoint directly; no code moves it
	Camera->bUsePawnControlRotation = false;

	LeftController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftController"));
	LeftController->SetupAttachment(VROrigin);
	LeftController->SetTrackingMotionSource(FName(TEXT("Left")));

	RightController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightController"));
	RightController->SetupAttachment(VROrigin);
	RightController->SetTrackingMotionSource(FName(TEXT("Right")));

	RigFrame = CreateDefaultSubobject<USceneComponent>(TEXT("RigFrame"));
	RigFrame->SetupAttachment(RootComponent);

	// Prototype mount positions (cm, relative to rig root at seat height). Tune in T-0008 blockout.
	// 65 cm out to each side (was 45) so the cannons read as being at the player's sides (owner, T-0056).
	LeftMount = CreateDefaultSubobject<USceneComponent>(TEXT("LeftMount"));
	LeftMount->SetupAttachment(RigFrame);
	LeftMount->SetRelativeLocation(FVector(15.f, -65.f, 95.f));

	RightMount = CreateDefaultSubobject<USceneComponent>(TEXT("RightMount"));
	RightMount->SetupAttachment(RigFrame);
	RightMount->SetRelativeLocation(FVector(15.f, 65.f, 95.f));

	LeftCannon = CreateDefaultSubobject<UCannonComponent>(TEXT("LeftCannon"));
	LeftCannon->SetupAttachment(LeftMount);

	RightCannon = CreateDefaultSubobject<UCannonComponent>(TEXT("RightCannon"));
	RightCannon->SetupAttachment(RightMount);

	// Shot feedback rides on each cannon, so recoil moves the weapon and never the camera (bible section 11).
	LeftFeedback = CreateDefaultSubobject<UCannonFeedbackComponent>(TEXT("LeftFeedback"));
	LeftFeedback->SetupAttachment(LeftCannon);
	LeftFeedback->bLeftHand = true;
	RightFeedback = CreateDefaultSubobject<UCannonFeedbackComponent>(TEXT("RightFeedback"));
	RightFeedback->SetupAttachment(RightCannon);
	RightFeedback->bLeftHand = false;

	LeftMissileLock = CreateDefaultSubobject<UMissileLockComponent>(TEXT("LeftMissileLock"));
	LeftMissileLock->SetCannon(LeftCannon);
	RightMissileLock = CreateDefaultSubobject<UMissileLockComponent>(TEXT("RightMissileLock"));
	RightMissileLock->SetCannon(RightCannon);
	LeftMissilePod = CreateDefaultSubobject<UMissilePodComponent>(TEXT("LeftMissilePod"));
	LeftMissilePod->SetCannon(LeftCannon);
	LeftMissilePod->SetLock(LeftMissileLock);
	RightMissilePod = CreateDefaultSubobject<UMissilePodComponent>(TEXT("RightMissilePod"));
	RightMissilePod->SetCannon(RightCannon);
	RightMissilePod->SetLock(RightMissileLock);
	LeftMissileFeedback = CreateDefaultSubobject<UMissileFeedbackComponent>(TEXT("LeftMissileFeedback"));
	LeftMissileFeedback->SetupAttachment(LeftCannon);
	LeftMissileFeedback->bLeftHand = true;
	LeftMissileFeedback->SetSources(LeftMissilePod, LeftMissileLock);
	RightMissileFeedback = CreateDefaultSubobject<UMissileFeedbackComponent>(TEXT("RightMissileFeedback"));
	RightMissileFeedback->SetupAttachment(RightCannon);
	RightMissileFeedback->bLeftHand = false;
	RightMissileFeedback->SetSources(RightMissilePod, RightMissileLock);
	MissileHud = CreateDefaultSubobject<UMissileHudComponent>(TEXT("MissileHud"));
	MissileHud->SetupAttachment(RootComponent);

	HUD = CreateDefaultSubobject<UHUDPresenterComponent>(TEXT("HUD"));
	HUD->SetupAttachment(RootComponent);

	Defense = CreateDefaultSubobject<UDefenseComponent>(TEXT("Defense"));
	RigIntegrity = CreateDefaultSubobject<UIntegrityComponent>(TEXT("RigIntegrity"));
	RigIntegrity->MaxIntegrity = 300.f;
	RigIntegrity->bIsRig = true;
}

void AXRSeatedRigPawn::BeginPlay()
{
	Super::BeginPlay();

	LeftAimOffset = ETMSeated::ClampAimOffset(LeftAimOffset);
	RightAimOffset = ETMSeated::ClampAimOffset(RightAimOffset);
	LoadCalibration();

	if (UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
	{
		// Local is the seated tracking origin and is supported by every OpenXR runtime.
		UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::Local);
	}

	// A system-level recenter (headset menu) shifts tracking space under us; re-seat the player when it happens.
	SystemRecenterHandle = FCoreDelegates::VRHeadsetRecenter.AddUObject(this, &AXRSeatedRigPawn::HandleSystemRecenter);
}

void AXRSeatedRigPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FCoreDelegates::VRHeadsetRecenter.Remove(SystemRecenterHandle);
	SystemRecenterHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

void AXRSeatedRigPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bAutoCalibrateOnStart && !bSeatCalibrated)
	{
		Recenter(); // no effect until the headset reports a pose
	}

	// Looking at a target never aims a cannon; only the controllers do (bible section 4).
	UpdateCannonAim(true, DeltaSeconds);
	UpdateCannonAim(false, DeltaSeconds);
	if (!AimOverride[0].IsNearlyZero()) LeftCannon->SetAimDirection(AimOverride[0]);
	if (!AimOverride[1].IsNearlyZero()) RightCannon->SetAimDirection(AimOverride[1]);
}

void AXRSeatedRigPawn::UpdateCannonAim(bool bLeftHand, float DeltaSeconds)
{
	const FETMSettings& Options = UETMPlayOptions::Get(this);
	const UMotionControllerComponent* Hand = bLeftHand ? LeftController : RightController;
	const bool bLeftCannon = bLeftHand != Options.bSwapHands;
	UCannonComponent* Cannon = bLeftCannon ? LeftCannon : RightCannon;
	const FRotator& Offset = bLeftHand ? LeftAimOffset : RightAimOffset; // belongs to how that hand holds its controller
	// When a controller loses tracking the cannon holds its last aim instead of snapping to a stale pose.
	if (!Hand || !Cannon || !Hand->IsTracked()) return;
	const FQuat Aim = Hand->GetComponentQuat() * Offset.Quaternion();
	FVector& Smoothed = SmoothedAim[bLeftHand ? 0 : 1];
	Smoothed = ETMAimAid::Smooth(Smoothed, Aim.GetForwardVector(), Options.AimSmoothing, DeltaSeconds);
	FVector Direction = Smoothed;
	if (Options.bTargetAssistance)
	{
		Direction = ETMAimAid::Assist(Smoothed, FindAssistDirection(Cannon, bLeftCannon ? LeftMissileLock : RightMissileLock, Smoothed));
	}
	Cannon->SetAimDirection(Direction);
}

FVector AXRSeatedRigPawn::FindAssistDirection(const UCannonComponent* Cannon, const UMissileLockComponent* Lock, const FVector& Aim) const
{
	const FVector From = Cannon->GetComponentLocation();
	const AEnemyBase* Enemy = Lock ? Lock->FindEnemyAlong(From, Aim, ETMAimAid::AssistConeDeg) : nullptr;
	const ABossBase* Boss = Cast<ABossBase>(Enemy);
	if (!Enemy || (Boss && !Boss->HasOpenTarget())) return FVector::ZeroVector; // shut armour takes nothing
	return Enemy->GetAimPoint() - From;
}

void AXRSeatedRigPawn::SetSeatHeight(float Cm)
{
	const float Change = Cm - SeatHeight;
	if (FMath::IsNearlyZero(Change)) return;
	SeatHeight = Cm;
	if (VROrigin) VROrigin->AddRelativeLocation(FVector(0.f, 0.f, Change));
	OnCalibrationChanged.Broadcast();
}

void AXRSeatedRigPawn::SetTrigger(bool bLeft, bool bHeld)
{
	if (UCannonComponent* C = bLeft ? LeftCannon.Get() : RightCannon.Get()) C->SetTriggerHeld(bHeld);
}

void AXRSeatedRigPawn::SetVent(bool bLeft, bool bHeld)
{
	if (UCannonComponent* C = bLeft ? LeftCannon.Get() : RightCannon.Get()) C->SetVentHeld(bHeld);
}

bool AXRSeatedRigPawn::FireMissile(bool bLeft)
{
	UMissilePodComponent* Pod = bLeft ? LeftMissilePod : RightMissilePod;
	return Pod && Pod->Fire() != nullptr;
}

bool AXRSeatedRigPawn::ActivateBrace()
{
	return Defense ? Defense->TryActivateBrace() : false;
}

bool AXRSeatedRigPawn::GetHeadPoseInTracking(FTransform& OutHead) const
{
	if (!UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
	{
		return false;
	}
	FRotator Rotation;
	FVector Position;
	UHeadMountedDisplayFunctionLibrary::GetOrientationAndPosition(Rotation, Position);
	if (Rotation.IsNearlyZero() && Position.IsNearlyZero())
	{
		return false; // the runtime has not delivered a pose yet
	}
	OutHead = FTransform(Rotation, Position);
	return true;
}

bool AXRSeatedRigPawn::Recenter()
{
	FTransform Head;
	if (!VROrigin || !GetHeadPoseInTracking(Head)) return false;
	VROrigin->SetRelativeTransform(ETMSeated::SolveSeatRecenter(Head, DesignEyeLocation + FVector(0.f, 0.f, SeatHeight), VROrigin->GetRelativeTransform()));
	bSeatCalibrated = true;
	OnCalibrationChanged.Broadcast();
	return true;
}

bool AXRSeatedRigPawn::ForwardReAnchor()
{
	FTransform Head;
	if (!VROrigin || !GetHeadPoseInTracking(Head)) return false;
	VROrigin->SetRelativeTransform(ETMSeated::SolveForwardReAnchor(Head, VROrigin->GetRelativeTransform()));
	OnCalibrationChanged.Broadcast();
	return true;
}

void AXRSeatedRigPawn::HandleSystemRecenter()
{
	bSeatCalibrated = false; // Tick re-seats the player on the next tracked frame
}

void AXRSeatedRigPawn::SetAimOffset(bool bLeft, FRotator Offset)
{
	(bLeft ? LeftAimOffset : RightAimOffset) = ETMSeated::ClampAimOffset(Offset);
	OnCalibrationChanged.Broadcast();
}

void AXRSeatedRigPawn::ResetAimOffsets()
{
	const AXRSeatedRigPawn* Defaults = GetClass()->GetDefaultObject<AXRSeatedRigPawn>();
	LeftAimOffset = ETMSeated::ClampAimOffset(Defaults->LeftAimOffset);
	RightAimOffset = ETMSeated::ClampAimOffset(Defaults->RightAimOffset);
	OnCalibrationChanged.Broadcast();
}

bool AXRSeatedRigPawn::SaveCalibration() const
{
	UETMCalibrationSaveGame* Save = NewObject<UETMCalibrationSaveGame>();
	Save->LeftAimOffset = LeftAimOffset;
	Save->RightAimOffset = RightAimOffset;
	// Checked format with a backup copy: a damaged file can make the engine's own loader crash (T-0052).
	const bool bSaved = UETMSaveStore::SaveChecked(Save, UETMCalibrationSaveGame::SlotName());
	if (!bSaved)
	{
		UE_LOG(LogETM, Warning, TEXT("Could not write calibration save slot '%s'."), UETMCalibrationSaveGame::SlotName());
	}
	return bSaved;
}

bool AXRSeatedRigPawn::LoadCalibration()
{
	if (!UGameplayStatics::DoesSaveGameExist(UETMCalibrationSaveGame::SlotName(), UETMCalibrationSaveGame::UserIndex)
		&& !UGameplayStatics::DoesSaveGameExist(FString(UETMCalibrationSaveGame::SlotName()) + TEXT("_bak"), UETMCalibrationSaveGame::UserIndex))
	{
		return false;
	}
	const UETMCalibrationSaveGame* Save = Cast<UETMCalibrationSaveGame>(UETMSaveStore::LoadChecked(UETMCalibrationSaveGame::SlotName()));
	if (!Save || Save->Version != UETMCalibrationSaveGame::CurrentVersion)
	{
		UE_LOG(LogETM, Warning, TEXT("Calibration save slot '%s' is unreadable or from another version; using defaults."), UETMCalibrationSaveGame::SlotName());
		return false;
	}
	LeftAimOffset = ETMSeated::ClampAimOffset(Save->LeftAimOffset);
	RightAimOffset = ETMSeated::ClampAimOffset(Save->RightAimOffset);
	OnCalibrationChanged.Broadcast();
	return true;
}
