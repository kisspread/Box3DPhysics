#include "ChaosSampleActor.h"
#include "ChaosSampleSubsystem.h"
#include "WasherMeshBuilder.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"

AChaosSampleActor::AChaosSampleActor()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	// Sleep: reverted to engine default (user testing showed the default sleep behavior
	// is fine; the 0.1x threshold experiment was rolled back). SleepThresholdMultiplier
	// stays 0 = engine default; bNeverSleep remains as an escape hatch.

	// Contact skin alignment with box3d: Chaos' default collision margin for the 10cm-thick
	// dominoes is 0.5cm (2 * 5cm * 0.05), while box3d generates speculative contacts out to
	// 2cm (4 * B3_LINEAR_SLOP) and solves them. 0.2 gives a 2cm Chaos margin, matching the
	// box3d contact reach so edge/vertex behavior during the topple pivot is comparable.
	// Applied only during this actor's CreateGeometry calls (per-spawn CVar override).
	BodyOptions.CollisionMarginFraction = 0.2f;
}

void AChaosSampleActor::BeginPlay()
{
	Super::BeginPlay();

	Subsystem = GetWorld()->GetSubsystem<UChaosSampleSubsystem>();
	if (!Subsystem)
	{
		return;
	}

	SampleOrigin = GetActorLocation() + FVector(0.0, 0.0, StartHeight);
	ApplyToggles();

	switch (Sample)
	{
	case EChaosSample::BoxTower: BuildBoxTower(Subsystem, SampleOrigin); break;
	case EChaosSample::Dominoes: BuildDominoes(Subsystem, SampleOrigin); break;
	case EChaosSample::BulletStack: BuildBulletStack(Subsystem, SampleOrigin); break;
	case EChaosSample::Washer: BuildWasher(Subsystem, SampleOrigin); break;
	case EChaosSample::GyroscopicTorque: BuildGyroscopicTorque(Subsystem, SampleOrigin); break;
	}

	Subsystem->FlushPendingAdds();
}

void AChaosSampleActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// Poll so edits made while PIE is running take effect immediately.
	if (bTogglesInitialized && (bEnableStateColoring != bAppliedColoring || bCastShadow != bAppliedShadow))
	{
		ApplyToggles();
	}

	if (Sample == EChaosSample::GyroscopicTorque && Subsystem && GyroBodyId != INDEX_NONE)
	{
		const FVector C = Subsystem->GetWorldCenterOfMass(GyroBodyId);
		// Yellow: angular velocity (world frame, precesses / flips).
		const FVector W = Subsystem->GetAngularVelocityRadPerSec(GyroBodyId) * (180.0 / PI);
		DrawDebugDirectionalArrow(GetWorld(), C, C + W * 0.5f, 30.0f, FColor::Yellow, false, -1.0f, 0, 3.0f);
		// Green: angular momentum (world frame, MUST stay constant - conserved quantity).
		const FVector L = Subsystem->GetAngularMomentum(GyroBodyId);
		DrawDebugDirectionalArrow(GetWorld(), C, C + L * 0.0002, 40.0f, FColor::Green, false, -1.0f, 0, 4.0f);
	}

	if (Sample == EChaosSample::Washer && Subsystem && WasherBodyId != INDEX_NONE)
	{
		// Chaos kinematic bodies follow their kinematic target (velocity does not integrate
		// them, unlike box3d). Advance -25 deg/s about UE +Y (matches the box3d drum) plus
		// the same tiny drift, and mirror the PMC visual to the same transform.
		WasherAngleDeg -= 25.0f * DeltaTime;
		WasherCenter += FVector(0.1, 0.0, -0.2) * DeltaTime;
		const FTransform Target(FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(WasherAngleDeg)), WasherCenter);
		Subsystem->SetKinematicTargetTransform(WasherBodyId, Target);
		if (WasherMesh)
		{
			WasherMesh->SetWorldTransform(Target);
		}
	}

	if (Sample == EChaosSample::BulletStack && bRepeatLaunch)
	{
		LaunchTimer += DeltaTime;
		if (LaunchTimer >= 6.0f && LaunchCount < 20)
		{
			LaunchTimer = 0.0f;
			LaunchBullet();
			Subsystem->FlushPendingAdds();
		}
	}
}

void AChaosSampleActor::ApplyToggles()
{
	UChaosSampleSubsystem* Sub = GetWorld() ? GetWorld()->GetSubsystem<UChaosSampleSubsystem>() : nullptr;
	if (!Sub)
	{
		return;
	}
	Sub->SetStateColoringEnabled(bEnableStateColoring);
	Sub->SetCastShadowEnabled(bCastShadow);
	bAppliedColoring = bEnableStateColoring;
	bAppliedShadow = bCastShadow;
	bTogglesInitialized = true;
}

#if WITH_EDITOR
void AChaosSampleActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	const FName PropName = PropertyChangedEvent.GetPropertyName();
	if (PropName == GET_MEMBER_NAME_CHECKED(AChaosSampleActor, bEnableStateColoring) ||
		PropName == GET_MEMBER_NAME_CHECKED(AChaosSampleActor, bCastShadow))
	{
		ApplyToggles();
	}
}
#endif

// Same UE-space layouts as ABox3DSampleActor (b3 meters (x, y-up, z) -> UE cm).
static FVector U(const FVector& Origin, float X, float Y, float Z)
{
	return Origin + FVector(X * 100.0f, Z * 100.0f, Y * 100.0f);
}

void AChaosSampleActor::BuildBoxTower(UChaosSampleSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Stacking/Box Stack (40 boxes, half extent 0.5m)
	const float a = 0.5f;
	for (int32 i = 0; i < 40; ++i)
	{
		Sub->SpawnBoxEx(U(Origin, 0.0f, 1.5f * a + 2.5f * a * i, 0.0f), FRotator::ZeroRotator, FVector(a * 100.0f), 1000.0f, BodyOptions);
	}
}

void AChaosSampleActor::BuildDominoes(UChaosSampleSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Stacking/Dominoes (30 rings, boxes 0.4 x 1.6 x 0.1 m)
	const FVector Half(0.2f * 100.0f, 0.05f * 100.0f, 0.8f * 100.0f); // UE cm
	for (int32 ring = 0; ring < 30; ++ring)
	{
		const float radius = 7.0f + 1.1f * ring;
		for (float alpha = 0.0f; alpha <= 360.0f; alpha += 2.0f)
		{
			const float rad = FMath::DegreesToRadians(alpha);
			const float cs = FMath::Cos(rad), sn = FMath::Sin(rad);
			const float px = radius * cs - (alpha / 630.0f) * cs;
			const float pz = radius * sn - (alpha / 630.0f) * sn;

			// box3d side: b3MakeQuatFromAxisAngle(axisY, -rad) -> B3Convert::ToUE.
			// The conversion conjugates by a reflection (det = -1), which NEGATES the angle:
			// R_ue = R(Z_ue, +rad). So the matching UE rotation is yaw +alpha, not -alpha.
			const FRotator Rot(0.0f, alpha, 0.0f);

			const FVector Loc = U(Origin, px, 0.8f, pz);
			const int32 Id = Sub->SpawnBoxEx(Loc, Rot, Half, 1000.0f, BodyOptions);

			if (alpha == 0.0f && Id != INDEX_NONE)
			{
				// Same impulse as the box3d side: 25 kg*m/s along b3 +Z (== UE +Y) at +0.8m height.
				Sub->ApplyImpulseAtLocation(Id, FVector(0.0, 25.0f * 100.0f, 0.0), Loc + FVector(0.0, 0.0, 80.0));
			}
		}
	}
}

void AChaosSampleActor::BuildBulletStack(UChaosSampleSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Continuous/Bullet vs Stack (10-box stack + thin wall, 500 m/s bullet)
	{
		FChaosSpawnOptions Opt;
		Opt.bStatic = true;
		Sub->SpawnBoxEx(U(Origin, -1.0f, 5.0f, 0.0f), FRotator::ZeroRotator, FVector(10.0f, 1000.0f, 500.0f), 1.0f, Opt);
	}
	for (int32 row = 0; row < 10; ++row)
	{
		Sub->SpawnBoxEx(U(Origin, 0.0f, 0.5f + 1.1f * row, 0.0f), FRotator::ZeroRotator, FVector(50.0f), 1000.0f, BodyOptions);
	}
	LaunchBullet();
}

void AChaosSampleActor::LaunchBullet()
{
	if (!Subsystem)
	{
		return;
	}
	FChaosSpawnOptions Opt = BodyOptions;
	Opt.bBullet = true;
	Opt.InitialVelocity = FVector(-500.0f * 100.0f, 0.0, 0.0); // 500 m/s
	Subsystem->SpawnSphereEx(U(SampleOrigin, 20.5f, 5.5f, 0.0f), FRotator::ZeroRotator, 25.0f, 10000.0f, Opt);
	++LaunchCount;
}

// ----------------------------------------------------------------------------
// Chaos mirror of Benchmark/Washer. Same geometry as the box3d side
// (WasherMeshBuilder plates), but collision uses one Chaos body built from 40
// oriented FKBoxElem plates instead of convex hulls: each plate is nearly
// rectangular (the trapezoid taper across r1..r2 is < 5% of its width), so a
// fitted box is equivalent within the plates' 10% angular overlap tolerance.
// Drive differs by engine: box3d kinematic bodies integrate their velocity,
// Chaos kinematic bodies follow the kinematic target set each tick (see Tick).
// ----------------------------------------------------------------------------

void AChaosSampleActor::BuildWasher(UChaosSampleSubsystem* Sub, const FVector& Origin)
{
	TArray<WasherMeshBuilder::FPlate> Plates;
	WasherMeshBuilder::BuildPlates(Plates);

	TArray<FTransform> LocalPlates;
	TArray<FVector> LocalHalfExtents;
	LocalPlates.Reserve(Plates.Num());
	LocalHalfExtents.Reserve(Plates.Num());
	for (const WasherMeshBuilder::FPlate& Plate : Plates)
	{
		LocalPlates.Add(FTransform(Plate.Rotation, Plate.Center));
		LocalHalfExtents.Add(Plate.HalfExtents);
	}

	WasherCenter = U(Origin, 0.0f, 21.0f, 0.0f);
	WasherAngleDeg = 0.0f;

	FChaosSpawnOptions DrumOptions;
	DrumOptions.bKinematic = true;
	DrumOptions.CollisionMarginFraction = BodyOptions.CollisionMarginFraction;
	WasherBodyId = Sub->SpawnCompoundBoxEx(WasherCenter, FQuat::Identity,
		LocalPlates, LocalHalfExtents, 1000.0f, DrumOptions);

	UMaterialInterface* DrumMat = WasherMeshBuilder::MakeSolidColorMaterial(this, FLinearColor(WasherColor));
	WasherMesh = WasherMeshBuilder::CreateDrumMesh(this, Root, Plates, DrumMat);
	WasherMesh->SetWorldTransform(FTransform(FQuat::Identity, WasherCenter));

	// Contents: 20x20x20 dynamic boxes, half extent 0.2 m, spacing 0.8 m, drum-centered.
	const int32 GridCount = 20;
	const float a = 0.2f;
	float x = -2.0f * a * GridCount;
	for (int32 i = 0; i < GridCount; ++i)
	{
		float y = -2.0f * a * GridCount + 21.0f;
		for (int32 j = 0; j < GridCount; ++j)
		{
			float z = -2.0f * a * GridCount;
			for (int32 k = 0; k < GridCount; ++k)
			{
				Sub->SpawnBoxEx(U(Origin, x, y, z), FRotator::ZeroRotator, FVector(a * 100.0f), 1000.0f, BodyOptions);
				z += 4.0f * a;
			}
			y += 4.0f * a;
		}
		x += 4.0f * a;
	}
}

// ----------------------------------------------------------------------------
// Chaos mirror of Bodies/Gyroscopic Torque (Dzhanibekov effect).
//
// Same compound as the box3d side: 32-gon cylinder rod (radius 15cm, length 60cm,
// along local +Z, base at origin - an FKConvexElem from the exact same point set,
// so geometry matches the box3d hull vertex-for-vertex) + paddle box
// (half 100x10x5cm, FKBoxElem). Chaos works in UE coordinates natively: rotation
// quat(X, +90deg) and initial spin (-0.01, -10, -0.01) rad/s are the same UE-frame
// values the box3d side converts to. Mass/COM/inertia come from
// CalculateMassPropertiesFromShapeCollection over both shapes (see SpawnBody);
// expected principal moments about the COM: I_x=3.5 < I_z=13.9 < I_y=16.7 kg*m^2
// (UE local axes), spin about the local intermediate axis -> periodic flips.
// The [ChaosSample] spawn verbose log prints mass/com/I for verification.
// ----------------------------------------------------------------------------

void AChaosSampleActor::BuildGyroscopicTorque(UChaosSampleSubsystem* Sub, const FVector& Origin)
{
	// 32-gon cylinder rod, body-local UE cm (identical to the box3d side's hull points).
	TArray<FVector> RodPoints;
	RodPoints.Reserve(64);
	for (int32 i = 0; i < 32; ++i)
	{
		const float Alpha = 2.0f * PI * i / 32.0f;
		const float C = 15.0f * FMath::Cos(Alpha);
		const float S = 15.0f * FMath::Sin(Alpha);
		RodPoints.Add(FVector(C, S, 0.0f));
		RodPoints.Add(FVector(C, S, 60.0f));
	}
	TArray<TArray<FVector>> ConvexSets;
	ConvexSets.Add(RodPoints);

	TArray<FTransform> LocalBoxes;
	LocalBoxes.Add(FTransform::Identity);
	TArray<FVector> LocalBoxHalfExtents;
	LocalBoxHalfExtents.Add(FVector(100.0f, 10.0f, 5.0f));

	// Visuals mirror the box3d side: bucket 0 (cube) for the paddle, bucket 2 (cylinder
	// mesh) for the rod. Same mesh scales: cube 100cm, cylinder 100 dia / 100 tall.
	TArray<TTuple<int32, FTransform>> Visuals;
	Visuals.Add(MakeTuple(0, FTransform(FQuat::Identity, FVector::ZeroVector, FVector(2.0, 0.2, 0.1))));
	Visuals.Add(MakeTuple(2, FTransform(FQuat::Identity, FVector(0.0, 0.0, 30.0), FVector(0.3, 0.3, 0.6))));

	FChaosSpawnOptions Opt = BodyOptions;
	Opt.bDisableGravity = true;
	Opt.InitialAngularVelocity = FVector(-0.01, -10.0, -0.01); // rad/s, UE world frame
	// Dzhanibekov needs ZERO dissipation: the shared defaults (LinearDamping 0.01 /
	// AngularDamping 0.05) would drain the spin like air drag. Scene-local override only.
	Opt.LinearDamping = 0.0f;
	Opt.AngularDamping = 0.0f;
	Opt.bNeverSleep = true;
	Opt.bGyroscopicTorque = true;

	GyroBodyId = Sub->SpawnCompoundMixedEx(U(Origin, 0.0f, 2.0f, 0.0f),
		FQuat(FVector(1.0, 0.0, 0.0), 0.5 * PI), ConvexSets, LocalBoxes, LocalBoxHalfExtents,
		Visuals, 1000.0f, Opt);
}
