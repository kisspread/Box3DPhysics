// Box3DPhysics - world subsystem owning the b3World and HISM rendering buckets.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "box3d/box3d.h"
#include "Box3DWorldSubsystem.generated.h"

class UInstancedStaticMeshComponent;

UENUM(BlueprintType)
enum class EBox3DShapeType : uint8
{
	Box,
	Sphere,
	Capsule
};

/** Optional spawn modifiers (initial velocity, CCD bullet, sensor). */
USTRUCT(BlueprintType)
struct FB3SpawnOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector InitialVelocity = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bBullet = false;

	/** Shape becomes a sensor (overlap events, no collision response). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bSensor = false;

	/** Sleep velocity threshold in cm/s; <= 0 keeps the box3d default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float SleepThreshold = 0.0f;

	/** Enable sensor events on a non-sensor shape (visitor side). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bEnableSensorEvents = false;

	/** Spawn as a static (immovable) body. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bStatic = false;

	/** Gravity scale multiplier (box3d bodyDef.gravityScale; 0 = weightless, GyroscopicTorque). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float GravityScale = 1.0f;

	/** Initial angular velocity in deg/s, UE axis convention. Pseudovector: converted with
	 *  the reflection sign (w_b3 = -M * w_ue), same as SpawnKinematicHullCompound. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector InitialAngularVelocity = FVector::ZeroVector;
};

/** One extra ISM visual attached to a compound body (shape bucket + body-local offset). */
struct FB3VisualAttachment
{
	EBox3DShapeType Type = EBox3DShapeType::Box;
	/** Body-local UE transform incl. mesh scale (multiplied inner-first with the body TM). */
	FTransform VisualOffset = FTransform::Identity;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnBox3DSensorBeginTouch, FVector /*SensorLocation*/, FVector /*VisitorLocation*/);

/**
 * Owns one b3World per UWorld, steps it with a fixed timestep, and mirrors
 * simulated bodies into per-shape HISM buckets (only moved bodies are written
 * back, via b3BodyMoveEvent + BatchUpdateInstancesTransforms).
 */
UCLASS()
class BOX3DPHYSICS_API UBox3DWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// USubsystem
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	// UTickableWorldSubsystem
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/** Spawn a dynamic box. HalfExtents in cm. Returns global instance id, or INDEX_NONE on failure. */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	int32 SpawnBox(FVector Location, FRotator Rotation, FVector HalfExtents, float Density = 1000.0f); // default matches b3DefaultShapeDef (water)

	/** Spawn a dynamic sphere. Radius in cm. */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	int32 SpawnSphere(FVector Location, FRotator Rotation, float Radius, float Density = 1000.0f); // default matches b3DefaultShapeDef (water)

	/** Spawn a dynamic capsule aligned with Unreal Z. Radius and cylinder half-height in cm. */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	int32 SpawnCapsule(FVector Location, FRotator Rotation, float Radius, float HalfHeight, float Density = 1000.0f); // default matches b3DefaultShapeDef (water)

	/** Spawn a box with options (velocity / bullet / sensor). */
	int32 SpawnBoxEx(FVector Location, FRotator Rotation, FVector HalfExtents, float Density, const FB3SpawnOptions& Options);

	/** Spawn a sphere with options. */
	int32 SpawnSphereEx(FVector Location, FRotator Rotation, float Radius, float Density, const FB3SpawnOptions& Options);

	/** Spawn an invisible static anchor body (for joints). No visual instance. */
	int32 SpawnAnchor(FVector Location);

	/** Spawn a kinematic compound body from multiple convex hulls (box3d Benchmark/Washer drum
	 *  scheme: one b3_kinematicBody + one b3CreateHullShape per 8-point plate hull).
	 *  HullPointSets: one array per hull, body-local UE cm. AngularVelocityDegPerSec is a UE
	 *  axis-convention pseudovector (deg/s; internally converted with the reflection sign).
	 *  LinearVelocityCmPerSec lets the caller replicate the sample's tiny kinematic drift.
	 *  No visual instance is created - render it yourself (e.g. ProceduralMeshComponent) and
	 *  sync with GetInstanceTransform each tick. Returns instance id, or INDEX_NONE. */
	int32 SpawnKinematicHullCompound(FVector Location, FQuat Rotation, FVector AngularVelocityDegPerSec,
		FVector LinearVelocityCmPerSec, const TArray<TArray<FVector>>& HullPointSets);

	/** Spawn a DYNAMIC compound body from convex hull point sets (body-local UE cm).
	 *  Shapes are created with updateBodyMass=false and b3Body_ApplyMassFromShapes runs
	 *  after all shapes exist (official GyroscopicTorque scheme), so the local COM and the
	 *  asymmetric inertia tensor come from the full compound. Visuals attach ISM instances
	 *  to the single body (e.g. box + capsule for the gyro). Returns instance id. */
	int32 SpawnDynamicHullCompound(FVector Location, FQuat Rotation, const TArray<TArray<FVector>>& HullPointSets,
		float Density, const FB3SpawnOptions& Options, const TArray<FB3VisualAttachment>& Visuals);

	/** World-frame angular velocity of a body (deg/s, UE axis convention). */
	FVector GetAngularVelocityDegPerSec(int32 InstanceId) const;

	/** World-frame angular momentum L = R * I_local * R^T * w (kg*cm^2/s, UE axis convention;
	 *  pseudovector, converted with the reflection sign; x10000 so it matches the Chaos side
	 *  which computes in cm natively). Conserved for torque-free motion. */
	FVector GetAngularMomentum(int32 InstanceId) const;

	/** World center of mass of a body (UE cm). */
	FVector GetWorldCenterOfMass(int32 InstanceId) const;

	/** Current world transform of an instance body (UE cm, deg). */
	FTransform GetInstanceTransform(int32 InstanceId) const;

	/** Apply a linear impulse (UE units: cm/s * kg scaled consistently) at a world point. */
	void ApplyLinearImpulse(int32 InstanceId, FVector Impulse, FVector WorldPoint);

	/** Set body linear velocity (cm/s). */
	void SetLinearVelocity(int32 InstanceId, FVector Velocity);

	/** Create a spherical (ball-socket) joint between two bodies at a shared world pivot. */
	int32 CreateSphericalJoint(int32 InstanceA, int32 InstanceB, FVector WorldPivot,
		bool bEnableSpring = false, float Hertz = 2.0f, float DampingRatio = 1.0f,
		bool bEnableMotor = false, float MaxMotorTorque = 0.0f, float ConstraintHertz = 0.0f);

	/** Current world location of an instance body (cm). */
	FVector GetInstanceLocation(int32 InstanceId) const;

	UFUNCTION(BlueprintPure, Category = "Box3D")
	bool IsWorldValid() const { return b3World_IsValid(WorldId); }

	/** Raw box3d world id (for FB3CharacterMover and other low-level users). */
	b3WorldId GetB3WorldId() const { return WorldId; }

	/** Broadcast on sensor begin touch (both locations in UE cm). */
	FOnBox3DSensorBeginTouch OnSensorBeginTouch;

	/** Draw debug lines for joints each tick. */
	bool bDrawJointDebug = true;

	/** Color HISM instances by speed (blue -> red) / sleep (gray). Read by CreateBuckets. */
	bool bEnableStateColoring = true;

	/** Whether bucket instances cast shadows. Default off (perf); toggle in Details to compare. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D")
	bool bCastShadow = false;

	/** Toggle instance shadows at runtime (applies to all buckets incl. ground). */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	void SetCastShadowEnabled(bool bEnabled);

	/** Toggle state coloring at runtime (applies/removes the state material on all buckets). */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	void SetStateColoringEnabled(bool bEnabled);

	/** Log body/island counts every ~5s (verify sleeping: awakeIslands should collapse). */
	bool bLogBodyStats = false;

	/** Spawn a capsule with an arbitrary local axis (ragdoll bones). Centers are body-local UE cm. */
	int32 SpawnCapsuleLocal(FVector Location, FQuat Rotation, FVector LocalCenter1, FVector LocalCenter2,
		float Radius, float Density, int32 CollisionGroupId = 0);

	/** Spherical joint with explicit local frames + cone/twist limits + spring + friction motor. */
	int32 CreateSphericalJointEx(int32 InstanceA, int32 InstanceB,
		FVector LocalPosA, FQuat LocalRotA, FVector LocalPosB, FQuat LocalRotB,
		float ConeAngleDeg, float TwistMinDeg, float TwistMaxDeg,
		float SpringHertz, float SpringDamping, float MaxMotorTorque);

	/** Revolute joint with explicit local frames + angle limit + spring + friction motor. */
	int32 CreateRevoluteJointEx(int32 InstanceA, int32 InstanceB,
		FVector LocalPosA, FQuat LocalRotA, FVector LocalPosB, FQuat LocalRotB,
		float LowerAngleDeg, float UpperAngleDeg,
		float SpringHertz, float SpringDamping, float MaxMotorTorque);

	/** Filter joint: disables collision between two bodies. */
	int32 CreateFilterJoint(int32 InstanceA, int32 InstanceB);

	/** Angular impulse (UE-axis convention, magnitude scaled like linear impulse). */
	void ApplyAngularImpulse(int32 InstanceId, FVector Impulse);

	/** Shoot a bullet sphere (box3d sample convention: density x4, isBullet). Speed in cm/s. */
	int32 FireSphere(FVector Origin, FVector Direction, float SpeedCmPerSec = 2000.0f, float RadiusCm = 25.0f);

	/** Raycast for hover/picking: returns true if a dynamic body is hit (fills hit point + body location, UE cm). */
	bool RaycastDynamicBody(FVector RayStart, FVector RayDirection, float MaxDistanceCm, FVector& OutHitPoint, FVector& OutBodyLocation);

	/** Mouse grab (box3d sample scheme: kinematic mouse body + motor joint spring, not kinematic drag).
	 *  Ray in UE world units. Returns true if a dynamic body was hit within MaxDistanceCm.
	 *  Hertz/DampingRatio tune the spring; MaxForceScale caps force at Scale * m * g (samples use 100). */
	bool BeginGrab(FVector RayStart, FVector RayDirection, float MaxDistanceCm = 10000.0f,
		float Hertz = 7.5f, float DampingRatio = 1.0f, float MaxForceScale = 100.0f);
	/** Move the grab target along the same ray (call every frame while held). */
	void UpdateGrab(FVector RayStart, FVector RayDirection);
	/** Release the grab (safe to call when not grabbing). */
	void EndGrab();
	bool IsGrabbing() const { return bGrabbing; }

private:
	struct FInstanceRecord
	{
		b3BodyId BodyId;
		int32 BucketIndex = INDEX_NONE;
		int32 InstanceIndex = INDEX_NONE;
		FVector Scale = FVector::OneVector;
		/** Local visual offset (incl. mesh scale) applied after the body transform. */
		FTransform VisualOffset = FTransform::Identity;
		/** Extra ISM visuals of a compound body (bucket, instance, body-local offset). */
		TArray<TTuple<int32, int32, FTransform>> ExtraVisuals;
		// Last written state-color value (-2 = never written), for dirty checking.
		float LastColorValue = -2.0f;
	};

	struct FJointRecord
	{
		b3JointId JointId;
		int32 InstanceA = INDEX_NONE;
		int32 InstanceB = INDEX_NONE;
	};

	void CreateWorld();
	void DestroyWorld();
	void CreateBuckets(UWorld* InWorld);
	void CreateGround();
	void EnsureMovableDirectionalLight();
	int32 SpawnShape(EBox3DShapeType Type, FVector Location, FRotator Rotation, FVector Scale, const FB3SpawnOptions& Options,
		const TFunction<void(b3BodyId, b3ShapeDef&)>& AddShapeFn);
	int32 SpawnShapeFull(EBox3DShapeType Type, FVector Location, FQuat Rotation, const FB3SpawnOptions& Options,
		int32 CollisionGroupId, const FTransform& VisualOffset, const TFunction<void(b3BodyId, b3ShapeDef&)>& AddShapeFn);
	void SyncMovedBodies();
	void ProcessSensorEvents();
	void DrawJointDebug();

	b3WorldId WorldId = {};
	bool bWorldCreated = false;

	float FixedTimeStep = 1.0f / 60.0f;
	int32 SubStepCount = 4;
	int32 MaxStepsPerTick = 4;
	float Accumulator = 0.0f;

	// Mouse grab state (kinematic mouse body + motor joint; see box3d samples Sample::MouseDown).
	b3BodyId MouseBodyId = b3_nullBodyId;
	b3JointId MouseJointId = b3_nullJointId;
	bool bGrabbing = false;
	float MouseFraction = 0.0f;
	/** Grab ray translation in box3d units (meters), captured at BeginGrab. */
	b3Vec3 MouseRayTranslation = b3Vec3{ 0.0f, 0.0f, 0.0f };
	/** World delta seconds of the last frame, used for b3Body_SetTargetTransform. */
	float LastDeltaTime = 1.0f / 60.0f;

	/** One HISM bucket per shape type + one for the static ground. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Buckets;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> GroundBucket;

	/** Runtime-built material mapping per-instance custom data to speed/sleep color. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> StateColorMaterial;

	TArray<FInstanceRecord> Instances;
	TArray<FJointRecord> Joints;
	int32 StatsTickCounter = 0;
};
