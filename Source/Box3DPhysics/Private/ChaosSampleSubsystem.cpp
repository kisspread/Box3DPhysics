#include "ChaosSampleSubsystem.h"

#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Components/InstancedStaticMeshComponent.h"

// Chaos / physics interface (all verified against engine 5.6 sources)
#include "PhysicsInterfaceTypesCore.h"            // FActorCreationParams, FBodyCollisionData
#include "Chaos/ChaosEngineInterface.h"           // FChaosEngineInterface (FPhysicsInterface)
#include "Chaos/ChaosScene.h"                     // FChaosScene
#include "Physics/Experimental/PhysScene_Chaos.h" // FPhysScene_Chaos : FChaosScene
#include "Physics/Experimental/PhysInterface_Chaos.h" // FPhysInterface_Chaos / FPhysicsCommand
#include "Physics/Experimental/ChaosInterfaceUtils.h" // ChaosInterface::CreateGeometry
#include "Physics/PhysicsFiltering.h"             // CreateShapeFilterData
#include "Physics/PhysicsInterfaceTypes.h"        // FGeometryAddParams
#include "PhysicsEngine/AggregateGeom.h"          // FKAggregateGeom
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"  // FRigidBodyHandle_External
#include "Chaos/MassProperties.h"                 // CalculateMassPropertiesFromShapeCollection
#include "Chaos/Convex.h"                        // Chaos::FConvex runtime convex builder
#include "Chaos/ImplicitObjectUnion.h"
#include "PhysicalMaterials/PhysicalMaterial.h"   // UPhysicalMaterial (PhysicsCore)
#include "Engine/DirectionalLight.h"
#include "EngineUtils.h"                            // TActorIterator
#include "Components/DirectionalLightComponent.h"
#include "Chaos/RigidParticles.h"                   // Chaos::ESleepType
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionIf.h"
#include "Materials/MaterialExpressionPerInstanceCustomData.h"
#endif

namespace
{
	UStaticMesh* LoadBasicMesh(const TCHAR* Path)
	{
		return LoadObject<UStaticMesh>(nullptr, Path);
	}

#if WITH_EDITOR
	// Copied from Box3DWorldSubsystem.cpp (MakeStateColorMaterial): keep the two sides
	// visually identical. PerInstanceCustomData[0] -> BaseColor; >=0 speed blue->red, <0 asleep gray.
	UMaterial* MakeStateColorMaterial(UObject* Outer)
	{
		UMaterial* Mat = NewObject<UMaterial>(Outer, TEXT("ChaosStateColorMaterial"), RF_Transient);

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

	UInstancedStaticMeshComponent* MakeBucket(UWorld* World, UStaticMesh* Mesh, FName Name, UMaterialInterface* StateMaterial)
	{
		UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(World, Name);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetCastShadow(false);
		Comp->bCastDynamicShadow = false;
		if (StateMaterial)
		{
			Comp->SetMaterial(0, StateMaterial);
			Comp->NumCustomDataFloats = 1;
		}
		// These components have no owning Actor; register directly against the World.
		Comp->RegisterComponentWithWorld(World);
		return Comp;
	}

	// Ported from SH PhysicsInitProcessor.cpp (CollisionFilterDataDummy):
	// BuildBodyFilterData without a live UBodyInstance.
	FBodyCollisionFilterData MakeFilterData()
	{
		FBodyCollisionFilterData OutFilterData;
		FCollisionFilterData QueryFilterData;
		FCollisionFilterData SimpleQueryData;
		CreateShapeFilterData(
			ECC_PhysicsBody,
			FMaskFilter(0),
			0,
			FCollisionResponseContainer(ECR_Block),
			0, 0,
			QueryFilterData, SimpleQueryData,
			false, // no CCD at the filter level
			true,  // contact notifies
			false, // not static
			false  // don't modify contacts
		);
		FCollisionFilterData ComplexQueryData = SimpleQueryData;
		OutFilterData.SimFilter = SimpleQueryData;
		SimpleQueryData.Word3 |= EPDF_SimpleCollision;
		ComplexQueryData.Word3 |= EPDF_ComplexCollision;
		OutFilterData.QuerySimpleFilter = SimpleQueryData;
		OutFilterData.QueryComplexFilter = ComplexQueryData;
		return OutFilterData;
	}
}

void UChaosSampleSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.IsGameWorld())
	{
		return;
	}
	CreateBuckets(&InWorld);
	CreateGround();
	FlushPendingAdds();
	bReady = true;
}

void UChaosSampleSubsystem::Deinitialize()
{
	FChaosScene* Scene = GetWorld() ? static_cast<FPhysScene_Chaos*>(GetWorld()->GetPhysicsScene()) : nullptr;
	for (FChaosRecord& Rec : Records)
	{
		if (Rec.Handle)
		{
			FChaosEngineInterface::ReleaseActor(Rec.Handle, Scene);
		}
	}
	for (FPhysicsMaterialHandle& MatHandle : MaterialHandles)
	{
		FChaosEngineInterface::ReleaseMaterial(MatHandle);
	}
	MaterialHandles.Reset();
	Records.Reset();
	PendingAdds.Reset();
	bReady = false;
	Super::Deinitialize();
}

TStatId UChaosSampleSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UChaosSampleSubsystem, STATGROUP_Tickables);
}

bool UChaosSampleSubsystem::IsTickable() const
{
	return bReady;
}

void UChaosSampleSubsystem::CreateBuckets(UWorld* InWorld)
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
	Buckets[0] = MakeBucket(InWorld, LoadBasicMesh(TEXT("/Engine/BasicShapes/Cube.Cube")), TEXT("ChaosBucket_Box"), StateMaterial);
	Buckets[1] = MakeBucket(InWorld, LoadBasicMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere")), TEXT("ChaosBucket_Sphere"), StateMaterial);
	Buckets[2] = MakeBucket(InWorld, LoadBasicMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")), TEXT("ChaosBucket_Cylinder"), StateMaterial);
	GroundBucket = MakeBucket(InWorld, LoadBasicMesh(TEXT("/Engine/BasicShapes/Cube.Cube")), TEXT("ChaosBucket_Ground"), nullptr);
}

void UChaosSampleSubsystem::SetStateColoringEnabled(bool bEnabled)
{
	bEnableStateColoring = bEnabled;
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
		Bucket->MarkRenderStateDirty();
	}
#endif
}

void UChaosSampleSubsystem::SetCastShadowEnabled(bool bEnabled)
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

// Copied from Box3DWorldSubsystem::EnsureMovableDirectionalLight (keep behavior identical).
void UChaosSampleSubsystem::EnsureMovableDirectionalLight()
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
			UE_LOG(LogTemp, Warning, TEXT("[ChaosSample] DirectionalLight '%s' was Stationary/Static; forced to Movable so instances cast shadows."),
				*It->GetName());
		}
	}
}

void UChaosSampleSubsystem::CreateGround()
{
	// Static ground: large thin box, top surface at UE Z=0 (same as the box3d ground).
	FKAggregateGeom Agg;
	Agg.BoxElems.Add(FKBoxElem(10000.0f, 10000.0f, 100.0f)); // full sizes, cm

	FChaosSpawnOptions Opt;
	Opt.bStatic = true;
	SpawnBody(INDEX_NONE, Agg, FTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, -50.0)), 1.0f, Opt, FTransform::Identity);

	if (GroundBucket)
	{
		GroundBucket->AddInstance(FTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, -50.0), FVector(100.0f, 100.0f, 1.0f)), true);
	}
}

int32 UChaosSampleSubsystem::SpawnBody(int32 BucketIndex, const FKAggregateGeom& AggGeom, const FTransform& WorldTM,
	float Density, const FChaosSpawnOptions& Options, const FTransform& VisualOffset)
{
	FChaosScene* Scene = GetWorld() ? static_cast<FPhysScene_Chaos*>(GetWorld()->GetPhysicsScene()) : nullptr;
	if (!Scene)
	{
		return INDEX_NONE;
	}

	// Ported from SH PhysicsInitProcessor.cpp (InitAndAddNewChaosBody).
	FActorCreationParams ActorParams;
	ActorParams.Scene = Scene;
	ActorParams.InitialTM = WorldTM;
	ActorParams.bStatic = Options.bStatic;
	ActorParams.bQueryOnly = false;
	ActorParams.bSimulatePhysics = !Options.bStatic;
	ActorParams.bEnableGravity = !Options.bStatic && !Options.bDisableGravity;

	FPhysicsActorHandle Handle;
	FPhysicsInterface::CreateActor(ActorParams, Handle);
	if (!Handle)
	{
		return INDEX_NONE;
	}

	FPhysicsInterface::SetCcdEnabled_AssumesLocked(Handle, Options.bBullet);
	FPhysicsInterface::SetSmoothEdgeCollisionsEnabled_AssumesLocked(Handle, false);
	FPhysicsInterface::SetInertiaConditioningEnabled_AssumesLocked(Handle, true);
	FPhysicsInterface::SetIsKinematic_AssumesLocked(Handle, Options.bStatic || Options.bKinematic);
	FPhysicsInterface::SetMaxLinearVelocity_AssumesLocked(Handle, 150000.0f);
	FPhysicsInterface::SetMaxAngularVelocity_AssumesLocked(Handle, 100.0f);
	FPhysicsInterface::SetLinearDamping_AssumesLocked(Handle, Options.LinearDamping);
	FPhysicsInterface::SetAngularDamping_AssumesLocked(Handle, Options.AngularDamping);
	if (Options.SleepThresholdMultiplier > 0.0f)
	{
		FPhysicsInterface::SetSleepThresholdMultiplier_AssumesLocked(Handle, Options.SleepThresholdMultiplier);
	}
	if (Options.SleepEnergyThreshold >= 0.0f)
	{
		FPhysicsInterface::SetSleepEnergyThreshold_AssumesLocked(Handle, Options.SleepEnergyThreshold);
	}
	if (Options.bNeverSleep)
	{
		Handle->GetGameThreadAPI().SetSleepType(Chaos::ESleepType::NeverSleep);
	}

	// Friction/restitution via a transient physical material (box3d default: 0.6 / 0).
	// NOTE (verified in 5.6 ChaosInterfaceUtils.cpp): CreateGeometry IGNORES
	// FGeometryAddParams::SimpleMaterial, and FChaosEngineInterface::CreateMaterial only
	// allocates an EMPTY Chaos material. The working path is CreateMaterial + UpdateMaterial
	// (copies the properties) + SetMaterial on each shape.
	UPhysicalMaterial* PhysMat = NewObject<UPhysicalMaterial>(this);
	PhysMat->Friction = Options.Friction;
	PhysMat->StaticFriction = Options.Friction;
	PhysMat->Restitution = Options.Restitution;
	RuntimeMaterials.Add(PhysMat);

	FPhysicsMaterialHandle MatHandle = FChaosEngineInterface::CreateMaterial(PhysMat);
	FChaosEngineInterface::UpdateMaterial(MatHandle, PhysMat);
	MaterialHandles.Add(MatHandle);

	FGeometryAddParams CreateGeometryParams;
	CreateGeometryParams.Geometry = const_cast<FKAggregateGeom*>(&AggGeom);
	CreateGeometryParams.CollisionData.CollisionFilterData = MakeFilterData();
	CreateGeometryParams.CollisionData.CollisionFlags.bEnableQueryCollision = true;
	CreateGeometryParams.CollisionData.CollisionFlags.bEnableSimCollisionSimple = true;
	CreateGeometryParams.CollisionTraceType = ECollisionTraceFlag::CTF_UseDefault;
	CreateGeometryParams.Scale = FVector::One();
	CreateGeometryParams.LocalTransform = FTransform::Identity;
	CreateGeometryParams.WorldTransform = WorldTM;
	CreateGeometryParams.bDoubleSided = false;

	TArray<Chaos::FImplicitObjectPtr> Geoms;
	Chaos::FShapesArray Shapes;
	// CreateGeometry reads p.Chaos.Collision.MarginFraction per call (ChaosInterfaceUtils.cpp
	// in 5.6); temporarily override it so a per-spawn margin does not leak into other actors.
	IConsoleVariable* MarginCVar = nullptr;
	float PrevMarginFraction = -1.0f;
	if (Options.CollisionMarginFraction >= 0.0f)
	{
		MarginCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("p.Chaos.Collision.MarginFraction"));
		if (MarginCVar)
		{
			PrevMarginFraction = MarginCVar->GetFloat();
			MarginCVar->Set(Options.CollisionMarginFraction, ECVF_SetByCode);
		}
	}
	ChaosInterface::CreateGeometry(CreateGeometryParams, Geoms, Shapes);
	if (MarginCVar)
	{
		MarginCVar->Set(PrevMarginFraction, ECVF_SetByCode);
	}

	Chaos::FRigidBodyHandle_External& Body_External = Handle->GetGameThreadAPI();
	if (Geoms.Num() > 0)
	{
		if (Body_External.GetGeometry())
		{
			Body_External.MergeGeometry(MoveTemp(Geoms));
		}
		else
		{
			Chaos::FImplicitObjectUnion ChaosUnionPtr = Chaos::FImplicitObjectUnion(MoveTemp(Geoms));
			Body_External.SetGeometry(ChaosUnionPtr.CopyGeometry());
		}
	}
	for (auto& Shape : Shapes)
	{
		Chaos::FRigidTransform3 WorldTransform(Body_External.X(), Body_External.R());
		Shape->UpdateShapeBounds(WorldTransform);
		Shape->SetMaterial(MatHandle); // friction/restitution actually live here
	}
	Body_External.MergeShapesArray(MoveTemp(Shapes));

	// Mass properties from the shapes. IMPORTANT: CalculateMassPropertiesFromShapeCollection
	// takes density in kg per CUBIC CENTIMETER (water = 0.001). Callers pass kg/m^3
	// (box3d convention, water = 1000), so convert. Full mass props (M/InvM/I/InvI) must be
	// set explicitly via SetMassProps or the body keeps the default 1kg mass.
	Chaos::FMassProperties MassProps;
	const Chaos::FShapesArray& BodyShapes = Body_External.ShapesArray();
	const float DensityKgPerCm = Density / 1000000.0f;
	Chaos::CalculateMassPropertiesFromShapeCollection(MassProps, BodyShapes.Num(), DensityKgPerCm, TArray<bool>(),
		[&](int32 i) { return BodyShapes[i].Get(); });

	Body_External.SetCenterOfMass(MassProps.CenterOfMass);
	Body_External.SetRotationOfMass(MassProps.RotationOfMass);
	Body_External.SetM(MassProps.Mass);
	Body_External.SetInvM(MassProps.Mass > 0.0f ? 1.0f / MassProps.Mass : 0.0f);
	const Chaos::FVec3 InertiaDiag((float)MassProps.InertiaTensor.M[0][0], (float)MassProps.InertiaTensor.M[1][1], (float)MassProps.InertiaTensor.M[2][2]);
	Body_External.SetI(InertiaDiag);
	auto SafeInv = [](float V) { return V > SMALL_NUMBER ? 1.0f / V : 0.0f; };
	Body_External.SetInvI(Chaos::FVec3(SafeInv((float)InertiaDiag.X), SafeInv((float)InertiaDiag.Y), SafeInv((float)InertiaDiag.Z)));

	if (!Options.bStatic && !Options.InitialVelocity.IsNearlyZero())
	{
		Body_External.SetV(Options.InitialVelocity);
	}
	// Set angular velocity AFTER mass props (matches the box3d sample ordering: the local
	// center of mass must be fixed first). rad/s, world frame - Chaos is UE-native, no conversion.
	if (!Options.bStatic && !Options.InitialAngularVelocity.IsNearlyZero())
	{
		Body_External.SetW(Chaos::FVec3(Options.InitialAngularVelocity.X,
			Options.InitialAngularVelocity.Y, Options.InitialAngularVelocity.Z));
	}

	// Gyroscopic torque (w x I*w) is OPT-IN per body in 5.6: without it the integrator
	// cannot produce the Dzhanibekov flip no matter how accurate the inertia tensor is.
	if (Options.bGyroscopicTorque)
	{
		Body_External.SetGyroscopicTorqueEnabled(true);
		// Display-level diagnostics for the gyro verification path (one line per scene).
		UE_LOG(LogTemp, Display, TEXT("[ChaosSample] gyro mass=%.2fkg com=(%.3f,%.3f,%.3f)cm I=(%.2f,%.2f,%.2f)kg*cm^2 gyroscopic=on"),
			(float)MassProps.Mass,
			(float)MassProps.CenterOfMass.X, (float)MassProps.CenterOfMass.Y, (float)MassProps.CenterOfMass.Z,
			(float)InertiaDiag.X, (float)InertiaDiag.Y, (float)InertiaDiag.Z);
	}

	const int32 NewIndex = Records.AddDefaulted();
	FChaosRecord& Rec = Records[NewIndex];
	Rec.Handle = Handle;
	Rec.BucketIndex = BucketIndex;
	Rec.bDynamic = !Options.bStatic;
	Rec.VisualOffset = VisualOffset;
	if (BucketIndex != INDEX_NONE && Buckets.IsValidIndex(BucketIndex) && Buckets[BucketIndex])
	{
		Rec.InstanceIndex = Buckets[BucketIndex]->AddInstance(VisualOffset * WorldTM, true);
	}

	PendingAdds.Add(Handle);

	// Self-check: confirm the material properties actually reached the Chaos shape.
	const float AppliedFriction = MatHandle.Get() ? MatHandle.Get()->Friction : -1.0f;
	UE_LOG(LogTemp, Verbose, TEXT("[ChaosSample] body=%d mass=%.2fkg friction=%.2f restitution=%.2f com=(%.3f,%.3f,%.3f) I=(%.1f,%.1f,%.1f)"),
		NewIndex, (float)MassProps.Mass, AppliedFriction, Options.Restitution,
		(float)MassProps.CenterOfMass.X, (float)MassProps.CenterOfMass.Y, (float)MassProps.CenterOfMass.Z,
		(float)InertiaDiag.X, (float)InertiaDiag.Y, (float)InertiaDiag.Z);
	return NewIndex;
}

int32 UChaosSampleSubsystem::SpawnBoxEx(FVector Location, FRotator Rotation, FVector HalfExtents, float Density, const FChaosSpawnOptions& Options)
{
	FKAggregateGeom Agg;
	Agg.BoxElems.Add(FKBoxElem(HalfExtents.X * 2.0f, HalfExtents.Y * 2.0f, HalfExtents.Z * 2.0f));
	// Engine cube mesh is 100cm; visual offset carries only the mesh scale (inner-first multiply).
	const FTransform VisualOffset(FQuat::Identity, FVector::ZeroVector, HalfExtents * 2.0f / 100.0f);
	return SpawnBody(0, Agg, FTransform(Rotation, Location), Density, Options, VisualOffset);
}

int32 UChaosSampleSubsystem::SpawnSphereEx(FVector Location, FRotator Rotation, float Radius, float Density, const FChaosSpawnOptions& Options)
{
	FKAggregateGeom Agg;
	Agg.SphereElems.Add(FKSphereElem(Radius));
	const FTransform VisualOffset(FQuat::Identity, FVector::ZeroVector, FVector(Radius * 2.0f / 100.0f));
	return SpawnBody(1, Agg, FTransform(Rotation, Location), Density, Options, VisualOffset);
}

int32 UChaosSampleSubsystem::SpawnCompoundBoxEx(FVector Location, FQuat Rotation,
	const TArray<FTransform>& LocalPlates, const TArray<FVector>& LocalHalfExtents,
	float Density, const FChaosSpawnOptions& Options)
{
	if (LocalPlates.Num() != LocalHalfExtents.Num() || LocalPlates.Num() == 0)
	{
		return INDEX_NONE;
	}
	FKAggregateGeom Agg;
	for (int32 i = 0; i < LocalPlates.Num(); ++i)
	{
		FKBoxElem& Elem = Agg.BoxElems.AddDefaulted_GetRef();
		const FVector& H = LocalHalfExtents[i];
		Elem.X = H.X * 2.0f; // FKBoxElem extents are FULL sizes
		Elem.Y = H.Y * 2.0f;
		Elem.Z = H.Z * 2.0f;
		Elem.Center = LocalPlates[i].GetLocation();
		Elem.Rotation = LocalPlates[i].GetRotation().Rotator();
	}
	// No visual instance (INDEX_NONE bucket): the caller renders the compound itself.
	return SpawnBody(INDEX_NONE, Agg, FTransform(Rotation, Location), Density, Options, FTransform::Identity);
}

void UChaosSampleSubsystem::SetKinematicTargetTransform(int32 RecordId, const FTransform& Target)
{
	if (!Records.IsValidIndex(RecordId) || !Records[RecordId].Handle)
	{
		return;
	}
	Records[RecordId].Handle->GetGameThreadAPI().SetKinematicTarget(
		Chaos::FRigidTransform3(Target.GetLocation(), Target.GetRotation()));
}

FTransform UChaosSampleSubsystem::GetBodyTransform(int32 RecordId) const
{
	if (!Records.IsValidIndex(RecordId) || !Records[RecordId].Handle)
	{
		return FTransform::Identity;
	}
	const Chaos::FRigidBodyHandle_External& Body = Records[RecordId].Handle->GetGameThreadAPI();
	return FTransform(Body.R(), Body.X());
}

int32 UChaosSampleSubsystem::SpawnCompoundMixedEx(FVector Location, FQuat Rotation,
	const TArray<TArray<FVector>>& ConvexPointSets, const TArray<FTransform>& LocalBoxes,
	const TArray<FVector>& LocalBoxHalfExtents, const TArray<TTuple<int32, FTransform>>& Visuals,
	float Density, const FChaosSpawnOptions& Options)
{
	FKAggregateGeom Agg;
	for (const TArray<FVector>& Points : ConvexPointSets)
	{
		FKConvexElem& Elem = Agg.ConvexElems.AddDefaulted_GetRef();
		Elem.VertexData = Points;
		Elem.UpdateElemBox();
		// CreateGeometry reads GetChaosConvexMesh() and SILENTLY SKIPS the elem when it is
		// null (ChaosInterfaceUtils.cpp in 5.6) - raw VertexData alone is NOT enough; the
		// Chaos convex is normally built by UBodySetup cooking, which we bypass. Build it
		// directly from the same points (margin 0: CreateGeometry puts the margin on the
		// Instanced wrapper, not the inner convex). Verified symptom before this fix: only
		// the FKBoxElem counted, mass was 40kg instead of 82.41kg.
		TArray<Chaos::FVec3f> ChaosPoints;
		ChaosPoints.SetNumUninitialized(Points.Num());
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			ChaosPoints[i] = Chaos::FVec3f((float)Points[i].X, (float)Points[i].Y, (float)Points[i].Z);
		}
		Elem.SetConvexMeshObject(Chaos::FConvexPtr(new Chaos::FConvex(ChaosPoints, 0.0f)));
	}
	for (int32 i = 0; i < LocalBoxes.Num(); ++i)
	{
		FKBoxElem& Elem = Agg.BoxElems.AddDefaulted_GetRef();
		const FVector& H = LocalBoxHalfExtents[i];
		Elem.X = H.X * 2.0f; // FKBoxElem extents are FULL sizes
		Elem.Y = H.Y * 2.0f;
		Elem.Z = H.Z * 2.0f;
		Elem.Center = LocalBoxes[i].GetLocation();
		Elem.Rotation = LocalBoxes[i].GetRotation().Rotator();
	}

	const FTransform WorldTM(Rotation, Location);
	const int32 RecordId = SpawnBody(INDEX_NONE, Agg, WorldTM, Density, Options, FTransform::Identity);
	if (RecordId == INDEX_NONE)
	{
		return INDEX_NONE;
	}

	FChaosRecord& Rec = Records[RecordId];
	for (const TTuple<int32, FTransform>& Visual : Visuals)
	{
		const int32 BucketIndex = Visual.Get<0>();
		if (!Buckets.IsValidIndex(BucketIndex) || !Buckets[BucketIndex])
		{
			continue;
		}
		const FTransform& Offset = Visual.Get<1>();
		const int32 InstanceIndex = Buckets[BucketIndex]->AddInstance(Offset * WorldTM, true);
		Rec.ExtraVisuals.Add(MakeTuple(BucketIndex, InstanceIndex, Offset));
	}
	return RecordId;
}

FVector UChaosSampleSubsystem::GetAngularVelocityRadPerSec(int32 RecordId) const
{
	if (!Records.IsValidIndex(RecordId) || !Records[RecordId].Handle)
	{
		return FVector::ZeroVector;
	}
	const Chaos::FVec3 W = Records[RecordId].Handle->GetGameThreadAPI().W();
	return FVector(W.X, W.Y, W.Z);
}

FVector UChaosSampleSubsystem::GetAngularMomentum(int32 RecordId) const
{
	if (!Records.IsValidIndex(RecordId) || !Records[RecordId].Handle)
	{
		return FVector::ZeroVector;
	}
	const Chaos::FRigidBodyHandle_External& Body = Records[RecordId].Handle->GetGameThreadAPI();
	// World inertia rotation is R * RotationOfMass (engine convention, see Chaos Utilities).
	const Chaos::FRotation3 RCom = Chaos::FRotation3(Body.R()) * Body.RotationOfMass();
	const Chaos::FVec3 W = Body.W();
	const Chaos::FVec3 Wl = RCom.Inverse() * W;
	const Chaos::FVec3 I = Body.I();
	const Chaos::FVec3 Ll(I.X * Wl.X, I.Y * Wl.Y, I.Z * Wl.Z);
	const Chaos::FVec3 L = RCom * Ll;
	return FVector(L.X, L.Y, L.Z); // kg*cm^2/s
}

FVector UChaosSampleSubsystem::GetWorldCenterOfMass(int32 RecordId) const
{
	if (!Records.IsValidIndex(RecordId) || !Records[RecordId].Handle)
	{
		return FVector::ZeroVector;
	}
	const Chaos::FRigidBodyHandle_External& Body = Records[RecordId].Handle->GetGameThreadAPI();
	return Body.X() + Body.R() * FVector(Body.CenterOfMass());
}

void UChaosSampleSubsystem::FlushPendingAdds()
{
	if (PendingAdds.Num() == 0)
	{
		return;
	}
	FPhysScene* Scene = GetWorld() ? GetWorld()->GetPhysicsScene() : nullptr;
	if (!Scene)
	{
		PendingAdds.Reset();
		return;
	}
	TArray<FPhysicsActorHandle> ToAdd = MoveTemp(PendingAdds);
	PendingAdds.Reset();
	FChaosScene* ChaosScene = static_cast<FPhysScene_Chaos*>(Scene);
	FPhysicsCommand::ExecuteWrite(Scene, [ChaosScene, &ToAdd]()
	{
		ChaosScene->AddActorsToScene_AssumesLocked(ToAdd, false);
	});
}

void UChaosSampleSubsystem::ApplyImpulseAtLocation(int32 RecordId, FVector Impulse, FVector WorldLocation)
{
	if (!Records.IsValidIndex(RecordId) || !Records[RecordId].Handle)
	{
		return;
	}
	FPhysicsInterface::AddImpulseAtLocation_AssumesLocked(Records[RecordId].Handle, Impulse, WorldLocation);
}

void UChaosSampleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	SyncBodies();
}

void UChaosSampleSubsystem::SyncBodies()
{
	// Group moved instances per bucket (same batching as the box3d side).
	TMap<int32, TArray<TPair<int32, FTransform>>> Pending;
	for (int32 Idx = 0; Idx < Records.Num(); ++Idx)
	{
		const FChaosRecord& Rec = Records[Idx];
		if (!Rec.bDynamic || !Rec.Handle || (Rec.InstanceIndex == INDEX_NONE && Rec.ExtraVisuals.Num() == 0))
		{
			continue;
		}
		const Chaos::FRigidBodyHandle_External& Body = Rec.Handle->GetGameThreadAPI();
		const FTransform BodyTM(Body.R(), Body.X(), FVector::OneVector);
		if (Rec.InstanceIndex != INDEX_NONE)
		{
			Pending.FindOrAdd(Rec.BucketIndex).Add({ Rec.InstanceIndex, Rec.VisualOffset * BodyTM });
		}
		for (const TTuple<int32, int32, FTransform>& Extra : Rec.ExtraVisuals)
		{
			Pending.FindOrAdd(Extra.Get<0>()).Add({ Extra.Get<1>(), Extra.Get<2>() * BodyTM });
		}

		// Per-instance state coloring (same values as the box3d side):
		// asleep -> -1 (gray), else normalized speed 0..1 (blue -> red, 6 m/s reference).
		if (bEnableStateColoring)
		{
			float Value = -1.0f;
			if (Body.ObjectState() != Chaos::EObjectStateType::Sleeping)
			{
				constexpr float ReferenceSpeed = 600.0f; // 6 m/s in cm/s
				Value = FMath::Clamp((float)Body.V().Size() / ReferenceSpeed, 0.0f, 1.0f);
			}
			if (FMath::Abs(Value - Rec.LastColorValue) > 0.05f)
			{
				Records[Idx].LastColorValue = Value;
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
			Bucket->BatchUpdateInstancesTransforms(Pair.Value[i].Key, Run, true, false, true);
			i = j;
		}
		Bucket->MarkRenderStateDirty();
	}
}
