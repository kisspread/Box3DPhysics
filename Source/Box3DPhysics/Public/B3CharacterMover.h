// Box3DPhysics - character mover ported from box3d samples (sample.cpp CharacterMover).
// Kinematic capsule mover using b3World_CollideMover + b3SolvePlanes + b3World_CastMover.
// All simulation math happens in box3d space (meters, Y-up); UE conversion at the boundary.

#pragma once

#include "CoreMinimal.h"
#include "box3d/box3d.h"

struct BOX3DPHYSICS_API FB3CharacterMover
{
	static constexpr int32 PlaneCapacity = 8;
	static constexpr float JumpSpeed = 5.0f;   // m/s
	static constexpr float MaxSpeed = 6.0f;    // m/s
	static constexpr float MinSpeed = 0.01f;
	static constexpr float StopSpeed = 1.0f;
	static constexpr float Accelerate = 30.0f; // 1/s
	static constexpr float Friction = 4.0f;    // 1/s
	static constexpr float Gravity = 15.0f;    // m/s^2

	/** Initialize at a UE position (cm). WorldId must be valid. */
	void Initialize(b3WorldId InWorldId, const FVector& StartLocation);

	/**
	 * One move step. Forward/Right are UE unit vectors (Z is zeroed internally).
	 * Throttle: X = forward/back [-1,1], Y = right/left [-1,1].
	 */
	void SolveMove(float TimeStep, const FVector& Forward, const FVector& Right, const FVector2D& Throttle, bool bClipVelocity = true);

private:
	void SolveMoveFixed(float TimeStep, const FVector& Forward, const FVector& Right, const FVector2D& Throttle, bool bClipVelocity);
	float Accumulator = 0.0f;

public:

	/** Jump if on ground. */
	void Jump();

	void SetSprint(bool bInSprint) { bSprint = bInSprint; }
	bool IsOnGround() const { return bOnGround; }

	/** Current capsule-center position in UE cm. */
	FVector GetLocationUE() const;
	/** Current velocity in UE cm/s. */
	FVector GetVelocityUE() const;

	// --- box3d-space state ---
	b3WorldId WorldId = {};
	b3WorldTransform Transform = {};
	b3Vec3 Velocity = {};
	b3Capsule Capsule = {};
	b3CollisionPlane Planes[PlaneCapacity] = {};
	b3Pos PlanePoints[PlaneCapacity] = {};
	b3ShapeId PlaneShapes[PlaneCapacity] = {};
	int32 PlaneCount = 0;
	float PogoVelocity = 0.0f;
	bool bOnGround = false;
	bool bSprint = false;
};
