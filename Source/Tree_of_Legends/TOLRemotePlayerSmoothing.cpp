#include "TOLRemotePlayerSmoothing.h"

#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogTOLSmoothing, Log, All);

static TAutoConsoleVariable<float> CVarTOLRemotePlayerSmoothTime(
	TEXT("TOL.RemotePlayerSmoothTime"), .1f,
	TEXT("Listen server: seconds over which the host smooths other players' location and rotation (engine default 0.04/0.033). Applied when a character begins play."));

static TAutoConsoleVariable<bool> CVarTOLRemotePlayerSmoothRotation(
	TEXT("TOL.RemotePlayerSmoothRotation"), true,
	TEXT("Listen server: smooth other players' turning on the host (the engine does not)."));

namespace
{
	struct FTracked
	{
		TWeakObjectPtr<ACharacter> Character;
		FQuat LastRotation = FQuat::Identity;
		bool bHasRotation = false;
	};

	TArray<FTracked> GTracked;
	FDelegateHandle GPreActorTick;

	// Above this a rotation change is a teleport/respawn, not a turn: show it at once.
	constexpr float MaxSmoothedTurnDeg = 90.f;

	bool IsRemotePlayerOnHost(const ACharacter* Character)
	{
		return Character && Character->GetNetMode() == NM_ListenServer && Character->GetLocalRole() == ROLE_Authority
			&& Character->GetRemoteRole() == ROLE_AutonomousProxy && !Character->IsLocallyControlled();
	}

	void PreActorTick(UWorld* World, ELevelTick, float)
	{
		const bool bSmoothRotation = CVarTOLRemotePlayerSmoothRotation.GetValueOnGameThread();
		for (int32 Index = GTracked.Num() - 1; Index >= 0; --Index)
		{
			FTracked& Entry = GTracked[Index];
			ACharacter* Character = Entry.Character.Get();
			if (!Character) { GTracked.RemoveAtSwap(Index); continue; }
			if (Character->GetWorld() != World) continue;
			UCharacterMovementComponent* Move = Character->GetCharacterMovement();
			if (!Move || !Move->UpdatedComponent || !IsRemotePlayerOnHost(Character)) { Entry.bHasRotation = false; continue; }
			// The moves received this frame have already turned the capsule (and the mesh with it).
			const FQuat Now = Move->UpdatedComponent->GetComponentQuat();
			if (bSmoothRotation && Entry.bHasRotation && !Now.Equals(Entry.LastRotation, 1.e-5f)
				&& FMath::RadiansToDegrees(Now.AngularDistance(Entry.LastRotation)) <= MaxSmoothedTurnDeg)
			{
				// Same location: only the turn is smoothed (the engine already smooths the walk).
				const FVector Location = Move->UpdatedComponent->GetComponentLocation();
				Move->SmoothCorrection(Location, Entry.LastRotation, Location, Now);
			}
			Entry.LastRotation = Now;
			Entry.bHasRotation = true;
		}
	}
}

void TOLRemotePlayerSmoothing::Track(ACharacter* Character)
{
	if (!Character) return;
	const ENetMode NetMode = Character->GetNetMode();
	UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	const float Smooth = FMath::Clamp(CVarTOLRemotePlayerSmoothTime.GetValueOnGameThread(), .01f, .5f);
	if (NetMode == NM_Client && Move)
	{
		// Clients: other players turn over the same time as they move (engine: 0.1 s location, 0.05 s rotation, which
		// left small turning steps that a carried log showed against the body).
		Move->NetworkSimulatedSmoothLocationTime = Smooth;
		Move->NetworkSimulatedSmoothRotationTime = Smooth;
		return;
	}
	if (NetMode != NM_ListenServer) return;
	if (Move)
	{
		Move->ListenServerNetworkSimulatedSmoothLocationTime = Smooth;
		Move->ListenServerNetworkSimulatedSmoothRotationTime = Smooth;
	}
	if (!GTracked.ContainsByPredicate([Character](const FTracked& Entry) { return Entry.Character == Character; }))
		GTracked.Add({Character});
	if (!GPreActorTick.IsValid())
		GPreActorTick = FWorldDelegates::OnWorldPreActorTick.AddStatic(&PreActorTick);
	UE_LOG(LogTOLSmoothing, Verbose, TEXT("Remote player smoothing: tracking %s (%d)."), *GetNameSafe(Character), GTracked.Num());
}

void TOLRemotePlayerSmoothing::Untrack(ACharacter* Character)
{
	GTracked.RemoveAllSwap([Character](const FTracked& Entry) { return !Entry.Character.IsValid() || Entry.Character == Character; });
	if (GTracked.IsEmpty() && GPreActorTick.IsValid())
	{
		FWorldDelegates::OnWorldPreActorTick.Remove(GPreActorTick);
		GPreActorTick.Reset();
	}
}
