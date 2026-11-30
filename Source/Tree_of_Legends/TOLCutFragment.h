#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TOLCutFragment.generated.h"

class UProceduralMeshComponent;
class UTOLCutMeshData;

/**
 * A detached, physically simulated half of one cut tree segment.
 * Multiplayer: spawned by the server only and replicated (physics movement from the server); its geometry reaches
 * clients as a snapshot (see UTOLCutMeshData / UTOLForestNetSubsystem).
 */
UCLASS(BlueprintType)
class TREE_OF_LEGENDS_API ATOLCutFragment : public AActor
{
	GENERATED_BODY()

public:
	ATOLCutFragment();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cutting")
	TObjectPtr<UProceduralMeshComponent> CutMesh;

	/** Cut state of this log (segments, grooves, value). Replicated (net id, revision, grooves). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cutting")
	TObjectPtr<UTOLCutMeshData> CutData;

	/**
	 * Client only: this machine's player carries the log and moves its copy with a local physics handle (no round
	 * trip lag), so the copy simulates. Otherwise a client's copy does not simulate: it glides toward the server's
	 * replicated state (see Tick). Simulating it and correcting it at every update made the log jitter.
	 */
	void SetLocallyPredicted(bool bPredicted);
	bool IsLocallyPredicted() const { return bLocallyPredicted; }

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnRep_ReplicatedMovement() override;

private:
	bool bLocallyPredicted = false;
	/** Last replicated state (client). */
	bool bHasNetState = false;
	double NetStateTime = 0.0;
	FVector NetLocation = FVector::ZeroVector;
	FQuat NetRotation = FQuat::Identity;
	FVector NetLinearVelocity = FVector::ZeroVector;
	FVector NetAngularVelocityDeg = FVector::ZeroVector;
};
