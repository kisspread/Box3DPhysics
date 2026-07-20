#include "B3CharacterMover.h"
#include "B3Convert.h"
#include <cfloat>

namespace
{
	bool PlaneResultFcn(b3ShapeId ShapeId, const b3PlaneResult* PlaneResults, int PlaneCount, void* Context)
	{
		FB3CharacterMover* Self = static_cast<FB3CharacterMover*>(Context);
		for (int32 i = 0; i < PlaneCount && Self->PlaneCount < FB3CharacterMover::PlaneCapacity; ++i)
		{
			Self->Planes[Self->PlaneCount].plane = PlaneResults[i].plane;
			Self->Planes[Self->PlaneCount].pushLimit = FLT_MAX;
			Self->Planes[Self->PlaneCount].push = 0.0f;
			Self->Planes[Self->PlaneCount].clipVelocity = true;
			Self->PlanePoints[Self->PlaneCount] = b3OffsetPos(Self->Transform.p, PlaneResults[i].point);
			Self->PlaneShapes[Self->PlaneCount] = ShapeId;
			Self->PlaneCount += 1;
		}
		return true;
	}

	bool MoverFilterCallback(b3ShapeId, void*)
	{
		return true;
	}
}

void FB3CharacterMover::Initialize(b3WorldId InWorldId, const FVector& StartLocation)
{
	WorldId = InWorldId;
	Transform.p = B3Convert::ToB3Pos(StartLocation);
	Transform.q = b3Quat_identity;
	Velocity = b3Vec3{ 0.0f, 0.0f, 0.0f };
	// Same capsule as the box3d sample: 1.6m tall, 0.3m radius, centered.
	Capsule.center1 = b3Vec3{ 0.0f, -0.5f, 0.0f };
	Capsule.center2 = b3Vec3{ 0.0f, 0.5f, 0.0f };
	Capsule.radius = 0.3f;
	PlaneCount = 0;
	PogoVelocity = 0.0f;
	bOnGround = false;
	bSprint = false;
}

void FB3CharacterMover::Jump()
{
	if (bOnGround)
	{
		Velocity.y = JumpSpeed;
		bOnGround = false;
	}
}

FVector FB3CharacterMover::GetLocationUE() const
{
	return B3Convert::ToUE(Transform.p);
}

FVector FB3CharacterMover::GetVelocityUE() const
{
	return B3Convert::ToUE(Velocity);
}

void FB3CharacterMover::SolveMove(float TimeStep, const FVector& ForwardUE, const FVector& RightUE, const FVector2D& Throttle, bool bClipVelocity)
{
	if (!b3World_IsValid(WorldId) || TimeStep <= 0.0f)
	{
		return;
	}

	// Fixed-step accumulator: stepping the mover at render-frame dt destabilizes the
	// pogo spring integration (standing jitter). Always integrate at 60 Hz.
	Accumulator += FMath::Min(TimeStep, 0.25f);
	constexpr float FixedDt = 1.0f / 60.0f;
	int32 Steps = 0;
	while (Accumulator >= FixedDt && Steps < 4)
	{
		SolveMoveFixed(FixedDt, ForwardUE, RightUE, Throttle, bClipVelocity);
		Accumulator -= FixedDt;
		++Steps;
	}
	if (Steps == 4)
	{
		Accumulator = 0.0f;
	}
}

void FB3CharacterMover::SolveMoveFixed(float TimeStep, const FVector& ForwardUE, const FVector& RightUE, const FVector2D& Throttle, bool bClipVelocity)
{
	b3Vec3 forward = B3Convert::ToB3(ForwardUE);
	b3Vec3 right = B3Convert::ToB3(RightUE);
	forward.y = 0.0f;
	right.y = 0.0f;
	forward = b3Normalize(forward);
	right = b3Normalize(right);

	// Friction
	float speed = b3Length(Velocity);
	if (speed < MinSpeed)
	{
		Velocity.x = 0.0f;
		Velocity.z = 0.0f;
	}
	else
	{
		const float control = speed < StopSpeed ? StopSpeed : speed;
		const float drop = control * Friction * TimeStep;
		const float newSpeed = b3MaxFloat(0.0f, speed - drop);
		Velocity = b3MulSV(newSpeed / speed, Velocity);
	}

	const float maxSpeed = bSprint ? 1.5f * MaxSpeed : MaxSpeed;

	b3Vec3 desiredVelocity = maxSpeed * Throttle.X * forward + maxSpeed * Throttle.Y * right;
	float desiredSpeed;
	const b3Vec3 desiredDirection = b3GetLengthAndNormalize(&desiredSpeed, desiredVelocity);
	if (desiredSpeed > maxSpeed)
	{
		desiredVelocity = b3MulSV(maxSpeed / desiredSpeed, desiredVelocity);
		desiredSpeed = maxSpeed;
	}

	if (bOnGround)
	{
		Velocity.y = 0.0f;
	}

	// Accelerate
	const float currentSpeed = b3Dot(Velocity, desiredDirection);
	const float addSpeed = desiredSpeed - currentSpeed;
	if (addSpeed > 0.0f)
	{
		float accelSpeed = Accelerate * maxSpeed * TimeStep;
		if (accelSpeed > addSpeed)
		{
			accelSpeed = addSpeed;
		}
		Velocity += accelSpeed * desiredDirection;
	}

	Velocity.y -= Gravity * TimeStep;

	// Jump grace: while ascending, do NOT run the pogo ground spring and do NOT
	// let the ground-ray re-flag bOnGround (otherwise the "if (bOnGround) Velocity.y = 0"
	// above would eat the jump velocity one step after takeoff).
	const bool bAscending = Velocity.y > 0.05f;

	// Pogo stick ground spring (from the box3d sample)
	const float pogoRestLength = 3.0f * Capsule.radius;
	const float rayLength = pogoRestLength + Capsule.radius;
	const b3Pos rayOrigin = b3TransformWorldPoint(Transform, Capsule.center1);
	const b3Vec3 rayTranslation = b3MulSV(-rayLength, b3Vec3_axisY);

	b3RayResult rayResult = {};
	rayResult.hit = false;
	if (!bAscending)
	{
		b3QueryFilter rayFilter = b3DefaultQueryFilter();
		rayResult = b3World_CastRayClosest(WorldId, rayOrigin, rayTranslation, rayFilter);
	}

	if (!rayResult.hit)
	{
		bOnGround = false;
		PogoVelocity = 0.0f;
	}
	else
	{
		bOnGround = true;
		const float pogoCurrentLength = rayResult.fraction * rayLength;
		const float zeta = 0.7f;
		const float hertz = 4.0f;
		const float omega = 2.0f * B3_PI * hertz;
		const float omegaH = omega * TimeStep;
		PogoVelocity = (PogoVelocity - omega * omegaH * (pogoCurrentLength - pogoRestLength)) /
			(1.0f + 2.0f * zeta * omegaH + omegaH * omegaH);
		// Deadband: kill micro-oscillation when resting (standing jitter).
		if (FMath::Abs(PogoVelocity) < 0.02f && FMath::Abs(pogoCurrentLength - pogoRestLength) < 0.005f)
		{
			PogoVelocity = 0.0f;
		}
	}

	const b3Pos startPosition = Transform.p;
	const b3Pos target = Transform.p + TimeStep * Velocity + TimeStep * PogoVelocity * b3Vec3_axisY;

	const b3QueryFilter moverFilter = b3DefaultQueryFilter();
	const b3QueryFilter castFilter = b3DefaultQueryFilter();

	const float tolerance = 0.01f;
	for (int32 iteration = 0; iteration < 5; ++iteration)
	{
		PlaneCount = 0;

		b3Capsule mover = Capsule;
		b3World_CollideMover(WorldId, Transform.p, &mover, moverFilter, PlaneResultFcn, this);

		const b3Vec3 targetDelta = target - Transform.p;
		const b3PlaneSolverResult result = b3SolvePlanes(targetDelta, Planes, PlaneCount);

		b3Vec3 delta = result.delta;
		const float fraction = b3World_CastMover(WorldId, Transform.p, &mover, delta, castFilter, MoverFilterCallback, this);

		delta = b3MulSV(fraction, delta);
		Transform.p = Transform.p + delta;

		if (b3LengthSquared(delta) < tolerance * tolerance)
		{
			break;
		}
	}

	// Push dynamic bodies out of the way (impulse transfer from the sample)
	for (int32 i = 0; i < PlaneCount; ++i)
	{
		const b3BodyId bodyId = b3Shape_GetBody(PlaneShapes[i]);
		if (b3Body_GetType(bodyId) != b3_dynamicBody)
		{
			continue;
		}

		const b3Pos point = PlanePoints[i];
		const b3Vec3 normal = b3Neg(Planes[i].plane.normal);

		const float invMassB = b3Body_GetInverseMass(bodyId);
		const b3Matrix3 invIB = b3Body_GetWorldInverseRotationalInertia(bodyId);

		const b3Pos pB = b3Body_GetWorldCenter(bodyId);
		const b3Vec3 rB = b3SubPos(point, pB);

		const b3Vec3 rnB = b3Cross(rB, normal);
		const float kNormal = invMassB + b3Dot(rnB, b3MulMV(invIB, rnB));
		const float normalMass = kNormal > 0.0f ? 1.0f / kNormal : 0.0f;

		const b3Vec3 vB = b3Body_GetLinearVelocity(bodyId);
		const b3Vec3 omegaB = b3Body_GetAngularVelocity(bodyId);
		const b3Vec3 vrB = b3Add(vB, b3Cross(omegaB, rB));
		const float vn = b3Dot(b3Sub(vrB, Velocity), normal);
		const float impulse = b3MaxFloat(-normalMass * vn, 0.0f);

		const b3Vec3 P = b3MulSV(impulse, normal);
		b3Body_ApplyLinearImpulse(bodyId, P, point, true);
	}

	if (bClipVelocity)
	{
		Velocity = b3ClipVector(Velocity, Planes, PlaneCount);
	}
	else
	{
		Velocity = b3MulSV(1.0f / TimeStep, Transform.p - startPosition);
	}
}
