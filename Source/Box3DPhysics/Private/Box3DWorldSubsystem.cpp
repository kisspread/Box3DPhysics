#include "Box3DWorldSubsystem.h"
#include "B3Convert.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/DirectionalLight.h"
#include "Components/DirectionalLightComponent.h"
#include "EngineUtils.h"
#include "DrawDebugHelpers.h"
#include "UObject/ConstructorHelpers.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionPerInstanceCustomData.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionIf.h"
#endif

namespace
{
	UStaticMesh* LoadBasicMesh(const TCHAR* Path)
	{
		return LoadObject<UStaticMesh>(nullptr, Path);
	}

#if WITH_EDITOR
	// Runtime-built material: PerInstanceCustomData[0] -> BaseColor.
	// value >= 0: normalized speed, lerp blue (slow) -> red (fast); value < 0: asleep, gray.
	UMaterial* MakeStateColorMaterial(UObject* Outer)
	{
		UMaterial* Mat = NewObject<UMaterial>(Outer, TEXT("B3StateColorMaterial"), RF_Transient);

		auto* Custom = NewObject<UMaterialExpressionPerInstanceCustomData>(Mat);
		Custom->DataIndex = 0;
		Mat->GetExpressionCollection().AddExpression(Custom);

		auto* Blue = NewObject<UMaterialExpressionConstant3Vector>(Mat);
		Blue->Constant = FLinearColor(0.05f, 0.3f, 1.0f);
		Mat->GetExpressionCollection().AddExpression(Blue);

		auto* Red = NewObject<UMaterialExpressionConstant3Vector>(Mat);
		Red->Constant = FLinearColor(1.0f, 0.05f, 0.05f);
		Mat->GetExpressionCollection().AddExpression(Red);

		auto* Gray = NewObject<UMaterialExpressionConstant3Vector>(Mat);
		Gray->Constant = FLinearColor(0.35f, 0.35f, 0.35f);
		Mat->GetExpressionCollection().AddExpression(Gray);

		auto* Lerp = NewObject<UMaterialExpressionLinearInterpolate>(Mat);
		Lerp->A.Expression = Blue;
		Lerp->B.Expression = Red;
		Lerp->Alpha.Expression = Custom;
		Mat->GetExpressionCollection().AddExpression(Lerp);

		auto* Zero = NewObject<UMaterialExpressionConstant>(Mat);
		Zero->R = 0.0f;
		Mat->GetExpressionCollection().AddExpression(Zero);

		auto* IfNode = NewObject<UMaterialExpressionIf>(Mat);
		IfNode->A.Expression = Custom;
		IfNode->B.Expression = Zero;
		IfNode->AGreaterThanB.Expression = Lerp;
		IfNode->AEqualsB.Expression = Lerp;
		IfNode->ALessThanB.Expression = Gray;
		Mat->GetExpressionCollection().AddExpression(IfNode);

		FExpressionInput* BaseColor = Mat->GetExpressionInputForProperty(MP_BaseColor);
		BaseColor->Expression = IfNode;
		BaseColor->OutputIndex = 0;

		Mat->PostEditChange();
		return Mat;
	}
#endif

	UInstancedStaticMeshComponent* MakeBucket(UWorld* World, UStaticMesh* Mesh, FName Name, UMaterialInterface* StateMaterial, bool bCastShadow)
	{
		UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(World, Name);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetMobility(EComponentMobility::Movable);
		// Thousands of dynamic instances; shadow rendering is pure GPU waste here. Toggleable for comparison.
		Comp->SetCastShadow(bCastShadow);
		Comp->bCastDynamicShadow = bCastShadow;
		if (StateMaterial)
		{
			Comp->SetMaterial(0, StateMaterial);
			Comp->NumCustomDataFloats = 1;
		}
		// These components have no owning Actor; register directly against the World.
		Comp->RegisterComponentWithWorld(World);
		return Comp;
	}
}

void UBox3DWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.IsGameWorld())
	{
		return;
	}
	CreateWorld();
	CreateBuckets(&InWorld);
	CreateGround();
}

void UBox3DWorldSubsystem::Deinitialize()
{
	DestroyWorld();
	Super::Deinitialize();
}

bool UBox3DWorldSubsystem::IsTickable() const
{
	return bWorldCreated;
}

TStatId UBox3DWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UBox3DWorldSubsystem, STATGROUP_Tickables);
}

void UBox3DWorldSubsystem::CreateWorld()
{
	b3WorldDef Def = b3DefaultWorldDef();
	Def.gravity = B3Convert::ToB3(FVector(0.0, 0.0, -980.0)); // UE cm/s^2 -> box3d m/s^2
	// Match the box3d samples: multithreaded solver (samples use cores/2, clamped to [1, B3_MAX_WORKERS]).
	// workerCount <= 1 would run single-threaded, which is the main large-scene perf bottleneck.
	Def.workerCount = (uint32_t)FMath::Clamp(FPlatformMisc::NumberOfCores() / 2, 1, 8);
	WorldId = b3CreateWorld(&Def);
	bWorldCreated = b3World_IsValid(WorldId);
	Accumulator = 0.0f;
}

void UBox3DWorldSubsystem::DestroyWorld()
{
	if (bWorldCreated)
	{
		b3DestroyWorld(WorldId);
		bWorldCreated = false;
	}
	Instances.Reset();
	Joints.Reset();
	MouseBodyId = b3_nullBodyId;
	MouseJointId = b3_nullJointId;
	bGrabbing = false;
	MouseFraction = 0.0f;
}

void UBox3DWorldSubsystem::CreateBuckets(UWorld* InWorld)
{
	UMaterialInterface* StateMaterial = nullptr;
#if WITH_EDITOR
	if (!StateColorMaterial)
	{
		StateColorMaterial = MakeStateColorMaterial(InWorld);
	}
	if (bEnableStateColoring)
	{
		StateMaterial = StateColorMaterial;
	}
#endif

	Buckets.SetNum(3);
	Buckets[(int32)EBox3DShapeType::Box] = MakeBucket(InWorld, LoadBasicMesh(TEXT("/Engine/BasicShapes/Cube.Cube")), TEXT("B3Bucket_Box"), StateMaterial, bCastShadow);
	Buckets[(int32)EBox3DShapeType::Sphere] = MakeBucket(InWorld, LoadBasicMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere")), TEXT("B3Bucket_Sphere"), StateMaterial, bCastShadow);
	Buckets[(int32)EBox3DShapeType::Capsule] = MakeBucket(InWorld, LoadBasicMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")), TEXT("B3Bucket_Capsule"), StateMaterial, bCastShadow);

	GroundBucket = MakeBucket(InWorld, LoadBasicMesh(TEXT("/Engine/BasicShapes/Cube.Cube")), TEXT("B3Bucket_Ground"), nullptr, bCastShadow);

	if (bCastShadow)
	{
		EnsureMovableDirectionalLight();
	}
}

void UBox3DWorldSubsystem::CreateGround()
{
	if (!bWorldCreated)
	{
		return;
	}

	// Static ground: large thin box, top surface at UE Z=0.
	const float HalfSizeM = 50.0f;
	const float HalfThickM = 0.5f;

	b3BodyDef BodyDef = b3DefaultBodyDef();
	BodyDef.type = b3_staticBody;
	BodyDef.position = B3Convert::ToB3Pos(FVector(0.0, 0.0, -HalfThickM * 100.0));
	b3BodyId GroundBody = b3CreateBody(WorldId, &BodyDef);

	b3BoxHull GroundHull = b3MakeBoxHull(HalfSizeM, HalfThickM, HalfSizeM); // box3d x, y(up), z
	b3ShapeDef ShapeDef = b3DefaultShapeDef();
	b3CreateHullShape(GroundBody, &ShapeDef, &GroundHull.base);

	// Visual: one scaled cube instance (engine cube is 100cm).
	if (GroundBucket)
	{
		const FVector Scale(HalfSizeM * 2.0f, HalfSizeM * 2.0f, HalfThickM * 2.0f);
		GroundBucket->AddInstance(FTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, -HalfThickM * 100.0), Scale), true);
	}
}

int32 UBox3DWorldSubsystem::SpawnShape(EBox3DShapeType Type, FVector Location, FRotator Rotation, FVector Scale,
	const FB3SpawnOptions& Options, const TFunction<void(b3BodyId, b3ShapeDef&)>& AddShapeFn)
{
	return SpawnShapeFull(Type, Location, Rotation.Quaternion(), Options, 0,
		FTransform(FQuat::Identity, FVector::ZeroVector, Scale), AddShapeFn);
}

int32 UBox3DWorldSubsystem::SpawnShapeFull(EBox3DShapeType Type, FVector Location, FQuat Rotation,
	const FB3SpawnOptions& Options, int32 CollisionGroupId, const FTransform& VisualOffset,
	const TFunction<void(b3BodyId, b3ShapeDef&)>& AddShapeFn)
{
	if (!bWorldCreated)
	{
		return INDEX_NONE;
	}

	b3BodyDef BodyDef = b3DefaultBodyDef();
	BodyDef.type = Options.bStatic ? b3_staticBody : b3_dynamicBody;
	BodyDef.position = B3Convert::ToB3Pos(Location);
	BodyDef.rotation = B3Convert::ToB3(Rotation);
	BodyDef.linearVelocity = B3Convert::ToB3(Options.InitialVelocity);
	BodyDef.gravityScale = Options.GravityScale;
	BodyDef.isBullet = Options.bBullet;
	if (!Options.InitialAngularVelocity.IsNearlyZero())
	{
		// Pseudovector: w_b3 = -M * w_ue (reflection sign), deg/s -> rad/s.
		const FVector W = Options.InitialAngularVelocity * (PI / 180.0f);
		BodyDef.angularVelocity = b3Vec3{ float(-W.X), float(-W.Z), float(-W.Y) };
	}
	if (Options.SleepThreshold > 0.0f)
	{
		BodyDef.sleepThreshold = Options.SleepThreshold * B3Convert::CmToM;
	}

	const int32 NewIndex = Instances.AddDefaulted();
	BodyDef.userData = reinterpret_cast<void*>(static_cast<intptr_t>(NewIndex));

	b3BodyId BodyId = b3CreateBody(WorldId, &BodyDef);

	b3ShapeDef ShapeDef = b3DefaultShapeDef();
	if (Options.bSensor)
	{
		ShapeDef.isSensor = true;
		ShapeDef.enableSensorEvents = true;
	}
	if (Options.bEnableSensorEvents)
	{
		ShapeDef.enableSensorEvents = true;
	}
	if (CollisionGroupId != 0)
	{
		ShapeDef.filter.groupIndex = CollisionGroupId;
	}
	AddShapeFn(BodyId, ShapeDef);

	int32 InstanceIndex = INDEX_NONE;
	if (!Options.bSensor)
	{
		UInstancedStaticMeshComponent* Bucket = Buckets[(int32)Type];
		// UE FTransform: A * B applies A in B's frame, so the inner (local) offset goes first.
		InstanceIndex = Bucket->AddInstance(VisualOffset * FTransform(Rotation, Location), true);
	}

	FInstanceRecord& Rec = Instances[NewIndex];
	Rec.BodyId = BodyId;
	Rec.BucketIndex = (int32)Type;
	Rec.InstanceIndex = InstanceIndex;
	Rec.Scale = VisualOffset.GetScale3D();
	Rec.VisualOffset = VisualOffset;
	return NewIndex;
}

int32 UBox3DWorldSubsystem::SpawnBoxEx(FVector Location, FRotator Rotation, FVector HalfExtents, float Density, const FB3SpawnOptions& Options)
{
	const FVector Scale = HalfExtents * 2.0f / 100.0f; // engine cube is 100cm
	return SpawnShape(EBox3DShapeType::Box, Location, Rotation, Scale, Options,
		[HalfExtents, Density](b3BodyId BodyId, b3ShapeDef& Def)
		{
			Def.density = Density;
			const b3Vec3 H = B3Convert::ToB3(HalfExtents);
			b3BoxHull Hull = b3MakeBoxHull(H.x, H.y, H.z);
			b3CreateHullShape(BodyId, &Def, &Hull.base);
		});
}

int32 UBox3DWorldSubsystem::SpawnBox(FVector Location, FRotator Rotation, FVector HalfExtents, float Density)
{
	return SpawnBoxEx(Location, Rotation, HalfExtents, Density, FB3SpawnOptions());
}

int32 UBox3DWorldSubsystem::SpawnSphereEx(FVector Location, FRotator Rotation, float Radius, float Density, const FB3SpawnOptions& Options)
{
	const FVector Scale = FVector(Radius * 2.0f / 100.0f);
	return SpawnShape(EBox3DShapeType::Sphere, Location, Rotation, Scale, Options,
		[Radius, Density](b3BodyId BodyId, b3ShapeDef& Def)
		{
			Def.density = Density;
			b3Sphere Sphere;
			Sphere.center = b3Vec3{ 0.0f, 0.0f, 0.0f };
			Sphere.radius = Radius * B3Convert::CmToM;
			b3CreateSphereShape(BodyId, &Def, &Sphere);
		});
}

int32 UBox3DWorldSubsystem::SpawnSphere(FVector Location, FRotator Rotation, float Radius, float Density)
{
	return SpawnSphereEx(Location, Rotation, Radius, Density, FB3SpawnOptions());
}

int32 UBox3DWorldSubsystem::SpawnCapsule(FVector Location, FRotator Rotation, float Radius, float HalfHeight, float Density)
{
	// Engine cylinder mesh: 100cm diameter, 100cm tall, Z axis.
	const float FullHeight = (HalfHeight + Radius) * 2.0f;
	const FVector Scale(Radius * 2.0f / 100.0f, Radius * 2.0f / 100.0f, FullHeight / 100.0f);
	return SpawnShape(EBox3DShapeType::Capsule, Location, Rotation, Scale, FB3SpawnOptions(),
		[Radius, HalfHeight, Density](b3BodyId BodyId, b3ShapeDef& Def)
		{
			Def.density = Density;
			// UE capsule axis is Z; Z maps to box3d Y.
			const float HalfM = HalfHeight * B3Convert::CmToM;
			const float RadiusM = Radius * B3Convert::CmToM;
			b3Capsule Capsule;
			Capsule.center1 = b3Vec3{ 0.0f, -HalfM, 0.0f };
			Capsule.center2 = b3Vec3{ 0.0f, HalfM, 0.0f };
			Capsule.radius = RadiusM;
			b3CreateCapsuleShape(BodyId, &Def, &Capsule);
		});
}

int32 UBox3DWorldSubsystem::SpawnAnchor(FVector Location)
{
	if (!bWorldCreated)
	{
		return INDEX_NONE;
	}
	b3BodyDef BodyDef = b3DefaultBodyDef();
	BodyDef.type = b3_staticBody;
	BodyDef.position = B3Convert::ToB3Pos(Location);

	const int32 NewIndex = Instances.AddDefaulted();
	FInstanceRecord& Rec = Instances[NewIndex];
	Rec.BodyId = b3CreateBody(WorldId, &BodyDef);
	Rec.BucketIndex = INDEX_NONE;
	Rec.InstanceIndex = INDEX_NONE;
	return NewIndex;
}

int32 UBox3DWorldSubsystem::SpawnKinematicHullCompound(FVector Location, FQuat Rotation,
	FVector AngularVelocityDegPerSec, FVector LinearVelocityCmPerSec,
	const TArray<TArray<FVector>>& HullPointSets)
{
	if (!bWorldCreated || HullPointSets.Num() == 0)
	{
		return INDEX_NONE;
	}

	b3BodyDef BodyDef = b3DefaultBodyDef();
	BodyDef.type = b3_kinematicBody;
	BodyDef.position = B3Convert::ToB3Pos(Location);
	BodyDef.rotation = B3Convert::ToB3(Rotation);
	BodyDef.linearVelocity = B3Convert::ToB3(LinearVelocityCmPerSec);
	// Angular velocity is a pseudovector: under the Y<->Z reflection M (det -1) it transforms
	// with an extra sign, w_b3 = -M * w_ue, unlike polar vectors (B3Convert::ToB3).
	const FVector W = AngularVelocityDegPerSec * (PI / 180.0f);
	BodyDef.angularVelocity = b3Vec3{ float(-W.X), float(-W.Z), float(-W.Y) };

	const int32 NewIndex = Instances.AddDefaulted();
	BodyDef.userData = reinterpret_cast<void*>(static_cast<intptr_t>(NewIndex));
	b3BodyId BodyId = b3CreateBody(WorldId, &BodyDef);

	b3ShapeDef ShapeDef = b3DefaultShapeDef();
	for (const TArray<FVector>& Points : HullPointSets)
	{
		TArray<b3Vec3> B3Points;
		B3Points.SetNumUninitialized(Points.Num());
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			const b3Pos P = B3Convert::ToB3Pos(Points[i]);
			B3Points[i] = b3Vec3{ P.x, P.y, P.z };
		}
		b3HullData* Hull = b3CreateHull(B3Points.GetData(), B3Points.Num(), B3Points.Num());
		b3CreateHullShape(BodyId, &ShapeDef, Hull);
		b3DestroyHull(Hull);
	}

	FInstanceRecord& Rec = Instances[NewIndex];
	Rec.BodyId = BodyId;
	Rec.BucketIndex = INDEX_NONE;
	Rec.InstanceIndex = INDEX_NONE;
	return NewIndex;
}

FTransform UBox3DWorldSubsystem::GetInstanceTransform(int32 InstanceId) const
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceId))
	{
		return FTransform::Identity;
	}
	const b3WorldTransform T = b3Body_GetTransform(Instances[InstanceId].BodyId);
	return FTransform(B3Convert::ToUE(T.q), B3Convert::ToUE(T.p));
}

int32 UBox3DWorldSubsystem::SpawnDynamicHullCompound(FVector Location, FQuat Rotation,
	const TArray<TArray<FVector>>& HullPointSets, float Density, const FB3SpawnOptions& Options,
	const TArray<FB3VisualAttachment>& Visuals)
{
	if (!bWorldCreated || HullPointSets.Num() == 0)
	{
		return INDEX_NONE;
	}

	b3BodyDef BodyDef = b3DefaultBodyDef();
	BodyDef.type = b3_dynamicBody;
	BodyDef.position = B3Convert::ToB3Pos(Location);
	BodyDef.rotation = B3Convert::ToB3(Rotation);
	BodyDef.linearVelocity = B3Convert::ToB3(Options.InitialVelocity);
	BodyDef.gravityScale = Options.GravityScale;

	const int32 NewIndex = Instances.AddDefaulted();
	BodyDef.userData = reinterpret_cast<void*>(static_cast<intptr_t>(NewIndex));
	b3BodyId BodyId = b3CreateBody(WorldId, &BodyDef);

	// Official GyroscopicTorque scheme: shapes do NOT update body mass individually;
	// mass/COM/inertia come from one b3Body_ApplyMassFromShapes over the full compound.
	b3ShapeDef ShapeDef = b3DefaultShapeDef();
	ShapeDef.density = Density;
	ShapeDef.updateBodyMass = false;
	for (const TArray<FVector>& Points : HullPointSets)
	{
		TArray<b3Vec3> B3Points;
		B3Points.SetNumUninitialized(Points.Num());
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			const b3Pos P = B3Convert::ToB3Pos(Points[i]);
			B3Points[i] = b3Vec3{ P.x, P.y, P.z };
		}
		b3HullData* Hull = b3CreateHull(B3Points.GetData(), B3Points.Num(), B3Points.Num());
		b3CreateHullShape(BodyId, &ShapeDef, Hull);
		b3DestroyHull(Hull);
	}
	b3Body_ApplyMassFromShapes(BodyId);

	// Display-level gyro diagnostics (Verbose logs stay off by default; the compound spawn
	// is the Dzhanibekov verification path, one line per scene).
	{
		const b3MassData MD = b3Body_GetMassData(BodyId);
		UE_LOG(LogTemp, Display, TEXT("[Box3DSample] compound mass=%.2fkg com_ue=(%.3f,%.3f,%.3f)cm I_ue=(%.2f,%.2f,%.2f)kg*m^2"),
			MD.mass, MD.center.x * 100.0f, MD.center.z * 100.0f, MD.center.y * 100.0f,
			MD.inertia.cx.x, MD.inertia.cz.z, MD.inertia.cy.y);
	}

	// Set angular velocity AFTER the local center of mass is fixed (sample ordering).
	if (!Options.InitialAngularVelocity.IsNearlyZero())
	{
		const FVector W = Options.InitialAngularVelocity * (PI / 180.0f);
		b3Body_SetAngularVelocity(BodyId, b3Vec3{ float(-W.X), float(-W.Z), float(-W.Y) });
	}

	FInstanceRecord& Rec = Instances[NewIndex];
	Rec.BodyId = BodyId;
	Rec.BucketIndex = INDEX_NONE;
	Rec.InstanceIndex = INDEX_NONE;

	const FTransform BodyTM(Rotation, Location);
	for (const FB3VisualAttachment& Attachment : Visuals)
	{
		UInstancedStaticMeshComponent* Bucket = Buckets[(int32)Attachment.Type];
		const int32 InstanceIndex = Bucket->AddInstance(Attachment.VisualOffset * BodyTM, true);
		Rec.ExtraVisuals.Add(MakeTuple((int32)Attachment.Type, InstanceIndex, Attachment.VisualOffset));
	}
	return NewIndex;
}

FVector UBox3DWorldSubsystem::GetAngularVelocityDegPerSec(int32 InstanceId) const
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceId))
	{
		return FVector::ZeroVector;
	}
	const b3Vec3 W = b3Body_GetAngularVelocity(Instances[InstanceId].BodyId);
	// Pseudovector inverse of the spawn conversion: w_ue = -M * w_b3.
	return FVector(double(-W.x), double(-W.z), double(-W.y)) * (180.0 / PI);
}

FVector UBox3DWorldSubsystem::GetAngularMomentum(int32 InstanceId) const
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceId))
	{
		return FVector::ZeroVector;
	}
	const b3BodyId BodyId = Instances[InstanceId].BodyId;
	const b3Matrix3 I = b3Body_GetLocalRotationalInertia(BodyId); // about the COM, body frame
	const b3Quat Q = b3Body_GetRotation(BodyId);
	const b3Vec3 W = b3Body_GetAngularVelocity(BodyId);
	const b3Vec3 Lw = b3RotateVector(Q, b3MulMV(I, b3InvRotateVector(Q, W)));
	// Pseudovector conversion (same as angular velocity); kg*m^2/s -> kg*cm^2/s.
	return FVector(double(-Lw.x), double(-Lw.z), double(-Lw.y)) * 10000.0;
}

FVector UBox3DWorldSubsystem::GetWorldCenterOfMass(int32 InstanceId) const
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceId))
	{
		return FVector::ZeroVector;
	}
	return B3Convert::ToUE(b3Body_GetWorldCenter(Instances[InstanceId].BodyId));
}

void UBox3DWorldSubsystem::ApplyLinearImpulse(int32 InstanceId, FVector Impulse, FVector WorldPoint)
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceId))
	{
		return;
	}
	b3Body_ApplyLinearImpulse(Instances[InstanceId].BodyId, B3Convert::ToB3(Impulse), B3Convert::ToB3Pos(WorldPoint), true);
}

void UBox3DWorldSubsystem::SetLinearVelocity(int32 InstanceId, FVector Velocity)
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceId))
	{
		return;
	}
	b3Body_SetLinearVelocity(Instances[InstanceId].BodyId, B3Convert::ToB3(Velocity));
}

int32 UBox3DWorldSubsystem::CreateSphericalJoint(int32 InstanceA, int32 InstanceB, FVector WorldPivot,
	bool bEnableSpring, float Hertz, float DampingRatio, bool bEnableMotor, float MaxMotorTorque, float ConstraintHertz)
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceA) || !Instances.IsValidIndex(InstanceB))
	{
		return INDEX_NONE;
	}

	b3SphericalJointDef JointDef = b3DefaultSphericalJointDef();
	JointDef.base.bodyIdA = Instances[InstanceA].BodyId;
	JointDef.base.bodyIdB = Instances[InstanceB].BodyId;
	const b3Pos Pivot = B3Convert::ToB3Pos(WorldPivot);
	JointDef.base.localFrameA.p = b3Body_GetLocalPoint(JointDef.base.bodyIdA, Pivot);
	JointDef.base.localFrameB.p = b3Body_GetLocalPoint(JointDef.base.bodyIdB, Pivot);
	JointDef.enableSpring = bEnableSpring;
	JointDef.hertz = Hertz;
	JointDef.dampingRatio = DampingRatio;
	JointDef.enableMotor = bEnableMotor;
	JointDef.maxMotorTorque = MaxMotorTorque;
	if (ConstraintHertz > 0.0f)
	{
		JointDef.base.constraintHertz = ConstraintHertz;
	}

	FJointRecord Rec;
	Rec.JointId = b3CreateSphericalJoint(WorldId, &JointDef);
	Rec.InstanceA = InstanceA;
	Rec.InstanceB = InstanceB;
	return Joints.Add(Rec);
}

FVector UBox3DWorldSubsystem::GetInstanceLocation(int32 InstanceId) const
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceId))
	{
		return FVector::ZeroVector;
	}
	const b3WorldTransform T = b3Body_GetTransform(Instances[InstanceId].BodyId);
	return B3Convert::ToUE(T.p);
}

void UBox3DWorldSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bWorldCreated)
	{
		return;
	}
	LastDeltaTime = DeltaTime;

	Accumulator += FMath::Min(DeltaTime, 0.25f);
	int32 Steps = 0;
	while (Accumulator >= FixedTimeStep && Steps < MaxStepsPerTick)
	{
		b3World_Step(WorldId, FixedTimeStep, SubStepCount);
		Accumulator -= FixedTimeStep;
		++Steps;
	}
	if (Steps == MaxStepsPerTick)
	{
		Accumulator = 0.0f; // avoid spiral of death
	}

	SyncMovedBodies();
	ProcessSensorEvents();
	if (bDrawJointDebug)
	{
		DrawJointDebug();
	}

	if (bLogBodyStats && ++StatsTickCounter >= 300)
	{
		StatsTickCounter = 0;
		const b3Counters C = b3World_GetCounters(WorldId);
		// islandCount tracks awake islands; it collapses toward ~0 when bodies sleep.
		UE_LOG(LogTemp, Log, TEXT("[Box3D] bodies=%d awakeIslands=%d contacts=%d joints=%d"),
			C.bodyCount, C.islandCount, C.contactCount, C.jointCount);
	}
}

void UBox3DWorldSubsystem::ProcessSensorEvents()
{
	const b3SensorEvents Events = b3World_GetSensorEvents(WorldId);
	for (int32 i = 0; i < Events.beginCount; ++i)
	{
		const b3SensorBeginTouchEvent& Ev = Events.beginEvents[i];
		if (!b3Shape_IsValid(Ev.visitorShapeId) || !b3Shape_IsValid(Ev.sensorShapeId))
		{
			continue;
		}
		const FVector VisitorLoc = B3Convert::ToUE(b3Body_GetTransform(b3Shape_GetBody(Ev.visitorShapeId)).p);
		const FVector SensorLoc = B3Convert::ToUE(b3Body_GetTransform(b3Shape_GetBody(Ev.sensorShapeId)).p);
		OnSensorBeginTouch.Broadcast(SensorLoc, VisitorLoc);
		if (UWorld* World = GetWorld())
		{
			DrawDebugSphere(World, VisitorLoc, 60.0f, 16, FColor::Orange, false, 2.0f);
		}
	}
}

void UBox3DWorldSubsystem::DrawJointDebug()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (const FJointRecord& J : Joints)
	{
		const FVector A = GetInstanceLocation(J.InstanceA);
		const FVector B = GetInstanceLocation(J.InstanceB);
		DrawDebugLine(World, A, B, FColor::Cyan, false, -1.0f, 0, 2.0f);
	}
}

void UBox3DWorldSubsystem::SyncMovedBodies()
{
	const b3BodyEvents Events = b3World_GetBodyEvents(WorldId);

	// Group moved instances per bucket.
	TMap<int32, TArray<TPair<int32, FTransform>>> Pending;
	for (int32 i = 0; i < Events.moveCount; ++i)
	{
		const b3BodyMoveEvent& Ev = Events.moveEvents[i];
		const intptr_t Raw = reinterpret_cast<intptr_t>(Ev.userData);
		if (Raw < 0 || Raw >= Instances.Num())
		{
			continue;
		}
		const FInstanceRecord& Rec = Instances[(int32)Raw];
		const FTransform BodyTM(B3Convert::ToUE(Ev.transform.q), B3Convert::ToUE(Ev.transform.p), FVector::OneVector);
		if (Rec.InstanceIndex != INDEX_NONE)
		{
			Pending.FindOrAdd(Rec.BucketIndex).Add({ Rec.InstanceIndex, Rec.VisualOffset * BodyTM });
		}
		// Compound-body extra visuals ride the same body transform.
		for (const TTuple<int32, int32, FTransform>& Extra : Rec.ExtraVisuals)
		{
			Pending.FindOrAdd(Extra.Get<0>()).Add({ Extra.Get<1>(), Extra.Get<2>() * BodyTM });
		}
		if (Rec.InstanceIndex == INDEX_NONE && Rec.ExtraVisuals.Num() == 0)
		{
			continue;
		}

		// Per-instance state coloring: asleep -> -1 (gray), else normalized speed 0..1 (blue -> red).
		if (bEnableStateColoring)
		{
			float Value = -1.0f;
			if (b3Body_IsAwake(Rec.BodyId))
			{
				const b3Vec3 V = b3Body_GetLinearVelocity(Rec.BodyId);
				constexpr float ReferenceSpeed = 6.0f; // m/s
				Value = FMath::Clamp(b3Length(V) / ReferenceSpeed, 0.0f, 1.0f);
			}
			// Dirty check: avoid redundant custom-data writes (and their render-thread cost).
			if (FMath::Abs(Value - Rec.LastColorValue) > 0.05f)
			{
				Instances[(int32)Raw].LastColorValue = Value;
				if (Rec.InstanceIndex != INDEX_NONE)
				{
					Buckets[Rec.BucketIndex]->SetCustomDataValue(Rec.InstanceIndex, 0, Value);
				}
				for (const TTuple<int32, int32, FTransform>& Extra : Rec.ExtraVisuals)
				{
					Buckets[Extra.Get<0>()]->SetCustomDataValue(Extra.Get<1>(), 0, Value);
				}
			}
		}
	}

	for (auto& Pair : Pending)
	{
		UInstancedStaticMeshComponent* Bucket = Buckets[Pair.Key];
		// Sort by instance index so we can batch contiguous runs.
		Pair.Value.Sort([](const TPair<int32, FTransform>& A, const TPair<int32, FTransform>& B)
		{
			return A.Key < B.Key;
		});

		int32 i = 0;
		const int32 Num = Pair.Value.Num();
		while (i < Num)
		{
			int32 j = i + 1;
			while (j < Num && Pair.Value[j].Key == Pair.Value[j - 1].Key + 1)
			{
				++j;
			}
			TArray<FTransform> Run;
			Run.Reserve(j - i);
			for (int32 k = i; k < j; ++k)
			{
				Run.Add(Pair.Value[k].Value);
			}
			Bucket->BatchUpdateInstancesTransforms(Pair.Value[i].Key, Run, /*bWorldSpace=*/true, /*bMarkRenderStateDirty=*/false, /*bTeleport=*/true);
			i = j;
		}
		Bucket->MarkRenderStateDirty();
	}
}

void UBox3DWorldSubsystem::SetStateColoringEnabled(bool bEnabled)
{
	bEnableStateColoring = bEnabled;
	int32 Applied = 0;
#if WITH_EDITOR
	for (UInstancedStaticMeshComponent* Bucket : Buckets)
	{
		if (!Bucket)
		{
			continue;
		}
		if (bEnabled && StateColorMaterial)
		{
			Bucket->SetMaterial(0, StateColorMaterial);
			Bucket->NumCustomDataFloats = 1;
		}
		else
		{
			Bucket->SetMaterial(0, nullptr); // back to the mesh default material
		}
		++Applied;
		Bucket->MarkRenderStateDirty();
	}
#endif
	UE_LOG(LogTemp, Log, TEXT("[Box3D] StateColoring -> %d (buckets=%d, material=%s)"),
		bEnabled ? 1 : 0, Applied, StateColorMaterial ? TEXT("ok") : TEXT("null"));
}

void UBox3DWorldSubsystem::SetCastShadowEnabled(bool bEnabled)
{
	bCastShadow = bEnabled;
	for (UInstancedStaticMeshComponent* Bucket : Buckets)
	{
		if (Bucket)
		{
			// SetCastShadow only flips bCastShadow; movable components also need
			// bCastDynamicShadow or no shadow map is ever rendered for them.
			Bucket->SetCastShadow(bEnabled);
			Bucket->bCastDynamicShadow = bEnabled;
			Bucket->MarkRenderStateDirty();
			UE_LOG(LogTemp, Log, TEXT("[Box3D] Bucket %s: CastShadow=%d DynamicShadow=%d"),
				*Bucket->GetName(), Bucket->CastShadow ? 1 : 0, Bucket->bCastDynamicShadow ? 1 : 0);
		}
	}
	if (GroundBucket)
	{
		GroundBucket->SetCastShadow(bEnabled);
		GroundBucket->bCastDynamicShadow = bEnabled;
		GroundBucket->MarkRenderStateDirty();
	}
	if (bEnabled)
	{
		EnsureMovableDirectionalLight();
	}
}

void UBox3DWorldSubsystem::EnsureMovableDirectionalLight()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	// Classic UE pitfall: a Stationary directional light has DynamicShadowDistanceStationaryLight = 0
	// by default, so dynamic objects cast NO shadow. Force Movable (cascaded shadow maps) instead.
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		UDirectionalLightComponent* LightComp = It->GetComponent();
		if (LightComp && LightComp->Mobility != EComponentMobility::Movable)
		{
			LightComp->SetMobility(EComponentMobility::Movable);
			UE_LOG(LogTemp, Warning, TEXT("[Box3D] DirectionalLight '%s' was Stationary/Static; forced to Movable so instances cast shadows."),
				*It->GetName());
		}
	}
}

int32 UBox3DWorldSubsystem::SpawnCapsuleLocal(FVector Location, FQuat Rotation, FVector LocalCenter1, FVector LocalCenter2,
	float Radius, float Density, int32 CollisionGroupId)
{
	// Cylinder mesh axis is UE Z; compute a visual offset that maps it onto the capsule's local axis.
	const FVector Delta = LocalCenter2 - LocalCenter1;
	const float Length = Delta.Size();
	const FVector Dir = Length > KINDA_SMALL_NUMBER ? Delta / Length : FVector::ZAxisVector;
	const FQuat OffsetRot = FQuat::FindBetweenVectors(FVector::ZAxisVector, Dir);
	const FVector OffsetPos = (LocalCenter1 + LocalCenter2) * 0.5f;
	const FVector Scale(Radius * 2.0f / 100.0f, Radius * 2.0f / 100.0f, (Length + 2.0f * Radius) / 100.0f);

	return SpawnShapeFull(EBox3DShapeType::Capsule, Location, Rotation, FB3SpawnOptions(), CollisionGroupId,
		FTransform(OffsetRot, OffsetPos, Scale),
		[LocalCenter1, LocalCenter2, Radius, Density](b3BodyId BodyId, b3ShapeDef& Def)
		{
			Def.density = Density;
			b3Capsule Capsule;
			Capsule.center1 = B3Convert::ToB3(LocalCenter1);
			Capsule.center2 = B3Convert::ToB3(LocalCenter2);
			Capsule.radius = Radius * B3Convert::CmToM;
			b3CreateCapsuleShape(BodyId, &Def, &Capsule);
		});
}

int32 UBox3DWorldSubsystem::CreateSphericalJointEx(int32 InstanceA, int32 InstanceB,
	FVector LocalPosA, FQuat LocalRotA, FVector LocalPosB, FQuat LocalRotB,
	float ConeAngleDeg, float TwistMinDeg, float TwistMaxDeg,
	float SpringHertz, float SpringDamping, float MaxMotorTorque)
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceA) || !Instances.IsValidIndex(InstanceB))
	{
		return INDEX_NONE;
	}

	b3SphericalJointDef JointDef = b3DefaultSphericalJointDef();
	JointDef.base.bodyIdA = Instances[InstanceA].BodyId;
	JointDef.base.bodyIdB = Instances[InstanceB].BodyId;
	JointDef.base.localFrameA.p = B3Convert::ToB3(LocalPosA);
	JointDef.base.localFrameA.q = B3Convert::ToB3(LocalRotA);
	JointDef.base.localFrameB.p = B3Convert::ToB3(LocalPosB);
	JointDef.base.localFrameB.q = B3Convert::ToB3(LocalRotB);
	JointDef.enableConeLimit = true;
	JointDef.coneAngle = FMath::DegreesToRadians(ConeAngleDeg);
	JointDef.enableTwistLimit = true;
	JointDef.lowerTwistAngle = FMath::DegreesToRadians(TwistMinDeg);
	JointDef.upperTwistAngle = FMath::DegreesToRadians(TwistMaxDeg);
	JointDef.enableSpring = SpringHertz > 0.0f;
	JointDef.hertz = SpringHertz;
	JointDef.dampingRatio = SpringDamping;
	JointDef.enableMotor = true;
	JointDef.maxMotorTorque = MaxMotorTorque;

	FJointRecord Rec;
	Rec.JointId = b3CreateSphericalJoint(WorldId, &JointDef);
	Rec.InstanceA = InstanceA;
	Rec.InstanceB = InstanceB;
	return Joints.Add(Rec);
}

int32 UBox3DWorldSubsystem::CreateRevoluteJointEx(int32 InstanceA, int32 InstanceB,
	FVector LocalPosA, FQuat LocalRotA, FVector LocalPosB, FQuat LocalRotB,
	float LowerAngleDeg, float UpperAngleDeg,
	float SpringHertz, float SpringDamping, float MaxMotorTorque)
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceA) || !Instances.IsValidIndex(InstanceB))
	{
		return INDEX_NONE;
	}

	b3RevoluteJointDef JointDef = b3DefaultRevoluteJointDef();
	JointDef.base.bodyIdA = Instances[InstanceA].BodyId;
	JointDef.base.bodyIdB = Instances[InstanceB].BodyId;
	JointDef.base.localFrameA.p = B3Convert::ToB3(LocalPosA);
	JointDef.base.localFrameA.q = B3Convert::ToB3(LocalRotA);
	JointDef.base.localFrameB.p = B3Convert::ToB3(LocalPosB);
	JointDef.base.localFrameB.q = B3Convert::ToB3(LocalRotB);
	JointDef.enableLimit = true;
	JointDef.lowerAngle = FMath::DegreesToRadians(LowerAngleDeg);
	JointDef.upperAngle = FMath::DegreesToRadians(UpperAngleDeg);
	JointDef.enableSpring = SpringHertz > 0.0f;
	JointDef.hertz = SpringHertz;
	JointDef.dampingRatio = SpringDamping;
	JointDef.enableMotor = true;
	JointDef.maxMotorTorque = MaxMotorTorque;

	FJointRecord Rec;
	Rec.JointId = b3CreateRevoluteJoint(WorldId, &JointDef);
	Rec.InstanceA = InstanceA;
	Rec.InstanceB = InstanceB;
	return Joints.Add(Rec);
}

int32 UBox3DWorldSubsystem::CreateFilterJoint(int32 InstanceA, int32 InstanceB)
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceA) || !Instances.IsValidIndex(InstanceB))
	{
		return INDEX_NONE;
	}
	b3FilterJointDef JointDef = b3DefaultFilterJointDef();
	JointDef.base.bodyIdA = Instances[InstanceA].BodyId;
	JointDef.base.bodyIdB = Instances[InstanceB].BodyId;
	FJointRecord Rec;
	Rec.JointId = b3CreateFilterJoint(WorldId, &JointDef);
	Rec.InstanceA = InstanceA;
	Rec.InstanceB = InstanceB;
	return Joints.Add(Rec);
}

void UBox3DWorldSubsystem::ApplyAngularImpulse(int32 InstanceId, FVector Impulse)
{
	if (!bWorldCreated || !Instances.IsValidIndex(InstanceId))
	{
		return;
	}
	b3Body_ApplyAngularImpulse(Instances[InstanceId].BodyId, B3Convert::ToB3(Impulse), true);
}

int32 UBox3DWorldSubsystem::FireSphere(FVector Origin, FVector Direction, float SpeedCmPerSec, float RadiusCm)
{
	// box3d samples (Sample::MouseDown, Shift+click): 0.25m sphere, density x4, bullet, 20 m/s.
	FB3SpawnOptions Options;
	Options.InitialVelocity = Direction.GetSafeNormal() * SpeedCmPerSec;
	Options.bBullet = true;
	return SpawnSphereEx(Origin, FRotator::ZeroRotator, RadiusCm, 4000.0f, Options);
}

bool UBox3DWorldSubsystem::RaycastDynamicBody(FVector RayStart, FVector RayDirection, float MaxDistanceCm,
	FVector& OutHitPoint, FVector& OutBodyLocation)
{
	if (!bWorldCreated)
	{
		return false;
	}
	const b3Pos Origin = B3Convert::ToB3Pos(RayStart);
	const b3Vec3 Translation = B3Convert::ToB3(RayDirection.GetSafeNormal() * MaxDistanceCm);
	b3QueryFilter Filter = b3DefaultQueryFilter();
	const b3RayResult Result = b3World_CastRayClosest(WorldId, Origin, Translation, Filter);
	const b3BodyId HitBody = Result.hit ? b3Shape_GetBody(Result.shapeId) : b3_nullBodyId;
	if (!Result.hit || b3Body_GetType(HitBody) != b3_dynamicBody)
	{
		return false;
	}
	OutHitPoint = B3Convert::ToUE(Result.point);
	OutBodyLocation = B3Convert::ToUE(b3Body_GetTransform(HitBody).p);
	return true;
}

bool UBox3DWorldSubsystem::BeginGrab(FVector RayStart, FVector RayDirection, float MaxDistanceCm,
	float Hertz, float DampingRatio, float MaxForceScale)
{
	if (!bWorldCreated)
	{
		return false;
	}
	EndGrab(); // safety: never stack two grabs

	// Port of box3d samples Sample::MouseDown (grab branch): ray -> kinematic mouse body + motor joint.
	const b3Pos Origin = B3Convert::ToB3Pos(RayStart);
	MouseRayTranslation = B3Convert::ToB3(RayDirection.GetSafeNormal() * MaxDistanceCm);

	b3QueryFilter Filter = b3DefaultQueryFilter();
	const b3RayResult Result = b3World_CastRayClosest(WorldId, Origin, MouseRayTranslation, Filter);

	const b3BodyId HitBody = Result.hit ? b3Shape_GetBody(Result.shapeId) : b3_nullBodyId;
	if (!Result.hit || b3Body_GetType(HitBody) != b3_dynamicBody)
	{
		return false;
	}

	b3BodyDef BodyDef = b3DefaultBodyDef();
	BodyDef.type = b3_kinematicBody;
	BodyDef.position = Result.point;
	BodyDef.enableSleep = false;
	MouseBodyId = b3CreateBody(WorldId, &BodyDef);

	b3MotorJointDef JointDef = b3DefaultMotorJointDef();
	JointDef.base.bodyIdA = MouseBodyId;
	JointDef.base.bodyIdB = HitBody;
	JointDef.base.localFrameB.p = b3Body_GetLocalPoint(HitBody, Result.point);
	JointDef.linearHertz = Hertz;
	JointDef.linearDampingRatio = DampingRatio;

	const b3MassData MassData = b3Body_GetMassData(HitBody);
	const float G = b3Length(b3World_GetGravity(WorldId));
	const float Mg = MassData.mass * G;
	JointDef.maxSpringForce = MaxForceScale * Mg; // samples: m_mouseForceScale = 100
	if (MassData.mass > 0.0f)
	{
		// Acts like angular friction (samples).
		const float Trace = MassData.inertia.cx.x + MassData.inertia.cy.y + MassData.inertia.cz.z;
		const float Lever = FMath::Sqrt(Trace / (3.0f * MassData.mass));
		JointDef.maxVelocityTorque = 0.5f * Lever * Mg;
	}

	MouseJointId = b3CreateMotorJoint(WorldId, &JointDef);
	b3Body_SetAwake(HitBody, true);
	MouseFraction = Result.fraction;
	bGrabbing = true;
	return true;
}

void UBox3DWorldSubsystem::UpdateGrab(FVector RayStart, FVector RayDirection)
{
	if (!bGrabbing || !bWorldCreated)
	{
		return;
	}
	if (!b3Joint_IsValid(MouseJointId) || !b3Body_IsValid(MouseBodyId))
	{
		EndGrab();
		return;
	}

	// Keep the grab point at the original ray fraction (samples: Sample::MouseMove + StepUpdate).
	// NOTE: B3Convert::ToB3 scales cm->m, so a unit direction must be passed as 100cm to
	// stay unit length in meters (passing the raw unit vector shrinks it to 0.01m and the
	// grab target collapses onto the camera).
	const b3Vec3 Dir = B3Convert::ToB3(RayDirection.GetSafeNormal() * 100.0f);
	const float RayLenM = b3Length(MouseRayTranslation);
	const b3Pos Origin = B3Convert::ToB3Pos(RayStart);
	b3WorldTransform Target;
	Target.p = Origin + (MouseFraction * RayLenM) * Dir;
	Target.q = b3Quat_identity;
	b3Body_SetTargetTransform(MouseBodyId, Target, LastDeltaTime, true);
}

void UBox3DWorldSubsystem::EndGrab()
{
	if (bWorldCreated)
	{
		if (b3Joint_IsValid(MouseJointId))
		{
			b3DestroyJoint(MouseJointId, true);
		}
		if (b3Body_IsValid(MouseBodyId))
		{
			b3DestroyBody(MouseBodyId);
		}
	}
	MouseJointId = b3_nullJointId;
	MouseBodyId = b3_nullBodyId;
	MouseFraction = 0.0f;
	bGrabbing = false;
}
