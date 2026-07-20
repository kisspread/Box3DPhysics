// Box3DPhysics - coordinate conversion between Unreal and Box3D.
//
// Unreal:  left-handed, Z-up, centimeters.
// Box3D:   right-handed, Y-up (by convention here), meters.
//
// Axis mapping (Box3D -> Unreal):
//   Box3D +X -> Unreal +X
//   Box3D +Z -> Unreal +Y
//   Box3D +Y -> Unreal +Z
// Length: cm / 100 = m.
//
// The axis swap matrix M = [[1,0,0],[0,0,1],[0,1,0]] is a reflection (det -1);
// conjugating rotations by it (R_ue = M * R_b * M^T) converts handedness and
// stays a proper rotation, which is exactly what we need between LH and RH.

#pragma once

#include "CoreMinimal.h"
#include "box3d/box3d.h"

namespace B3Convert
{
	constexpr float CmToM = 0.01f;
	constexpr float MToCm = 100.0f;

	FORCEINLINE b3Vec3 ToB3(const FVector& V)
	{
		return b3Vec3{ float(V.X * CmToM), float(V.Z * CmToM), float(V.Y * CmToM) };
	}

	FORCEINLINE b3Pos ToB3Pos(const FVector& V)
	{
		b3Pos P;
		P.x = V.X * CmToM;
		P.y = V.Z * CmToM;
		P.z = V.Y * CmToM;
		return P;
	}

	FORCEINLINE FVector ToUE(const b3Pos& P)
	{
		return FVector(P.x * MToCm, P.z * MToCm, P.y * MToCm);
	}

	// Remap matrix rows/columns of a 3x3: R_out = M * R_in * M^T where
	// M swaps Y<->Z. Concretely: out(x, y', z') from in(x, z', y').
	FORCEINLINE FMatrix RemapMatrix(const FMatrix& In)
	{
		// In: rows/cols indexed [ue x][ue y][ue z]
		// Out (box): x_b = x_ue, y_b = z_ue, z_b = y_ue
		FMatrix Out;
		Out.M[0][0] = In.M[0][0]; Out.M[0][1] = In.M[0][2]; Out.M[0][2] = In.M[0][1]; Out.M[0][3] = 0.0f;
		Out.M[1][0] = In.M[2][0]; Out.M[1][1] = In.M[2][2]; Out.M[1][2] = In.M[2][1]; Out.M[1][3] = 0.0f;
		Out.M[2][0] = In.M[1][0]; Out.M[2][1] = In.M[1][2]; Out.M[2][2] = In.M[1][1]; Out.M[2][3] = 0.0f;
		Out.M[3][0] = 0.0f;       Out.M[3][1] = 0.0f;       Out.M[3][2] = 0.0f;       Out.M[3][3] = 1.0f;
		return Out;
	}

	FORCEINLINE b3Quat ToB3(const FQuat& Q)
	{
		const FMatrix Rb = RemapMatrix(Q.ToMatrix());
		const FQuat QB(Rb);
		b3Quat Out;
		Out.v.x = float(QB.X);
		Out.v.y = float(QB.Y);
		Out.v.z = float(QB.Z);
		Out.s = float(QB.W);
		return Out;
	}

	FORCEINLINE FQuat ToUE(const b3Quat& Q)
	{
		const FQuat QB(Q.v.x, Q.v.y, Q.v.z, Q.s);
		const FMatrix Rue = RemapMatrix(QB.ToMatrix());
		return FQuat(Rue);
	}

	FORCEINLINE FTransform ToUETransform(const b3WorldTransform& T, const FVector& Scale)
	{
		return FTransform(ToUE(T.q), ToUE(T.p), Scale);
	}
}
