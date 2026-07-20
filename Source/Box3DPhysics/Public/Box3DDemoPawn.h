// Box3DPhysics - plugin-built-in demo pawn: third-person mover + physics interaction.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "B3CharacterMover.h"
#include "Box3DDemoPawn.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UBox3DWorldSubsystem;

/**
 * Plugin-provided third-person pawn driven by FB3CharacterMover (no UE collision;
 * box3d does the physics). WASD move, Space jump, Shift sprint, mouse look.
 * Interactions: Shift + LMB fires a bullet sphere; RMB (hold) grabs and drags a
 * dynamic body with a soft motor joint (box3d sample scheme), release to drop.
 *
 * Input: binds the classic legacy names (MoveForward/MoveRight/Turn/LookUp/Jump/
 * Sprint/Fire/Grab). If the project's DefaultInput.ini already defines them
 * (scale/sign honored), those are used; missing mappings are registered at
 * runtime via UPlayerInput::AddEngineDefined*Mapping so the plugin works
 * out-of-the-box in any project.
 */
UCLASS(BlueprintType)
class BOX3DPHYSICS_API ABox3DDemoPawn : public APawn
{
	GENERATED_BODY()

public:
	ABox3DDemoPawn();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

protected:
	void MoveForward(float Value);
	void MoveRight(float Value);
	void Turn(float Value);
	void LookUp(float Value);
	void JumpPressed();
	void SprintPressed();
	void SprintReleased();
	void FirePressed();
	void GrabPressed();
	void GrabReleased();

	/** Aim ray: camera position + forward (crosshair). Uses the real cursor
	 *  deprojection only while the mouse cursor is shown (Ctrl held). */
	bool GetAimRay(FVector& OutOrigin, FVector& OutDirection) const;
	UBox3DWorldSubsystem* GetPhysicsSubsystem() const;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UCapsuleComponent> Capsule;

	/** Visible body mesh (engine capsule), matches the mover capsule dimensions. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USpringArmComponent> SpringArm;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UCameraComponent> Camera;

	/** Projectile speed (cm/s). Samples use 20 m/s. */
	UPROPERTY(EditAnywhere, Category = "Box3D Demo")
	float FireSpeed = 2000.0f;

	/** Projectile radius (cm). Samples use 0.25 m. */
	UPROPERTY(EditAnywhere, Category = "Box3D Demo")
	float FireRadius = 25.0f;

	/** Max grab ray distance (cm). */
	UPROPERTY(EditAnywhere, Category = "Box3D Demo")
	float GrabMaxDistance = 10000.0f;

	/** Grab spring hertz (samples: 7.5; lower = softer feel). */
	UPROPERTY(EditAnywhere, Category = "Box3D Demo")
	float GrabHertz = 5.0f;

	/** Grab spring damping ratio (1.0 = critically damped). */
	UPROPERTY(EditAnywhere, Category = "Box3D Demo")
	float GrabDampingRatio = 1.0f;

	/** Grab max force as multiple of m*g (samples: 100; 5 lifts a ragdoll limb without whipping). */
	UPROPERTY(EditAnywhere, Category = "Box3D Demo")
	float GrabMaxForceScale = 5.0f;

	FB3CharacterMover Mover;
	FVector2D MoveInput = FVector2D::ZeroVector;
	bool bSprintHeld = false;
	bool bMoverReady = false;
	/** True while Ctrl is held and the mouse cursor is shown for hover picking. */
	bool bCursorShown = false;
};
