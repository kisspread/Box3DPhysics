// Box3DPhysics - placeable actor that spawns a grid of dynamic shapes for testing.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Box3DWorldSubsystem.h"
#include "Box3DDemoActor.generated.h"

UCLASS(BlueprintType, hidecategories = (Collision, Rendering))
class BOX3DPHYSICS_API ABox3DDemoActor : public AActor
{
	GENERATED_BODY()

public:
	ABox3DDemoActor();

	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo")
	EBox3DShapeType ShapeType = EBox3DShapeType::Box;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo", meta = (ClampMin = "1"))
	int32 CountX = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo", meta = (ClampMin = "1"))
	int32 CountY = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo", meta = (ClampMin = "1"))
	int32 CountZ = 5;

	/** Grid spacing in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo")
	float Spacing = 120.0f;

	/** Half-extent (box) / radius (sphere, capsule) in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo")
	float Size = 40.0f;

	/** Capsule cylinder half-height in cm (capsule only). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo")
	float CapsuleHalfHeight = 30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo")
	float Density = 1000.0f; // matches b3DefaultShapeDef (water)

	/** Height above the actor location where spawning begins, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo")
	float StartHeight = 200.0f;

	/** Color instances by speed/sleep state (applied to the whole world subsystem). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo")
	bool bEnableStateColoring = true;

	/** Let physics instances cast shadows (perf cost; applied to the whole world subsystem). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Demo")
	bool bCastShadow = false;

	virtual void Tick(float DeltaTime) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	/** Apply toggle properties to the subsystem. Safe when the world/buckets don't exist yet. */
	void ApplyToggles();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	// Cached last-applied values for tick polling (covers in-PIE edits).
	bool bAppliedColoring = true;
	bool bAppliedShadow = false;
	bool bTogglesInitialized = false;
};
