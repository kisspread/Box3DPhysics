// Box3DPhysics - Chaos mirror of ABox3DSampleActor for performance comparison.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosSampleSubsystem.h" // FChaosSpawnOptions
#include "ChaosSampleActor.generated.h"

class UChaosSampleSubsystem;

UENUM(BlueprintType)
enum class EChaosSample : uint8
{
	/** Stacking/Box Stack: 40-box tall tower. */
	BoxTower,
	/** Stacking/Dominoes: concentric rings of dominoes, first one gets an impulse. */
	Dominoes,
	/** Continuous/Bullet vs Stack: CCD bullet sphere vs box stack and thin wall. */
	BulletStack
};

/**
 * Recreates a box3d sample scene using Chaos bodies + the same ISM bucket
 * rendering pipeline, for apples-to-apples performance comparison with
 * ABox3DSampleActor. Layouts are identical (same UE-space coordinates).
 */
UCLASS(BlueprintType, hidecategories = (Collision, Rendering))
class BOX3DPHYSICS_API AChaosSampleActor : public AActor
{
	GENERATED_BODY()

public:
	AChaosSampleActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chaos Sample")
	EChaosSample Sample = EChaosSample::BoxTower;

	/** Height above the actor location where the sample is built, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chaos Sample")
	float StartHeight = 100.0f;

	/** BulletStack: automatically re-launch the bullet every few seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chaos Sample")
	bool bRepeatLaunch = true;

	/** Shared body settings (friction/damping/sleep) applied to dynamic bodies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chaos Sample")
	FChaosSpawnOptions BodyOptions;

	/** Color instances by speed/sleep state (applied to the Chaos sample subsystem). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chaos Sample")
	bool bEnableStateColoring = true;

	/** Let physics instances cast shadows (perf cost; applied to the Chaos sample subsystem). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chaos Sample")
	bool bCastShadow = false;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	void ApplyToggles();

	void BuildBoxTower(UChaosSampleSubsystem* Sub, const FVector& Origin);
	void BuildDominoes(UChaosSampleSubsystem* Sub, const FVector& Origin);
	void BuildBulletStack(UChaosSampleSubsystem* Sub, const FVector& Origin);
	void LaunchBullet();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UChaosSampleSubsystem* Subsystem = nullptr;
	FVector SampleOrigin = FVector::ZeroVector;
	float LaunchTimer = 0.0f;
	int32 LaunchCount = 0;

	// Cached last-applied values for tick polling (covers in-PIE edits).
	bool bAppliedColoring = true;
	bool bAppliedShadow = false;
	bool bTogglesInitialized = false;
};
