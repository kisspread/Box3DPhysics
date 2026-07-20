#include "Box3DDemoPawn.h"
#include "Box3DWorldSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/StaticMesh.h"
#include "DrawDebugHelpers.h"

namespace
{
	// Legacy input names. Project DefaultInput.ini wins when present; otherwise we
	// register engine-defined mappings at runtime so the plugin is zero-config.
	void EnsureBox3DDemoInputMappings(UPlayerInput* PlayerInput)
	{
		if (!PlayerInput)
		{
			return;
		}

		bool bAdded = false;
		auto EnsureAxis = [&PlayerInput, &bAdded](FName Name, FKey Key, float Scale)
		{
			const TArray<FInputAxisKeyMapping>& Existing = PlayerInput->GetKeysForAxis(Name);
			const bool bHasKey = Existing.ContainsByPredicate([&Key](const FInputAxisKeyMapping& M) { return M.Key == Key; });
			if (!bHasKey)
			{
				UPlayerInput::AddEngineDefinedAxisMapping(FInputAxisKeyMapping(Name, Key, Scale));
				bAdded = true;
			}
		};
		auto EnsureAction = [&PlayerInput, &bAdded](FName Name, FKey Key)
		{
			const TArray<FInputActionKeyMapping>& Existing = PlayerInput->GetKeysForAction(Name);
			const bool bHasKey = Existing.ContainsByPredicate([&Key](const FInputActionKeyMapping& M) { return M.Key == Key; });
			if (!bHasKey)
			{
				UPlayerInput::AddEngineDefinedActionMapping(FInputActionKeyMapping(Name, Key));
				bAdded = true;
			}
		};

		EnsureAxis(TEXT("MoveForward"), EKeys::W, 1.0f);
		EnsureAxis(TEXT("MoveForward"), EKeys::S, -1.0f);
		EnsureAxis(TEXT("MoveRight"), EKeys::D, 1.0f);
		EnsureAxis(TEXT("MoveRight"), EKeys::A, -1.0f);
		EnsureAxis(TEXT("Turn"), EKeys::MouseX, 1.0f);
		EnsureAxis(TEXT("LookUp"), EKeys::MouseY, -1.0f);
		EnsureAction(TEXT("Jump"), EKeys::SpaceBar);
		EnsureAction(TEXT("Sprint"), EKeys::LeftShift);
		EnsureAction(TEXT("Fire"), EKeys::LeftMouseButton);
		EnsureAction(TEXT("Grab"), EKeys::RightMouseButton);

		if (bAdded)
		{
			PlayerInput->ForceRebuildingKeyMaps();
		}
	}
}

ABox3DDemoPawn::ABox3DDemoPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessPlayer = EAutoReceiveInput::Player0;

	// Visual capsule only: box3d does the collision. Mover capsule is 1.6m tall, 0.3m radius.
	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->InitCapsuleSize(30.0f, 80.0f);
	Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RootComponent = Capsule;

	// Visible body: engine capsule mesh scaled to the mover capsule (r=30cm, total height 220cm).
	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(RootComponent);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// No Capsule.uasset in Engine/BasicShapes (5.6/5.7); use Cylinder (r=50cm, h=100cm)
	// scaled to a half-height body (r=30cm, height 110cm), bottom aligned with the mover
	// capsule bottom (-110cm) so it blocks less of the view.
	BodyMesh->SetRelativeScale3D(FVector(0.6, 0.6, 1.1));
	BodyMesh->SetRelativeLocation(FVector(0.0, 0.0, -55.0));
	if (UStaticMesh* BodyMeshAsset = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
	{
		BodyMesh->SetStaticMesh(BodyMeshAsset);
	}

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(RootComponent);
	SpringArm->TargetArmLength = 500.0f;
	SpringArm->SetRelativeLocation(FVector(0.0, 0.0, 60.0));
	SpringArm->bUsePawnControlRotation = true;
	SpringArm->bDoCollisionTest = false;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm);
	Camera->bUsePawnControlRotation = false;

	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
}

void ABox3DDemoPawn::BeginPlay()
{
	Super::BeginPlay();

	UBox3DWorldSubsystem* Subsystem = GetPhysicsSubsystem();
	if (Subsystem && Subsystem->IsWorldValid())
	{
		Mover.Initialize(Subsystem->GetB3WorldId(), GetActorLocation());
		bMoverReady = true;
	}
}

void ABox3DDemoPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UBox3DWorldSubsystem* Subsystem = GetPhysicsSubsystem())
	{
		Subsystem->EndGrab();
	}
	if (bCursorShown)
	{
		if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			PC->SetShowMouseCursor(false);
		}
		bCursorShown = false;
	}
	Super::EndPlay(EndPlayReason);
}

void ABox3DDemoPawn::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// Hold Ctrl to show the mouse cursor (hover picking); release to hide and re-lock.
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		const bool bWantCursor = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl);
		if (bWantCursor != bCursorShown)
		{
			bCursorShown = bWantCursor;
			PC->SetShowMouseCursor(bCursorShown);
		}
	}

	if (UBox3DWorldSubsystem* Subsystem = GetPhysicsSubsystem())
	{
		FVector Origin, Direction;
		if (Subsystem->IsGrabbing())
		{
			if (GetAimRay(Origin, Direction))
			{
				Subsystem->UpdateGrab(Origin, Direction);
			}
		}
		else if (bCursorShown && GetAimRay(Origin, Direction))
		{
			// Hover highlight (only while Ctrl is held / cursor shown): show which
			// dynamic body the aim ray would grab.
			FVector HitPoint, BodyLocation;
			if (Subsystem->RaycastDynamicBody(Origin, Direction, GrabMaxDistance, HitPoint, BodyLocation))
			{
				DrawDebugSphere(GetWorld(), HitPoint, 8.0f, 12, FColor::Green, false, -1.0f, 0, 1.5f);
				DrawDebugSphere(GetWorld(), BodyLocation, 15.0f, 12, FColor::Yellow, false, -1.0f, 0, 1.0f);
			}
		}
	}

	if (!bMoverReady)
	{
		return;
	}

	// Camera-relative planar movement basis (UE space).
	const FRotator YawRotation(0.0f, Controller ? Controller->GetControlRotation().Yaw : GetActorRotation().Yaw, 0.0f);
	const FVector Forward = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

	Mover.SetSprint(bSprintHeld);
	Mover.SolveMove(DeltaTime, Forward, Right, MoveInput, true);

	SetActorLocation(Mover.GetLocationUE(), false, nullptr, ETeleportType::TeleportPhysics);
}

void ABox3DDemoPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		EnsureBox3DDemoInputMappings(PC->PlayerInput);
	}

	PlayerInputComponent->BindAxis("MoveForward", this, &ABox3DDemoPawn::MoveForward);
	PlayerInputComponent->BindAxis("MoveRight", this, &ABox3DDemoPawn::MoveRight);
	PlayerInputComponent->BindAxis("Turn", this, &ABox3DDemoPawn::Turn);
	PlayerInputComponent->BindAxis("LookUp", this, &ABox3DDemoPawn::LookUp);
	PlayerInputComponent->BindAction("Jump", IE_Pressed, this, &ABox3DDemoPawn::JumpPressed);
	PlayerInputComponent->BindAction("Sprint", IE_Pressed, this, &ABox3DDemoPawn::SprintPressed);
	PlayerInputComponent->BindAction("Sprint", IE_Released, this, &ABox3DDemoPawn::SprintReleased);
	PlayerInputComponent->BindAction("Fire", IE_Pressed, this, &ABox3DDemoPawn::FirePressed);
	PlayerInputComponent->BindAction("Grab", IE_Pressed, this, &ABox3DDemoPawn::GrabPressed);
	PlayerInputComponent->BindAction("Grab", IE_Released, this, &ABox3DDemoPawn::GrabReleased);
}

void ABox3DDemoPawn::MoveForward(float Value) { MoveInput.X = Value; }
void ABox3DDemoPawn::MoveRight(float Value) { MoveInput.Y = Value; }
void ABox3DDemoPawn::Turn(float Value) { AddControllerYawInput(Value); }
void ABox3DDemoPawn::LookUp(float Value)
{
	// Lock pitch while Ctrl is held (hover/drag picking) so the camera can't dive
	// into the ground when carrying a ragdoll. Yaw stays free.
	if (bCursorShown)
	{
		return;
	}
	AddControllerPitchInput(Value);
}

void ABox3DDemoPawn::JumpPressed()
{
	if (bMoverReady)
	{
		Mover.Jump();
	}
}

void ABox3DDemoPawn::SprintPressed() { bSprintHeld = true; }
void ABox3DDemoPawn::SprintReleased() { bSprintHeld = false; }

UBox3DWorldSubsystem* ABox3DDemoPawn::GetPhysicsSubsystem() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
}

bool ABox3DDemoPawn::GetAimRay(FVector& OutOrigin, FVector& OutDirection) const
{
	// Cursor visible (Ctrl held): use the real mouse deprojection for hover picking.
	if (bCursorShown)
	{
		if (const APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			if (PC->DeprojectMousePositionToWorld(OutOrigin, OutDirection))
			{
				return true;
			}
		}
	}
	// Default: crosshair = screen center = camera position + forward.
	if (Camera)
	{
		OutOrigin = Camera->GetComponentLocation();
		OutDirection = Camera->GetForwardVector();
		return true;
	}
	return false;
}

void ABox3DDemoPawn::FirePressed()
{
	// Sample convention: Shift + left click shoots.
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->IsInputKeyDown(EKeys::LeftShift))
	{
		return;
	}

	FVector Origin, Direction;
	if (!GetAimRay(Origin, Direction))
	{
		return;
	}
	if (UBox3DWorldSubsystem* Subsystem = GetPhysicsSubsystem())
	{
		// Third-person: the camera sits ~5m behind the pawn, so camera + 1.5m lands on the
		// character's head. Keep the ball exactly ON the camera ray (crosshair feel) but push
		// the spawn point forward to just past the pawn capsule (radius 30 + ball + margin).
		const float Clearance = 30.0f + FireRadius + 25.0f;
		const FVector FrontPoint = GetActorLocation() + Direction * Clearance;
		const float T = FMath::Max(FVector::DotProduct(FrontPoint - Origin, Direction), 0.0f);
		Subsystem->FireSphere(Origin + Direction * T, Direction, FireSpeed, FireRadius);
	}
}

void ABox3DDemoPawn::GrabPressed()
{
	FVector Origin, Direction;
	if (!GetAimRay(Origin, Direction))
	{
		return;
	}
	if (UBox3DWorldSubsystem* Subsystem = GetPhysicsSubsystem())
	{
		Subsystem->BeginGrab(Origin, Direction, GrabMaxDistance, GrabHertz, GrabDampingRatio, GrabMaxForceScale);
	}
}

void ABox3DDemoPawn::GrabReleased()
{
	if (UBox3DWorldSubsystem* Subsystem = GetPhysicsSubsystem())
	{
		Subsystem->EndGrab();
	}
}
