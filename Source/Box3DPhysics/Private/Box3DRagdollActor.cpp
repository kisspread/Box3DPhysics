#include "Box3DRagdollActor.h"
#include "Box3DWorldSubsystem.h"
#include "B3Convert.h"
#include "Engine/World.h"

ABox3DRagdollActor::ABox3DRagdollActor()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

void ABox3DRagdollActor::BeginPlay()
{
	Super::BeginPlay();

	UBox3DWorldSubsystem* Subsystem = GetWorld()->GetSubsystem<UBox3DWorldSubsystem>();
	if (!Subsystem || !Subsystem->IsWorldValid())
	{
		return;
	}
	ApplyToggles();

	const FVector Base = GetActorLocation() + FVector(0.0, 0.0, StartHeight);
	for (int32 i = 0; i < Count; ++i)
	{
		SpawnRagdoll(Subsystem, Base + FVector(0.0, i * Spacing, 0.0), i + 1);
	}
}

void ABox3DRagdollActor::ApplyToggles()
{
	UBox3DWorldSubsystem* Sub = GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
	if (!Sub || !Sub->IsWorldValid())
	{
		return;
	}
	Sub->SetStateColoringEnabled(bEnableStateColoring);
	Sub->SetCastShadowEnabled(bCastShadow);
	bAppliedColoring = bEnableStateColoring;
	bAppliedShadow = bCastShadow;
	bTogglesInitialized = true;
}

void ABox3DRagdollActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (bTogglesInitialized && (bEnableStateColoring != bAppliedColoring || bCastShadow != bAppliedShadow))
	{
		ApplyToggles();
	}
}

#if WITH_EDITOR
void ABox3DRagdollActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	const FName PropName = PropertyChangedEvent.GetPropertyName();
	if (PropName == GET_MEMBER_NAME_CHECKED(ABox3DRagdollActor, bEnableStateColoring) ||
		PropName == GET_MEMBER_NAME_CHECKED(ABox3DRagdollActor, bCastShadow))
	{
		ApplyToggles();
	}
}
#endif

// ---------------------------------------------------------------------------
// Bone table transcribed 1:1 from box3d shared/human.c CreateHuman.
// All values are raw box3d space (meters, Y-up, quat x,y,z,w).
// ---------------------------------------------------------------------------
namespace
{
	struct FBoneDef
	{
		int32 Parent;
		float RefP[3];
		float RefQ[4];
		float C1[3];
		float C2[3];
		float Radius;
		bool bRevolute;
		float FAP[3];
		float FAQ[4];
		float FBP[3];
		float FBQ[4];
		float SwingDeg;
		float TwistMinDeg;
		float TwistMaxDeg;
		float Friction;
	};

	// pelvis, spine_01, spine_02, spine_03, neck, head,
	// thigh_l, calf_l, thigh_r, calf_r,
	// upper_arm_l, lower_arm_l, upper_arm_r, lower_arm_r
	static const FBoneDef G_Bones[14] = {
		// pelvis (no joint)
		{ -1, { 0.0f, 0.932087f, -0.051708f }, { 0.739169f, 0.0f, 0.0f, 0.673520f },
		  { 0.07f, 0.0f, -0.08f }, { -0.07f, 0.0f, -0.08f }, 0.13f, false,
		  {}, {}, {}, {}, 0.0f, 0.0f, 0.0f, 1.0f },
		// spine_01
		{ 0, { 0.0f, 1.113505f, -0.03481f }, { 0.739973f, 0.0f, 0.0f, 0.672637f },
		  { 0.06f, 0.0f, -0.052264f }, { -0.06f, 0.0f, -0.052264f }, 0.12f, false,
		  { 0.0f, 0.0f, -0.182204f }, { -0.999999f, 0.0f, 0.0f, 0.001194f },
		  { 0.0f, 0.0f, -0.007736f }, { -1.0f, 0.0f, 0.0f, 0.0f }, 25.0f, -15.0f, 15.0f, 1.0f },
		// spine_02
		{ 1, { 0.0f, 1.194336f, -0.027087f }, { 0.703611f, 0.0f, 0.0f, 0.710586f },
		  { 0.08f, -0.015133f, -0.091801f }, { -0.08f, -0.015133f, -0.091801f }, 0.10f, false,
		  { 0.0f, 0.0f, -0.088935f }, { -0.998619f, 0.0f, 0.0f, -0.052540f },
		  { 0.0f, 0.0f, -0.008199f }, { -1.0f, 0.0f, 0.0f, 0.0f }, 25.0f, -15.0f, 15.0f, 1.0f },
		// spine_03
		{ 2, { 0.0f, 1.31043f, -0.028232f }, { 0.669856f, 0.000001f, -0.000001f, 0.742491f },
		  { 0.11f, -0.039753f, -0.13f }, { -0.11f, -0.039753f, -0.13f }, 0.145f, false,
		  { 0.0f, 0.0f, -0.124298f }, { -0.998921f, 0.000001f, 0.0f, -0.046434f },
		  { 0.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, -0.000001f, 0.0f }, 15.0f, -10.0f, 10.0f, 1.0f },
		// neck
		{ 3, { 0.0f, 1.575582f, -0.055837f }, { 0.879922f, 0.0f, 0.0f, 0.475118f },
		  { -0.000001f, 0.0f, -0.02f }, { 0.0f, -0.005f, -0.08f }, 0.07f, false,
		  { 0.000001f, -0.000259f, -0.266585f }, { -0.942192f, -0.000001f, 0.0f, 0.335074f },
		  { 0.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, -0.000001f, 0.0f }, 45.0f, -15.0f, 15.0f, 0.8f },
		// head
		{ 4, { 0.0f, 1.653348f, -0.003241f }, { 0.750288f, 0.0f, 0.0f, 0.661111f },
		  { -0.000001f, 0.016892f, -0.05869f }, { 0.0f, -0.003629f, -0.115072f }, 0.0975f, false,
		  { 0.0f, 0.001321f, -0.093873f }, { -0.974301f, 0.0f, 0.0f, -0.225251f },
		  { 0.0f, 0.001268f, -0.005104f }, { -1.0f, 0.0f, 0.0f, 0.0f }, 15.0f, -15.0f, 15.0f, 0.4f },
		// thigh_l
		{ 0, { 0.090416f, 0.986104f, -0.035090f }, { -0.703287f, -0.070715f, 0.053866f, 0.705327f },
		  { 0.023719f, 0.006008f, -0.039068f }, { -0.064492f, -0.004664f, -0.424718f }, 0.09f, false,
		  { 0.05f, 0.011537f, -0.055325f }, { -0.714896f, -0.022305f, -0.698361f, -0.026790f },
		  { 0.0f, 0.0f, 0.0f }, { -0.002064f, 0.758987f, 0.017046f, 0.650880f }, 10.0f, -60.0f, 40.0f, 1.0f },
		// calf_l
		{ 6, { 0.101198f, 0.527027f, -0.037374f }, { -0.653328f, -0.066860f, 0.058582f, 0.751838f },
		  { 0.001778f, 0.0f, 0.009841f }, { -0.078577f, 0.014707f, -0.41816f }, 0.075f, true,
		  { -0.069989f, 0.000253f, -0.453844f }, { -0.000677f, 0.760087f, 0.105674f, 0.641171f },
		  { 0.0f, 0.0f, 0.0f }, { -0.044589f, 0.765540f, 0.053368f, 0.639619f }, 0.0f, -5.0f, 45.0f, 1.0f },
		// thigh_r
		{ 0, { -0.090416f, 0.986104f, -0.03509f }, { -0.703287f, 0.070715f, -0.053865f, 0.705326f },
		  { -0.023719f, 0.006008f, -0.039068f }, { 0.064492f, -0.004664f, -0.424718f }, 0.09f, false,
		  { -0.05f, 0.011537f, -0.055326f }, { -0.039089f, -0.714094f, 0.043177f, 0.697623f },
		  { 0.0f, 0.0f, 0.0f }, { 0.758805f, -0.019886f, -0.651012f, -0.001759f }, 10.0f, -30.0f, 60.0f, 1.0f },
		// calf_r
		{ 8, { -0.101198f, 0.527027f, -0.037373f }, { -0.653327f, 0.06686f, -0.058582f, 0.751839f },
		  { -0.001820f, 0.0f, 0.010071f }, { 0.077883f, 0.014825f, -0.418047f }, 0.075f, true,
		  { 0.069988f, 0.000253f, -0.453844f }, { 0.760086f, -0.000675f, -0.641171f, -0.105676f },
		  { 0.0f, 0.0f, 0.0f }, { 0.765540f, -0.044589f, -0.639619f, -0.053368f }, 0.0f, -45.0f, 5.0f, 1.0f },
		// upper_arm_l
		{ 3, { 0.20378f, 1.484275f, -0.115897f }, { 0.143082f, 0.695980f, -0.690130f, 0.13733f },
		  { 0.0f, 0.0f, 0.0f }, { -0.091118f, 0.037775f, 0.229719f }, 0.075f, false,
		  { 0.203780f, -0.069369f, -0.181921f }, { -0.278486f, 0.445600f, -0.097014f, 0.845266f },
		  { 0.0f, 0.0f, 0.0f }, { -0.201396f, -0.001586f, 0.901850f, 0.382234f }, 60.0f, -5.0f, 5.0f, 1.0f },
		// lower_arm_l
		{ 10, { 0.305614f, 1.242908f, -0.117599f }, { 0.165048f, 0.563437f, -0.802002f, 0.109959f },
		  { 0.0f, 0.0f, 0.0f }, { -0.142406f, 0.039392f, 0.261092f }, 0.05f, true,
		  { -0.095482f, 0.039584f, 0.240723f }, { 0.512487f, -0.180629f, 0.839474f, 0.003742f },
		  { 0.0f, 0.0f, 0.0f }, { 0.503803f, -0.029831f, 0.858168f, 0.094017f }, 0.0f, -5.0f, 60.0f, 1.0f },
		// upper_arm_r
		{ 3, { -0.20378f, 1.484276f, -0.115899f }, { 0.143083f, -0.695978f, 0.690132f, 0.137329f },
		  { 0.0f, 0.0f, 0.0f }, { 0.091118f, 0.037775f, 0.229718f }, 0.075f, false,
		  { -0.203779f, -0.069371f, -0.181922f }, { -0.253621f, -0.414842f, 0.106962f, 0.867261f },
		  { 0.0f, 0.0f, 0.0f }, { -0.201397f, 0.001587f, -0.901850f, 0.382233f }, 60.0f, -5.0f, 5.0f, 1.0f },
		// lower_arm_r
		{ 12, { -0.305614f, 1.242907f, -0.117599f }, { 0.165048f, -0.563437f, 0.802002f, 0.109959f },
		  { 0.0f, 0.0f, 0.0f }, { 0.142406f, 0.039392f, 0.261092f }, 0.05f, true,
		  { 0.095484f, 0.039585f, 0.240723f }, { -0.180627f, 0.512487f, -0.003744f, -0.839474f },
		  { 0.0f, 0.0f, 0.0f }, { -0.029831f, 0.503803f, -0.094017f, -0.858169f }, 0.0f, -60.0f, 5.0f, 1.0f },
	};

	FVector B3V(const float V[3])
	{
		const b3Vec3 B{ V[0], V[1], V[2] };
		return B3Convert::ToUE(B);
	}

	FQuat B3Q(const float Q[4])
	{
		b3Quat B;
		B.v.x = Q[0]; B.v.y = Q[1]; B.v.z = Q[2]; B.s = Q[3];
		return B3Convert::ToUE(B).GetNormalized();
	}
}

void ABox3DRagdollActor::SpawnRagdoll(UBox3DWorldSubsystem* Sub, const FVector& Origin, int32 GroupId)
{
	int32 BoneIds[14];
	for (int32 i = 0; i < 14; ++i)
	{
		const FBoneDef& B = G_Bones[i];
		const FVector Loc = Origin + B3V(B.RefP);
		const FQuat Rot = B3Q(B.RefQ);
		BoneIds[i] = Sub->SpawnCapsuleLocal(Loc, Rot, B3V(B.C1), B3V(B.C2), B.Radius * 100.0f, 1000.0f, -GroupId);
	}

	for (int32 i = 1; i < 14; ++i)
	{
		const FBoneDef& B = G_Bones[i];
		const float MotorTorque = B.Friction * JointFrictionTorque;
		if (B.bRevolute)
		{
			Sub->CreateRevoluteJointEx(BoneIds[B.Parent], BoneIds[i],
				B3V(B.FAP), B3Q(B.FAQ), B3V(B.FBP), B3Q(B.FBQ),
				B.TwistMinDeg, B.TwistMaxDeg, JointHertz, JointDamping, MotorTorque);
		}
		else
		{
			Sub->CreateSphericalJointEx(BoneIds[B.Parent], BoneIds[i],
				B3V(B.FAP), B3Q(B.FAQ), B3V(B.FBP), B3Q(B.FBQ),
				B.SwingDeg, B.TwistMinDeg, B.TwistMaxDeg, JointHertz, JointDamping, MotorTorque);
		}
	}

	// thigh_l <-> thigh_r filter joint (sample: human.c)
	Sub->CreateFilterJoint(BoneIds[6], BoneIds[8]);

	if (bRandomAngularImpulse)
	{
		// sample: Human_ApplyRandomAngularImpulse on spine_01
		const FVector Impulse(
			FMath::FRandRange(-ImpulseMagnitude, ImpulseMagnitude) * 100.0f,
			FMath::FRandRange(-ImpulseMagnitude, ImpulseMagnitude) * 100.0f,
			FMath::FRandRange(-ImpulseMagnitude, ImpulseMagnitude) * 100.0f);
		Sub->ApplyAngularImpulse(BoneIds[1], Impulse);
	}
}
