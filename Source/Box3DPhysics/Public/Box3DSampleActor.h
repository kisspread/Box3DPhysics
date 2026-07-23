// Box3DPhysics - placeable actor recreating official box3d samples.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Box3DSampleActor.generated.h"

class UBox3DWorldSubsystem;

UENUM(BlueprintType)
enum class EBox3DSample : uint8
{
	/** Stacking/Box Stack: 40-box tall tower. */
	BoxTower,
	/** Stacking/Dominoes: concentric rings of dominoes, first one gets an impulse. */
	Dominoes,
	/** Joints/Ball and Chain: 32-link spherical-joint chain with a wrecking ball. */
	BallAndChain,
	/** Joints/Bridge: 150-plank spring bridge suspended between two anchors. */
	Bridge,
	/** Continuous/Bullet vs Stack: CCD bullet sphere vs box stack and thin wall. */
	BulletStack,
	/** Events/Sensor Visit: box falls through a sensor volume, touch is visualized. */
	SensorVisit,
	/** Character/Mover playground: ramp, stairs, pushable boxes (use with ABox3DCharacterPawn). */
	CharacterPlayground,
	/** Benchmark/Washer: kinematic compound-hull drum (36 wall + 4 spoke hulls) churning 8000 boxes. */
	Washer,
	/** Bodies/Gyroscopic Torque: weightless rod+paddle compound spinning about its intermediate axis (Dzhanibekov effect). */
	GyroscopicTorque
};

/**
 * Recreates one official box3d sample at the actor location.
 * All layout parameters are ported from the box3d samples (meters -> cm).
 */
UCLASS(BlueprintType, hidecategories = (Collision, Rendering))
class BOX3DPHYSICS_API ABox3DSampleActor : public AActor
{
	GENERATED_BODY()

public:
	ABox3DSampleActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Sample")
	EBox3DSample Sample = EBox3DSample::BoxTower;

	/** Height above the actor location where the sample is built, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Sample")
	float StartHeight = 100.0f;

	/** BulletStack: automatically re-launch the bullet every few seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Sample")
	bool bRepeatLaunch = true;

	/** Color instances by speed/sleep state (applied to the whole world subsystem). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Sample")
	bool bEnableStateColoring = true;

	/** Let physics instances cast shadows (perf cost; applied to the whole world subsystem). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Sample")
	bool bCastShadow = false;

	/** Washer: drum wall color (constant lit material built at runtime). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D Sample")
	FColor WasherColor = FColor(30, 100, 255);

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	/** Apply toggle properties to the subsystem. Safe when the world/buckets don't exist yet. */
	void ApplyToggles();

	void BuildBoxTower(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void BuildDominoes(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void BuildBallAndChain(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void BuildBridge(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void BuildBulletStack(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void BuildSensorVisit(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void BuildCharacterPlayground(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void BuildWasher(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void BuildGyroscopicTorque(UBox3DWorldSubsystem* Sub, const FVector& Origin);
	void LaunchBullet();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	/** Washer drum visual (kinematic compound hull body has no ISM instance). */
	UPROPERTY(Transient)
	TObjectPtr<class UProceduralMeshComponent> WasherMesh;

	/** Washer drum body id in the subsystem (INDEX_NONE when not a Washer scene). */
	int32 WasherBodyId = INDEX_NONE;

	/** GyroscopicTorque body id (for the angular-velocity debug arrow). */
	int32 GyroBodyId = INDEX_NONE;

	UBox3DWorldSubsystem* Subsystem = nullptr;
	FVector SampleOrigin = FVector::ZeroVector;
	float LaunchTimer = 0.0f;
	int32 LaunchCount = 0;

	// Cached last-applied values for tick polling (covers in-PIE edits).
	bool bAppliedColoring = true;
	bool bAppliedShadow = false;
	bool bTogglesInitialized = false;
};
