// Box3DPhysics - Chaos-backed mirror of the sample scenes for performance comparison.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tickable.h"
#include "PhysicsInterfaceDeclaresCore.h"
#include "Chaos/PhysicalMaterials.h" // complete type for TArray<FPhysicsMaterialHandle>
#include "ChaosSampleSubsystem.generated.h"

class UInstancedStaticMeshComponent;
class UPhysicalMaterial;
class UMaterialInterface;

USTRUCT(BlueprintType)
struct FChaosSpawnOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector InitialVelocity = FVector::ZeroVector;

	/** Enable Chaos CCD (for the bullet). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bBullet = false;

	/** Static body (ground, walls). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bStatic = false;

	/** Coulomb friction (matches box3d default 0.6). Applied via a transient UPhysicalMaterial. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Friction = 0.6f;

	/** Restitution / bounciness (matches box3d default 0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Restitution = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float LinearDamping = 0.01f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float AngularDamping = 0.05f;

	/** Multiplier on the solver sleep energy threshold (SH: 2.0). 0 = leave Chaos default.
	 *  NOTE: SetSleepEnergyThreshold_AssumesLocked is a NO-OP in 5.6; only the multiplier works. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float SleepThresholdMultiplier = 0.0f;

	/** Absolute sleep energy threshold (SH: 5). Negative = leave Chaos default.
	 *  NOTE: no-op in 5.6 (stub in ChaosEngineInterface.cpp) - kept for forward compatibility. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float SleepEnergyThreshold = -1.0f;

	/** Never sleep (ESleepType::NeverSleep). Dominoes escape hatch if the chain still breaks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bNeverSleep = false;

	/** Kinematic body (Washer drum). Follows SetKinematicTargetTransform, ignores forces.
	 *  Chaos kinematic bodies are NOT velocity-integrated, unlike box3d kinematic bodies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bKinematic = false;

	/** Disable gravity (FActorCreationParams.bEnableGravity = false; weightless gyro).
	 *  Chaos per-body gravity is boolean - there is no gravity scale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bDisableGravity = false;

	/** Initial angular velocity, rad/s, UE/world frame (Chaos SetW). Zero = none.
	 *  NOTE: no axis conversion here - Chaos works in UE coordinates natively. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector InitialAngularVelocity = FVector::ZeroVector;

	/** Enable Chaos' gyroscopic torque integration (w x I*w) for this body.
	 *  OFF by default in 5.6 (FRigidParticleControlFlags zero-init; applied in
	 *  PBDRigidsEvolutionGBF.cpp via Utilities::GetAngularVelocityAdjustedForGyroscopicTorques
	 *  only when GyroscopicTorqueEnabled()). REQUIRED for the Dzhanibekov flip. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bGyroscopicTorque = false;

	/** Per-spawn override of p.Chaos.Collision.MarginFraction during CreateGeometry only
	 *  (the CVar is read inside CreateGeometry per call). Negative = leave project setting.
	 *  Chaos default margin for a 10cm-thick box is 0.5cm (2*5cm*0.05); box3d's
	 *  speculative contact distance is 2cm (4*B3_LINEAR_SLOP), so 0.2 aligns the two
	 *  engines' effective contact skin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float CollisionMarginFraction = -1.0f;
};

/**
 * Chaos mirror of UBox3DWorldSubsystem: same ISM bucket visuals and spawn API,
 * but bodies are created directly in the world's Chaos scene (path A:
 * FPhysicsInterface::CreateActor + ChaosInterface::CreateGeometry, ported from
 * the SH project's PhysicsInitProcessor). No UObjects per body.
 */
UCLASS()
class BOX3DPHYSICS_API UChaosSampleSubsystem : public UTickableWorldSubsystem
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

	/** Spawn a box. HalfExtents in cm. Returns record id, or INDEX_NONE. */
	int32 SpawnBoxEx(FVector Location, FRotator Rotation, FVector HalfExtents, float Density, const FChaosSpawnOptions& Options);

	/** Spawn a sphere. Radius in cm. */
	int32 SpawnSphereEx(FVector Location, FRotator Rotation, float Radius, float Density, const FChaosSpawnOptions& Options);

	/** Add all queued bodies to the Chaos scene in one write command (call after building a scene). */
	void FlushPendingAdds();

	/** Impulse at a world location (Chaos units: kg*cm/s). */
	void ApplyImpulseAtLocation(int32 RecordId, FVector Impulse, FVector WorldLocation);

	/** Spawn one body from multiple oriented local boxes (compound; FKBoxElem supports
	 *  Center + Rotation). LocalPlates/LocalHalfExtents are body-local (cm). No ISM
	 *  instance - used for the Washer drum, whose visual is a PMC synced via
	 *  SetKinematicTargetTransform. Returns record id, or INDEX_NONE. */
	int32 SpawnCompoundBoxEx(FVector Location, FQuat Rotation, const TArray<FTransform>& LocalPlates,
		const TArray<FVector>& LocalHalfExtents, float Density, const FChaosSpawnOptions& Options);

	/** Spawn one body from convex hulls (FKConvexElem per point set, body-local UE cm)
	 *  plus oriented boxes, with extra ISM visuals ((bucket, local offset) pairs;
	 *  bucket indices: 0=box, 1=sphere, 2=cylinder). Mass properties incl. the
	 *  asymmetric inertia tensor come from CalculateMassPropertiesFromShapeCollection
	 *  over ALL shapes (SpawnBody). GyroscopicTorque uses this. Returns record id. */
	int32 SpawnCompoundMixedEx(FVector Location, FQuat Rotation, const TArray<TArray<FVector>>& ConvexPointSets,
		const TArray<FTransform>& LocalBoxes, const TArray<FVector>& LocalBoxHalfExtents,
		const TArray<TTuple<int32, FTransform>>& Visuals, float Density, const FChaosSpawnOptions& Options);

	/** World-frame angular velocity (rad/s, UE axes). */
	FVector GetAngularVelocityRadPerSec(int32 RecordId) const;

	/** World-frame angular momentum L = R_com * (I_diag * R_com^-1 * w) (kg*cm^2/s).
	 *  Conserved for torque-free motion. */
	FVector GetAngularMomentum(int32 RecordId) const;

	/** World center of mass (UE cm). */
	FVector GetWorldCenterOfMass(int32 RecordId) const;

	/** Kinematic target for a body spawned with bKinematic (Chaos kinematic bodies follow
	 *  their kinematic target; velocity does not integrate them). */
	void SetKinematicTargetTransform(int32 RecordId, const FTransform& Target);

	/** Current body transform (UE cm). */
	FTransform GetBodyTransform(int32 RecordId) const;

	int32 NumBodies() const { return Records.Num(); }

	/** Color instances by speed (blue -> red) / sleep (gray), same scheme as the box3d side. */
	bool bEnableStateColoring = true;

	/** Toggle state coloring at runtime (applies/removes the state material on shape buckets). */
	UFUNCTION(BlueprintCallable, Category = "Chaos Sample")
	void SetStateColoringEnabled(bool bEnabled);

	/** Whether bucket instances cast shadows. Default off (perf). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chaos Sample")
	bool bCastShadow = false;

	/** Toggle instance shadows at runtime (applies to all buckets incl. ground). */
	UFUNCTION(BlueprintCallable, Category = "Chaos Sample")
	void SetCastShadowEnabled(bool bEnabled);

private:
	struct FChaosRecord
	{
		FPhysicsActorHandle Handle;
		int32 BucketIndex = INDEX_NONE;
		int32 InstanceIndex = INDEX_NONE;
		FTransform VisualOffset = FTransform::Identity;
		/** Extra ISM visuals of a compound body: (bucket, instance, body-local offset). */
		TArray<TTuple<int32, int32, FTransform>> ExtraVisuals;
		bool bDynamic = false;
		// Last written state-color value (-2 = never written), for dirty checking.
		float LastColorValue = -2.0f;
	};

	void CreateBuckets(UWorld* InWorld);
	void CreateGround();
	void EnsureMovableDirectionalLight();
	int32 SpawnBody(int32 BucketIndex, const struct FKAggregateGeom& AggGeom, const FTransform& WorldTM,
		float Density, const FChaosSpawnOptions& Options, const FTransform& VisualOffset);
	void SyncBodies();

	TArray<FChaosRecord> Records;
	TArray<FPhysicsActorHandle> PendingAdds;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Buckets;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> GroundBucket;

	/** Transient physical materials (friction/restitution) created per body; kept alive here. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPhysicalMaterial>> RuntimeMaterials;

	/** Chaos material handles paired with RuntimeMaterials; released in Deinitialize. */
	TArray<FPhysicsMaterialHandle> MaterialHandles;

	/** Runtime-built speed/sleep coloring material (editor only, same as box3d side). */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> StateColorMaterial;

	bool bReady = false;
};
