#include "Box3DDemoGameMode.h"
#include "Box3DDemoPawn.h"

ABox3DDemoGameMode::ABox3DDemoGameMode()
{
	DefaultPawnClass = ABox3DDemoPawn::StaticClass();
}
