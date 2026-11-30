#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "TOLForestNet.generated.h"

class AGameModeBase;
class APlayerController;
class UTOLCutMeshData;

/** A dormant tree (foliage instance or placed Static Mesh Actor) that the server turned into a cut tree. */
USTRUCT()
struct FTOLNetRemoval
{
	GENERATED_BODY()
	UPROPERTY() FSoftObjectPath Mesh;
	UPROPERTY() FVector Location = FVector::ZeroVector;
	/** The cut tree that replaced it. Clients remove the source once that tree has its geometry (no gap). */
	UPROPERTY() FGuid PieceId;
};

/**
 * Multiplayer forest state. Only the server cuts trees; clients rebuild the result.
 *
 * Server: keeps every cut piece (UTOLCutMeshData, on a replicated BP_Tree_Procedural / ATOLCutFragment), builds a
 * geometry snapshot per piece revision (the save-game piece format, TOLWorldSave) and the list of removed dormant
 * trees, and adds a UTOLPlayerForestComponent to each remote PlayerController, which streams both to its client.
 *
 * Client: applies a snapshot to the replicated piece with the same NetId once that piece's NetRevision matches, and
 * removes the dormant source of a tree once the tree is visible.
 */
UCLASS()
class TREE_OF_LEGENDS_API UTOLForestNetSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UTOLForestNetSubsystem* Get(const UObject* WorldContextObject);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Server or standalone (the machine that cuts). */
	bool HasAuthority() const;

	// --- both sides ---
	void RegisterPiece(UTOLCutMeshData* Data);
	void UnregisterPiece(UTOLCutMeshData* Data);
	UTOLCutMeshData* FindPiece(const FGuid& Id) const;
	void ForEachPiece(TFunctionRef<void(UTOLCutMeshData*)> Function) const;

	// --- server ---
	/** The piece's geometry changed: drop its cached snapshot. */
	void OnPieceGeometryChanged(UTOLCutMeshData* Data);
	void AddRemoval(const FSoftObjectPath& Mesh, const FVector& Location, const FGuid& PieceId);
	const TArray<FTOLNetRemoval>& GetRemovals() const { return Removals; }
	/** Snapshot of the piece at its current NetRevision (built on demand, cached). Null when it can't be captured. */
	const TArray<uint8>* GetSnapshot(UTOLCutMeshData* Data);

	// --- client ---
	void ReceiveSnapshot(const FGuid& Id, int32 Revision, TArray<uint8>&& Bytes);
	void ReceiveRemovals(const TArray<FTOLNetRemoval>& Batch);
	/** Applies a received snapshot if it belongs to Data's current revision. */
	void TryApply(UTOLCutMeshData* Data);
	void ClientTick();

	/** Snapshot bytes <-> piece (struct serialized with object paths as strings). */
	static bool SerializePiece(struct FTOLSavedCutPiece& Piece, TArray<uint8>& Bytes, bool bLoading);

private:
	void OnPostLogin(AGameModeBase* GameMode, APlayerController* Controller);
	void AddPlayerComponent(APlayerController* Controller);
	bool ApplyRemoval(const FTOLNetRemoval& Removal);

	struct FBlob
	{
		int32 Revision = -1;
		TArray<uint8> Bytes;
	};
	struct FPendingRemoval
	{
		FTOLNetRemoval Removal;
		double Since = 0.0;
	};

	TMap<FGuid, TWeakObjectPtr<UTOLCutMeshData>> Pieces;
	/** Server: cached snapshots. Client: received snapshots not applied yet (or kept for a later revision check). */
	TMap<FGuid, FBlob> Blobs;
	TArray<FTOLNetRemoval> Removals;
	TArray<FPendingRemoval> PendingRemovals;
	FDelegateHandle PostLoginHandle;
};

/**
 * On a remote player's PlayerController (server adds it; it replicates to that client only). The server instance
 * streams cut-piece snapshots and tree removals to the client with reliable RPCs, a few small chunks per frame and
 * only while the connection is not saturated.
 */
UCLASS(ClassGroup=(TOL))
class TREE_OF_LEGENDS_API UTOLPlayerForestComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UTOLPlayerForestComponent();
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Client -> server: the component exists on the client, streaming may start. */
	UFUNCTION(Server, Reliable)
	void ServerReady();
	UFUNCTION(Client, Reliable)
	void ClientPieceChunk(FGuid Id, int32 Revision, int32 TotalSize, int32 Offset, const TArray<uint8>& Bytes);
	UFUNCTION(Client, Reliable)
	void ClientRemovals(const TArray<FTOLNetRemoval>& Batch);

	/** Bytes per chunk (RPC arrays stay well under the engine's array size limit). */
	static constexpr int32 ChunkBytes = 1800;
	static constexpr int32 MaxChunksPerTick = 12;

private:
	void Pump();
	bool StartNextTransfer(class UTOLForestNetSubsystem* Forest);

	bool bClientReady = false;
	TMap<FGuid, int32> SentRevision;
	int32 SentRemovals = 0;
	FGuid SendingId;
	int32 SendingRevision = 0;
	TArray<uint8> SendingBytes;
	int32 SendingOffset = 0;

	FGuid ReceivingId;
	int32 ReceivingRevision = 0;
	TArray<uint8> ReceivingBytes;
	int32 ReceivingTotal = 0;
};
