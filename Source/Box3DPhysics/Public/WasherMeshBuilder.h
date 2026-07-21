// Box3DPhysics - shared Washer drum geometry / visual / material helpers.
//
// Used by both ABox3DSampleActor (box3d hull compound) and AChaosSampleActor
// (Chaos box-plate compound) so the two drums are pixel-identical.
//
// Geometry is built in the drum-body-local UE frame (cm, Z-up): the drum axis
// is +Y (box3d's +Z under the axis swap). 36 wall plates (r 16..18m, 10deg each,
// 10% angular overlap) + 4 radial spokes (r 14..16m, every 90deg), ported from
// box3d shared/benchmarks.c CreateWasher.

#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#endif

namespace WasherMeshBuilder
{
	/** One drum plate: 8 corner points (body-local UE cm) for hull/PMC, plus a fitted
	 *  oriented box (center/rotation/half extents) for engines that prefer boxes (Chaos).
	 *  Point order: 0..3 back cap (inner,outer)x(edge1,edge2), 4..7 front cap. */
	struct FPlate
	{
		FVector Points[8];
		FVector Center = FVector::ZeroVector;
		FQuat Rotation = FQuat::Identity;
		FVector HalfExtents = FVector::ZeroVector; // X radial, Y tangential, Z drum axis
	};

	/** Builds the 40 plates (36 wall + 4 spokes), body-local UE cm. */
	inline void BuildPlates(TArray<FPlate>& Out)
	{
		const float r0 = 14.0f, r1 = 16.0f, r2 = 18.0f;
		// box3d frame (Y-up, meters), converted per-point with (x, y, z)_b3 -> (x, z, y)_ue * 100.
		const FVector nd(0.0f, 0.0f, -10.0f);
		const FVector pd(0.0f, 0.0f, 10.0f);

		const float Angle = PI / 18.0f;
		const FQuat Q(FVector(0.0f, 0.0f, 1.0f), Angle);
		const FQuat Qo(FVector(0.0f, 0.0f, 1.0f), 0.1f * Angle);
		const FQuat QoInv = Qo.Inverse();

		FVector u1(1.0f, 0.0f, 0.0f);
		for (int32 i = 0; i < 36; ++i)
		{
			const FVector u2 = (i == 35) ? FVector(1.0f, 0.0f, 0.0f) : Q * u1;

			auto EmitPlate = [&Out](const FVector(&B3)[8])
			{
				FPlate& P = Out.AddDefaulted_GetRef();
				FVector Centroid = FVector::ZeroVector;
				for (int32 k = 0; k < 8; ++k)
				{
					P.Points[k] = FVector(B3[k].X * 100.0f, B3[k].Z * 100.0f, B3[k].Y * 100.0f);
					Centroid += P.Points[k];
				}
				P.Center = Centroid / 8.0f;

				// Fit an oriented box: X radial, Y tangential, Z along the drum axis.
				const FVector Radial = ((P.Points[1] + P.Points[5]) * 0.5 - (P.Points[0] + P.Points[4]) * 0.5).GetSafeNormal();
				const FVector Depth = (P.Points[4] - P.Points[0]).GetSafeNormal();
				FVector Tangential = FVector::CrossProduct(Depth, Radial).GetSafeNormal();
				FMatrix Axes;
				Axes.SetAxes(&Radial, &Tangential, &Depth);
				P.Rotation = FQuat(Axes);
				P.HalfExtents = FVector(
					(P.Points[1] - P.Points[0]).Size() * 0.5,
					(P.Points[2] - P.Points[0]).Size() * 0.5,
					(P.Points[4] - P.Points[0]).Size() * 0.5);
			};

			{	// wall plate, radius r1..r2 with 10% angular overlap on both edges
				const FVector a1 = QoInv * u1;
				const FVector a2 = Qo * u2;
				const FVector B3[8] = {
					nd + r1 * a1, nd + r2 * a1, nd + r1 * a2, nd + r2 * a2,
					pd + r1 * a1, pd + r2 * a1, pd + r1 * a2, pd + r2 * a2 };
				EmitPlate(B3);
			}

			if (i % 9 == 0)
			{	// radial spoke, radius r0..r1 along the u1 edge
				const FVector B3[8] = {
					nd + r0 * u1, nd + r1 * u1, nd + r0 * u2, nd + r1 * u2,
					pd + r0 * u1, pd + r1 * u1, pd + r0 * u2, pd + r1 * u2 };
				EmitPlate(B3);
			}

			u1 = u2;
		}
	}

	/** Runtime-built single-color lit material (same pattern as MakeStateColorMaterial,
	 *  but a constant BaseColor - no per-instance custom data). Editor-only; returns
	 *  nullptr in packaged builds so the component keeps its default material. */
	inline UMaterialInterface* MakeSolidColorMaterial(UObject* Outer, FLinearColor Color,
		float Roughness = 0.35f, float Metallic = 0.0f)
	{
#if WITH_EDITOR
		UMaterial* Mat = NewObject<UMaterial>(Outer, TEXT("B3WasherDrumMaterial"), RF_Transient);

		auto* ColorNode = NewObject<UMaterialExpressionConstant3Vector>(Mat);
		ColorNode->Constant = Color;
		Mat->GetExpressionCollection().AddExpression(ColorNode);

		auto* RoughNode = NewObject<UMaterialExpressionConstant>(Mat);
		RoughNode->R = Roughness;
		Mat->GetExpressionCollection().AddExpression(RoughNode);

		auto* MetalNode = NewObject<UMaterialExpressionConstant>(Mat);
		MetalNode->R = Metallic;
		Mat->GetExpressionCollection().AddExpression(MetalNode);

		FExpressionInput* BaseColor = Mat->GetExpressionInputForProperty(MP_BaseColor);
		BaseColor->Expression = ColorNode;
		FExpressionInput* RoughInput = Mat->GetExpressionInputForProperty(MP_Roughness);
		RoughInput->Expression = RoughNode;
		FExpressionInput* MetalInput = Mat->GetExpressionInputForProperty(MP_Metallic);
		MetalInput->Expression = MetalNode;

		Mat->PostEditChange();
		return Mat;
#else
		return nullptr;
#endif
	}

	/** Fills one PMC section with all plates. Each quad is emitted twice with opposite
	 *  windings and opposite normals: UE front-face culling only keeps one winding, and
	 *  the drum must be visible from both inside and outside (fixes the previous
	 *  inside-only rendering caused by a single, inverted winding). */
	inline void BuildDrumMeshSection(UProceduralMeshComponent* Mesh, const TArray<FPlate>& Plates)
	{
		static const int32 Quads[6][4] = {
			{ 0, 1, 3, 2 }, // back cap
			{ 4, 6, 7, 5 }, // front cap
			{ 0, 2, 6, 4 }, // inner wall
			{ 1, 5, 7, 3 }, // outer wall
			{ 0, 4, 5, 1 }, // edge-1 side
			{ 2, 3, 7, 6 }, // edge-2 side
		};

		TArray<FVector> Verts;
		TArray<int32> Tris;
		TArray<FVector> Normals;
		TArray<FVector2D> UV0;

		for (const FPlate& Plate : Plates)
		{
			const FVector* H = Plate.Points;
			for (const int32(&Quad)[4] : Quads)
			{
				const FVector& A = H[Quad[0]];
				const FVector& B = H[Quad[1]];
				const FVector& C = H[Quad[2]];
				const FVector& D = H[Quad[3]];
				FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
				const FVector FaceCenter = (A + B + C + D) * 0.25;
				if (FVector::DotProduct(N, FaceCenter - Plate.Center) < 0.0)
				{
					N = -N;
				}
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FVector SideN = Side == 0 ? N : -N;
					const int32 Base = Verts.Num();
					Verts.Append({ A, B, C, D });
					Normals.Append({ SideN, SideN, SideN, SideN });
					UV0.Append({ FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1) });
					if (Side == 0)
					{
						Tris.Append({ Base + 0, Base + 1, Base + 2, Base + 0, Base + 2, Base + 3 });
					}
					else
					{
						Tris.Append({ Base + 0, Base + 2, Base + 1, Base + 0, Base + 3, Base + 2 });
					}
				}
			}
		}

		Mesh->CreateMeshSection(0, Verts, Tris, Normals, UV0, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	}

	/** Creates + attaches a drum PMC (no collision, movable, optional material). */
	inline UProceduralMeshComponent* CreateDrumMesh(AActor* Owner, USceneComponent* AttachParent,
		const TArray<FPlate>& Plates, UMaterialInterface* Material)
	{
		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Owner);
		Mesh->SetupAttachment(AttachParent);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->RegisterComponent();
		BuildDrumMeshSection(Mesh, Plates);
		if (Material)
		{
			Mesh->SetMaterial(0, Material);
		}
		return Mesh;
	}
}
