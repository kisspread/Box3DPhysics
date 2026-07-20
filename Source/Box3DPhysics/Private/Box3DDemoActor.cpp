#include "Box3DDemoActor.h"
#include "Engine/World.h"

ABox3DDemoActor::ABox3DDemoActor()
{
	PrimaryActorTick.bCanEverTick = true; // needed for toggle polling
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

void ABox3DDemoActor::BeginPlay()
{
	Super::BeginPlay();

	UBox3DWorldSubsystem* Subsystem = GetWorld()->GetSubsystem<UBox3DWorldSubsystem>();
	if (!Subsystem || !Subsystem->IsWorldValid())
	{
		return;
	}
	ApplyToggles();

	const FVector Origin = GetActorLocation() + FVector(0.0, 0.0, StartHeight);
	for (int32 Z = 0; Z < CountZ; ++Z)
	{
		for (int32 Y = 0; Y < CountY; ++Y)
		{
			for (int32 X = 0; X < CountX; ++X)
			{
				const FVector Loc = Origin + FVector(X * Spacing, Y * Spacing, Z * Spacing);
				const FRotator Rot(0.0f, FMath::FRandRange(-15.0f, 15.0f), 0.0f);
				switch (ShapeType)
				{
				case EBox3DShapeType::Box:
					Subsystem->SpawnBox(Loc, Rot, FVector(Size), Density);
					break;
				case EBox3DShapeType::Sphere:
					Subsystem->SpawnSphere(Loc, Rot, Size, Density);
					break;
				case EBox3DShapeType::Capsule:
					Subsystem->SpawnCapsule(Loc, Rot, Size, CapsuleHalfHeight, Density);
					break;
				}
			}
		}
	}
}

void ABox3DDemoActor::ApplyToggles()
{
	UBox3DWorldSubsystem* Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
	if (!Subsystem || !Subsystem->IsWorldValid())
	{
		return; // editor world / before world begin play: nothing to apply to
	}
	Subsystem->SetStateColoringEnabled(bEnableStateColoring);
	Subsystem->SetCastShadowEnabled(bCastShadow);
	bAppliedColoring = bEnableStateColoring;
	bAppliedShadow = bCastShadow;
	bTogglesInitialized = true;
}

void ABox3DDemoActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	// Poll so edits made while PIE is running take effect immediately.
	if (bTogglesInitialized && (bEnableStateColoring != bAppliedColoring || bCastShadow != bAppliedShadow))
	{
		ApplyToggles();
	}
}

#if WITH_EDITOR
void ABox3DDemoActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	const FName PropName = PropertyChangedEvent.GetPropertyName();
	if (PropName == GET_MEMBER_NAME_CHECKED(ABox3DDemoActor, bEnableStateColoring) ||
		PropName == GET_MEMBER_NAME_CHECKED(ABox3DDemoActor, bCastShadow))
	{
		ApplyToggles();
	}
}
#endif
