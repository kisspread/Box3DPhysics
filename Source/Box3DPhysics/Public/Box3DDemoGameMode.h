// Box3DPhysics - convenience game mode: DefaultPawn = ABox3DDemoPawn.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Box3DDemoGameMode.generated.h"

/**
 * Zero-config demo game mode shipped with the plugin. Select it in
 * World Settings -> GameMode Override (or project default maps & modes)
 * and press Play: you get ABox3DDemoPawn with mover + interactions.
 */
UCLASS(BlueprintType)
class BOX3DPHYSICS_API ABox3DDemoGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABox3DDemoGameMode();
};
