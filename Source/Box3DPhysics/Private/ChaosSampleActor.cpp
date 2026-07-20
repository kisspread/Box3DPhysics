#include "ChaosSampleActor.h"
#include "ChaosSampleSubsystem.h"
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
