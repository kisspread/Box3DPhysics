// Box3DPhysics - placeable actor spawning box3d ragdolls (port of shared/human.c).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Box3DRagdollActor.generated.h"

class UBox3DWorldSubsystem;

/**
 * Recreates the official box3d ragdoll (shared/human.c CreateHuman):
 * 14 capsule bones, spherical joints (cone/twist limits) for spine/hips/shoulders,
 * revolute joints (angle limits) for knees/elbows, spring + friction motor on every joint.
 */
UCLASS(BlueprintType, hidecategories = (Collision, Rendering))
class BOX3DPHYSICS_API ABox3DRagdollActor : public AActor
{
	GENERATED_BODY()

public:
	ABox3DRagdollActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** Number of ragdolls to spawn in a row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll", meta = (ClampMin = "1"))
	int32 Count = 1;

	/** Spacing between ragdolls in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll")
	float Spacing = 200.0f;

	/** Height above the actor location where ragdolls spawn (sample: 2 m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll")
	float StartHeight = 200.0f;

	/** Apply a random angular impulse to the spine at spawn (sample: Human_ApplyRandomAngularImpulse). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll")
	bool bRandomAngularImpulse = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll", meta = (EditCondition = "bRandomAngularImpulse"))
	float ImpulseMagnitude = 10.0f;

	/** Joint friction motor torque (sample default 5). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll")
	float JointFrictionTorque = 5.0f;

	/** Joint spring hertz (sample default 1; 0 disables springs). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll")
	float JointHertz = 1.0f;

	/** Joint spring damping ratio (sample default 0.7). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll")
	float JointDamping = 0.7f;

	/** Color instances by speed/sleep state (applied to the whole world subsystem). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll")
	bool bEnableStateColoring = true;

	/** Let physics instances cast shadows (perf cost; applied to the whole world subsystem). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Ragdoll")
	bool bCastShadow = false;

private:
	void ApplyToggles();
	void SpawnRagdoll(UBox3DWorldSubsystem* Sub, const FVector& Origin, int32 GroupId);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	bool bAppliedColoring = true;
	bool bAppliedShadow = false;
	bool bTogglesInitialized = false;
};
