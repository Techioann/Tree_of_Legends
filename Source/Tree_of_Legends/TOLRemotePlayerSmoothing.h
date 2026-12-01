#pragma once

#include "CoreMinimal.h"

class ACharacter;

/**
 * Smooths how players see each other turn and walk (mostly the listen server host).
 *
 * The engine applies a remote client's view rotation (PlayerController::UpdateRotation) before CharacterMovement
 * remembers the "old" rotation for smoothing, so on a listen server other players' bodies turned in raw steps,
 * one per received move - uneven with internet jitter - and anything they carried wobbled against their hands.
 * Each frame, after the network updates and before characters tick, a rotation change of a remote player is fed
 * to UCharacterMovementComponent::SmoothCorrection, which then blends the mesh over the smoothing time.
 * The smoothing time for location and rotation is TOL.RemotePlayerSmoothTime (default 0.1 s; engine: host 0.04/0.033,
 * clients 0.1/0.05) - on clients only the rotation time actually changes.
 */
namespace TOLRemotePlayerSmoothing
{
	/** Called for every character on BeginPlay / EndPlay (UTOLGrabComponent); does nothing in standalone. */
	void Track(ACharacter* Character);
	void Untrack(ACharacter* Character);
}
