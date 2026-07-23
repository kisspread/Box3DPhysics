#include "Box3DSampleActor.h"
#include "Box3DWorldSubsystem.h"
#include "B3Convert.h"
#include "WasherMeshBuilder.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "ProceduralMeshComponent.h"

ABox3DSampleActor::ABox3DSampleActor()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

void ABox3DSampleActor::BeginPlay()
{
	Super::BeginPlay();

	Subsystem = GetWorld()->GetSubsystem<UBox3DWorldSubsystem>();
	if (!Subsystem || !Subsystem->IsWorldValid())
	{
		return;
	}

	SampleOrigin = GetActorLocation() + FVector(0.0, 0.0, StartHeight);
	ApplyToggles();

	switch (Sample)
	{
	case EBox3DSample::BoxTower: BuildBoxTower(Subsystem, SampleOrigin); break;
	case EBox3DSample::Dominoes: BuildDominoes(Subsystem, SampleOrigin); break;
	case EBox3DSample::BallAndChain: BuildBallAndChain(Subsystem, SampleOrigin); break;
	case EBox3DSample::Bridge: BuildBridge(Subsystem, SampleOrigin); break;
	case EBox3DSample::BulletStack: BuildBulletStack(Subsystem, SampleOrigin); break;
	case EBox3DSample::SensorVisit: BuildSensorVisit(Subsystem, SampleOrigin); break;
	case EBox3DSample::CharacterPlayground: BuildCharacterPlayground(Subsystem, SampleOrigin); break;
	case EBox3DSample::Washer: BuildWasher(Subsystem, SampleOrigin); break;
	case EBox3DSample::GyroscopicTorque: BuildGyroscopicTorque(Subsystem, SampleOrigin); break;
	}
}

void ABox3DSampleActor::ApplyToggles()
{
	UBox3DWorldSubsystem* Sub = GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
	if (!Sub || !Sub->IsWorldValid())
	{
		return; // editor world / before world begin play: nothing to apply to
	}
	Sub->SetStateColoringEnabled(bEnableStateColoring);
	Sub->SetCastShadowEnabled(bCastShadow);
	bAppliedColoring = bEnableStateColoring;
	bAppliedShadow = bCastShadow;
	bTogglesInitialized = true;
}

void ABox3DSampleActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// Poll so edits made while PIE is running take effect immediately.
	if (bTogglesInitialized && (bEnableStateColoring != bAppliedColoring || bCastShadow != bAppliedShadow))
	{
		ApplyToggles();
	}

	if (Sample == EBox3DSample::GyroscopicTorque && Subsystem && GyroBodyId != INDEX_NONE)
	{
		const FVector C = Subsystem->GetWorldCenterOfMass(GyroBodyId);
		// Yellow: angular velocity (world frame, precesses / flips).
		const FVector W = Subsystem->GetAngularVelocityDegPerSec(GyroBodyId);
		DrawDebugDirectionalArrow(GetWorld(), C, C + W * 0.5f, 30.0f, FColor::Yellow, false, -1.0f, 0, 3.0f);
		// Green: angular momentum (world frame, MUST stay constant - conserved quantity).
		const FVector L = Subsystem->GetAngularMomentum(GyroBodyId);
		DrawDebugDirectionalArrow(GetWorld(), C, C + L * 0.0002, 40.0f, FColor::Green, false, -1.0f, 0, 4.0f);
	}

	if (Sample == EBox3DSample::Washer && WasherMesh && Subsystem && WasherBodyId != INDEX_NONE)
	{
		// The drum is a single kinematic body with no ISM instance; mirror its transform.
		WasherMesh->SetWorldTransform(Subsystem->GetInstanceTransform(WasherBodyId));
	}

	if (Sample == EBox3DSample::BulletStack && bRepeatLaunch)
	{
		LaunchTimer += DeltaTime;
		if (LaunchTimer >= 6.0f && LaunchCount < 20)
		{
			LaunchTimer = 0.0f;
			LaunchBullet();
		}
	}
}

#if WITH_EDITOR
void ABox3DSampleActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	const FName PropName = PropertyChangedEvent.GetPropertyName();
	if (PropName == GET_MEMBER_NAME_CHECKED(ABox3DSampleActor, bEnableStateColoring) ||
		PropName == GET_MEMBER_NAME_CHECKED(ABox3DSampleActor, bCastShadow))
	{
		ApplyToggles();
	}
}
#endif

// Sample layouts below are in box3d coordinates (meters, Y-up).
// U(x,y,z) converts to UE cm relative to the sample origin.
static FVector U(const FVector& Origin, float X, float Y, float Z)
{
	return Origin + FVector(X * 100.0f, Z * 100.0f, Y * 100.0f);
}

void ABox3DSampleActor::BuildBoxTower(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Stacking/Box Stack (40 boxes, half extent 0.5m)
	const float a = 0.5f;
	for (int32 i = 0; i < 40; ++i)
	{
		Sub->SpawnBox(U(Origin, 0.0f, 1.5f * a + 2.5f * a * i, 0.0f), FRotator::ZeroRotator, FVector(a * 100.0f), 1000.0f);
	}
}

void ABox3DSampleActor::BuildDominoes(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Stacking/Dominoes (30 rings, boxes 0.4 x 1.6 x 0.1 m)
	const FVector Half(0.2f * 100.0f, 0.05f * 100.0f, 0.8f * 100.0f); // b3 (x=0.2, y=0.8, z=0.05) -> UE cm
	for (int32 ring = 0; ring < 30; ++ring)
	{
		const float radius = 7.0f + 1.1f * ring;
		for (float alpha = 0.0f; alpha <= 360.0f; alpha += 2.0f)
		{
			const float rad = FMath::DegreesToRadians(alpha);
			const float cs = FMath::Cos(rad), sn = FMath::Sin(rad);
			const float px = radius * cs - (alpha / 630.0f) * cs;
			const float pz = radius * sn - (alpha / 630.0f) * sn;

			const b3Quat q = b3MakeQuatFromAxisAngle(b3Vec3_axisY, -rad);
			const FRotator Rot = B3Convert::ToUE(q).Rotator();

			const FVector Loc = U(Origin, px, 0.8f, pz);
			const int32 Id = Sub->SpawnBox(Loc, Rot, Half, 1000.0f);

			if (alpha == 0.0f && Id != INDEX_NONE)
			{
				// b3 impulse {0,0,25} kg*m/s at pos + {0,0.8,0} -> UE
				Sub->ApplyLinearImpulse(Id, FVector(0.0, 25.0f * 100.0f, 0.0), Loc + FVector(0.0, 0.0, 80.0));
			}
		}
	}
}

void ABox3DSampleActor::BuildBallAndChain(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Joints/Ball and Chain (32 capsule links + 2m sphere)
	const float linkExtent = 0.5f;
	const float linkRadius = 0.125f;
	const int32 linkCount = 32;

	const int32 Anchor = Sub->SpawnAnchor(U(Origin, 0.0f, 0.0f, 0.0f));
	const FRotator LinkRot(0.0f, 90.0f, 0.0f); // lay capsule (UE Z axis) along UE X

	TArray<int32> Links;
	Links.Reserve(linkCount + 1);
	for (int32 i = 0; i < linkCount; ++i)
	{
		Links.Add(Sub->SpawnCapsule(U(Origin, (1.0f + 2.0f * i) * linkExtent, 0.0f, 0.0f), LinkRot,
			linkRadius * 100.0f, linkExtent * 100.0f, 1000.0f));
	}

	const float sphereRadius = 2.0f;
	const int32 Ball = Sub->SpawnSphere(
		U(Origin, (1.0f + 2.0f * linkCount) * linkExtent + sphereRadius - linkExtent, 0.0f, 0.0f),
		FRotator::ZeroRotator, sphereRadius * 100.0f, 1000.0f);
	Links.Add(Ball);

	int32 Prev = Anchor;
	for (int32 i = 0; i <= linkCount; ++i)
	{
		// Pivot between prev body and link i sits at x = i meters (chain axis).
		Sub->CreateSphericalJoint(Prev, Links[i], U(Origin, 1.0f * i, 0.0f, 0.0f),
			/*bEnableSpring=*/false, 2.0f, 1.0f, /*bEnableMotor=*/true, /*MaxMotorTorque=*/10.0f);
		Prev = Links[i];
	}
}

void ABox3DSampleActor::BuildBridge(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Joints/Bridge (150 planks, spherical joints w/ spring, constraintHertz 1000)
	constexpr int32 Count = 150;
	const float a = 0.125f;
	const float xbase = -160.0f * a; // -20m
	const float y = 20.0f;

	const FVector Half(a * 100.0f, 0.5f * 100.0f, 0.125f * 100.0f); // b3 (a, 0.125, 0.5) -> UE cm

	const int32 Anchor = Sub->SpawnAnchor(U(Origin, 0.0f, y, 0.0f));

	TArray<int32> Planks;
	Planks.Reserve(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		Planks.Add(Sub->SpawnBox(U(Origin, xbase + a * (1.0f + 2.0f * i), y, 0.0f), FRotator::ZeroRotator, Half, 20.0f));
	}

	auto JoinPair = [&](int32 A, int32 B, float PivotX, float PivotZ)
	{
		Sub->CreateSphericalJoint(A, B, U(Origin, PivotX, y, PivotZ),
			/*bEnableSpring=*/true, /*Hertz=*/2.0f, /*DampingRatio=*/1.0f,
			/*bEnableMotor=*/false, /*MaxMotorTorque=*/0.0f, /*ConstraintHertz=*/1000.0f);
	};

	for (int32 i = 0; i < Count; ++i)
	{
		const int32 Prev = (i == 0) ? Anchor : Planks[i - 1];
		const float px = xbase + 2.0f * a * i;
		JoinPair(Prev, Planks[i], px, -0.5f);
		JoinPair(Prev, Planks[i], px, 0.5f);
	}
	{
		const float px = xbase + 2.0f * a * Count;
		JoinPair(Planks[Count - 1], Anchor, px, -0.5f);
		JoinPair(Planks[Count - 1], Anchor, px, 0.5f);
	}
}

void ABox3DSampleActor::BuildBulletStack(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Continuous/Bullet vs Stack (10-box stack + thin wall, 500 m/s bullet)
	{
		FB3SpawnOptions Opt;
		Opt.bStatic = true;
		// b3MakeTransformedBoxHull(0.1, 5, 10) at (-1, 5, 0) -> UE half (10, 1000, 500) cm
		Sub->SpawnBoxEx(U(Origin, -1.0f, 5.0f, 0.0f), FRotator::ZeroRotator, FVector(10.0f, 1000.0f, 500.0f), 1.0f, Opt);
	}
	for (int32 row = 0; row < 10; ++row)
	{
		Sub->SpawnBox(U(Origin, 0.0f, 0.5f + 1.1f * row, 0.0f), FRotator::ZeroRotator, FVector(50.0f), 1000.0f);
	}
	LaunchBullet();
}

void ABox3DSampleActor::LaunchBullet()
{
	if (!Subsystem || !Subsystem->IsWorldValid())
	{
		return;
	}
	FB3SpawnOptions Opt;
	Opt.bBullet = true;
	Opt.InitialVelocity = FVector(-500.0f * 100.0f, 0.0, 0.0); // b3 (-500,0,0) m/s -> UE cm/s
	Subsystem->SpawnSphereEx(U(SampleOrigin, 20.5f, 5.5f, 0.0f), FRotator::ZeroRotator, 25.0f, 10000.0f, Opt); // sample: default density x10
	++LaunchCount;
}

void ABox3DSampleActor::BuildSensorVisit(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	// box3d samples: Events/Sensor Visit (visitor box falls through a 4m sensor box)
	{
		FB3SpawnOptions Opt;
		Opt.bEnableSensorEvents = true;
		Sub->SpawnBoxEx(U(Origin, 0.0f, 12.5f, 0.0f), FRotator::ZeroRotator, FVector(50.0f), 1000.0f, Opt);
	}
	const FVector SensorLoc = U(Origin, 0.0f, 2.0f, 0.0f);
	{
		FB3SpawnOptions Opt;
		Opt.bSensor = true;
		Opt.bStatic = true;
		Sub->SpawnBoxEx(SensorLoc, FRotator::ZeroRotator, FVector(200.0f), 1.0f, Opt);
	}
	DrawDebugBox(GetWorld(), SensorLoc, FVector(200.0f), FColor::Green, true, 600.0f, 0, 3.0f);
}

void ABox3DSampleActor::BuildCharacterPlayground(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	// Inspired by box3d samples: Character/Mover (BasicMover) - ramps, stairs, pushable props.
	// Coordinates below are box3d meters (x, y-up, z) converted via U().

	// Smooth ramp ascending toward +X (20 deg), half (3, 0.15, 2) m.
	{
		FB3SpawnOptions Opt;
		Opt.bStatic = true;
		Sub->SpawnBoxEx(U(Origin, 6.0f, 1.05f, 0.0f), FRotator(-20.0f, 0.0f, 0.0f), FVector(300.0f, 200.0f, 15.0f), 1.0f, Opt);
	}
	// Platform at the top of the ramp.
	{
		FB3SpawnOptions Opt;
		Opt.bStatic = true;
		Sub->SpawnBoxEx(U(Origin, 11.6f, 2.05f, 0.0f), FRotator::ZeroRotator, FVector(200.0f, 200.0f, 15.0f), 1.0f, Opt);
	}
	// Stairs: 8 steps, 0.2 m rise, 0.4 m tread, ascending toward -X at z = +8 m.
	for (int32 i = 0; i < 8; ++i)
	{
		FB3SpawnOptions Opt;
		Opt.bStatic = true;
		const float halfH = 0.1f * (i + 1); // base sits on the ground
		Sub->SpawnBoxEx(U(Origin, -4.0f - 0.4f * i - 0.2f, halfH, 8.0f), FRotator::ZeroRotator,
			FVector(20.0f, 100.0f, halfH * 100.0f), 1.0f, Opt);
	}
	// Pushable box wall: 3x3x3 small cubes.
	for (int32 z = 0; z < 3; ++z)
	{
		for (int32 y = 0; y < 3; ++y)
		{
			for (int32 x = 0; x < 3; ++x)
			{
				Sub->SpawnBox(U(Origin, 2.0f + 0.55f * x, 0.275f + 0.55f * z, 5.0f + 0.55f * y),
					FRotator::ZeroRotator, FVector(25.0f), 1000.0f);
			}
		}
	}
	// Pushable big sphere.
	Sub->SpawnSphere(U(Origin, 7.0f, 0.5f, -3.0f), FRotator::ZeroRotator, 50.0f, 1000.0f);
}

// ----------------------------------------------------------------------------
// Benchmark/Washer (box3d shared/benchmarks.c CreateWasher).
//
// Drum: ONE b3_kinematicBody holding 40 convex hull shapes - 36 ring-segment
// wall plates (r 16..18 m, depth z -10..+10 m, 10 deg per segment, 10% angular
// overlap via qo) plus 4 radial spokes (r 14..16 m) every 90 deg. Angular
// velocity 25 deg/s about the drum axis (box3d +Z -> UE Y; pseudovector sign
// flips under the axis-swap reflection, hence -25 about UE +Y).
// Contents: 20^3 = 8000 dynamic boxes (half extent 0.2 m, spacing 0.8 m)
// centered in the drum. Plate geometry/visuals shared with the Chaos mirror
// via WasherMeshBuilder.
// ----------------------------------------------------------------------------

void ABox3DSampleActor::BuildWasher(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	TArray<WasherMeshBuilder::FPlate> Plates;
	WasherMeshBuilder::BuildPlates(Plates);

	TArray<TArray<FVector>> HullSets;
	HullSets.Reserve(Plates.Num());
	for (const WasherMeshBuilder::FPlate& Plate : Plates)
	{
		TArray<FVector> Set;
		Set.Append(Plate.Points, 8);
		HullSets.Add(MoveTemp(Set));
	}

	// Sample: kinematic drum, 25 deg/s about box3d +Z, tiny drift (0.001, -0.002, 0) m/s.
	// Axis swap: box3d +Z -> UE +Y with a sign flip (pseudovector); drift -> (0.1, 0, -0.2) cm/s.
	WasherBodyId = Sub->SpawnKinematicHullCompound(U(Origin, 0.0f, 21.0f, 0.0f), FQuat::Identity,
		FVector(0.0, -25.0, 0.0), FVector(0.1, 0.0, -0.2), HullSets);

	UMaterialInterface* DrumMat = WasherMeshBuilder::MakeSolidColorMaterial(this, FLinearColor(WasherColor));
	WasherMesh = WasherMeshBuilder::CreateDrumMesh(this, Root, Plates, DrumMat);
	WasherMesh->SetWorldTransform(FTransform(FQuat::Identity, U(Origin, 0.0f, 21.0f, 0.0f)));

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
				Sub->SpawnBox(U(Origin, x, y, z), FRotator::ZeroRotator, FVector(a * 100.0f));
				z += 4.0f * a;
			}
			y += 4.0f * a;
		}
		x += 4.0f * a;
	}
}

// ----------------------------------------------------------------------------
// Bodies/Gyroscopic Torque (box3d sample_bodies.cpp, Dzhanibekov effect).
//
// One weightless dynamic body: 32-gon cylinder rod (radius 0.15 m, length 0.6 m,
// along the local up axis, base at the origin) + flat paddle box (half extents
// 1.0 x 0.05 x 0.1 m in box3d axes). Mass/COM/inertia from b3Body_ApplyMassFromShapes
// over the compound; spin set afterwards: (0.01, 0.01, 10) rad/s in box3d world axes.
// Principal moments about the COM (box3d local axes): I_x=3.5 < I_y=13.9 < I_z=16.7
// kg*m^2; in the body frame the spin is about the INTERMEDIATE axis -> periodic
// flips. In UE axes: rod along +Z (offset +30cm), paddle half (100, 10, 5)cm,
// spin mostly about -Y: (-0.01, -10, -0.01) rad/s.
// ----------------------------------------------------------------------------

void ABox3DSampleActor::BuildGyroscopicTorque(UBox3DWorldSubsystem* Sub, const FVector& Origin)
{
	// 32-gon cylinder rod, body-local UE cm: ring radius 15, z from 0 to 60.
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

	// Paddle box, half extents (100, 10, 5) cm, centered at the origin.
	TArray<FVector> BoxPoints;
	for (int32 sx = -1; sx <= 1; sx += 2)
	{
		for (int32 sy = -1; sy <= 1; sy += 2)
		{
			for (int32 sz = -1; sz <= 1; sz += 2)
			{
				BoxPoints.Add(FVector(100.0f * sx, 10.0f * sy, 5.0f * sz));
			}
		}
	}

	TArray<TArray<FVector>> HullSets;
	HullSets.Add(RodPoints);
	HullSets.Add(BoxPoints);

	FB3SpawnOptions Opt;
	Opt.GravityScale = 0.0f;
	Opt.InitialAngularVelocity = FVector(-0.01, -10.0, -0.01) * (180.0 / PI); // rad/s -> deg/s

	// Visuals: box bucket for the paddle (engine cube 100cm), capsule bucket for the rod
	// (engine cylinder mesh 100 dia / 100 tall; capsule look approximates the 32-gon rod).
	TArray<FB3VisualAttachment> Visuals;
	Visuals.Add({ EBox3DShapeType::Box, FTransform(FQuat::Identity, FVector::ZeroVector, FVector(2.0, 0.2, 0.1)) });
	Visuals.Add({ EBox3DShapeType::Capsule, FTransform(FQuat::Identity, FVector(0.0, 0.0, 30.0), FVector(0.3, 0.3, 0.6)) });

	// box3d rotation quat(axisX, -PI/2) == UE quat(axisX, +PI/2) under the reflection.
	GyroBodyId = Sub->SpawnDynamicHullCompound(U(Origin, 0.0f, 2.0f, 0.0f),
		FQuat(FVector(1.0, 0.0, 0.0), 0.5 * PI), HullSets, 1000.0f, Opt, Visuals);
}
