#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/DataTable.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TOLCutMeshData.h"
#include "TOLWorldSave.generated.h"

class AActor;
class ULevel;
class UMaterialInterface;
class UPrimitiveComponent;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UWorld;

/** One leaf ball attached to a cut tree or log. */
USTRUCT()
struct FTOLSavedLeaf
{
	GENERATED_BODY()
	UPROPERTY() FSoftObjectPath Mesh;
	UPROPERTY() FSoftObjectPath Material;
	/** Relative to the piece's procedural mesh. */
	UPROPERTY() FTransform Relative;
};

/** A cut tree that still stands (stump / notched trunk) or a loose log, with its exact geometry. */
USTRUCT()
struct FTOLSavedCutPiece
{
	GENERATED_BODY()

	/** False: a standing tree of TreeClass. True: an ATOLCutFragment (loose log). */
	UPROPERTY() bool bFragment = false;
	UPROPERTY() FSoftClassPath TreeClass;
	UPROPERTY() TArray<FName> Tags;
	/** Tree: actor transform. Log: the mesh (root) transform. */
	UPROPERTY() FTransform Transform;

	/** Procedural mesh sections, Oodle-compressed (see TOLWorldSave.cpp WriteGeometry). */
	UPROPERTY() TArray<uint8> Geometry;
	UPROPERTY() int32 GeometryRawSize = 0;
	UPROPERTY() TArray<FSoftObjectPath> SectionMaterials;
	/** Tree only: materials of the hidden source Static Mesh Component. */
	UPROPERTY() TArray<FSoftObjectPath> SourceMaterials;

	// UTOLCutMeshData
	UPROPERTY() FTOLTreeMeshConfiguration Model;
	UPROPERTY() TArray<FTOLCutSegment> Segments;
	UPROPERTY() FDataTableRowHandle TreeData;
	UPROPERTY() double ResistanceMultiplier = 1.0;
	UPROPERTY() TArray<FTOLActiveCut> ActiveCuts;
	UPROPERTY() int64 UnitPricePerM3Minor = 0;
	UPROPERTY() double VolumeM3 = 0.0;
	UPROPERTY() int64 ValueMinor = 0;
	UPROPERTY() bool bValuationValid = false;
	UPROPERTY() FString ValuationMessage;
	UPROPERTY() bool bModelConfigured = false;
	UPROPERTY() bool bGeometryModified = false;
	UPROPERTY() bool bChopped = false;
	UPROPERTY() FSoftObjectPath BoundSourceMesh;

	UPROPERTY() bool bSimulating = false;
	UPROPERTY() FVector LinearVelocity = FVector::ZeroVector;
	UPROPERTY() FVector AngularVelocityRad = FVector::ZeroVector;

	UPROPERTY() TArray<FTOLSavedLeaf> Leaves;
};

/**
 * A dormant tree that was turned into a cut tree: a foliage instance or Static Mesh Actor (matched by mesh and
 * position), or a procedural tree placed in the level (matched by actor name). Removed / hidden again whenever its
 * level is loaded, so a cut tree never grows back.
 */
USTRUCT()
struct FTOLRemovedTreeSource
{
	GENERATED_BODY()
	UPROPERTY() FSoftObjectPath Mesh;
	UPROPERTY() FTransform Transform;
	UPROPERTY() FName LevelActorName;
	/** Index into Pieces of the tree that replaced it, if it still exists. */
	UPROPERTY() int32 PieceIndex = INDEX_NONE;
};

/** The forest part of a save slot (TOL_Slot_N_World.sav): cut trees, logs, removed trees. */
UCLASS()
class TREE_OF_LEGENDS_API UTOLWorldSaveGame : public USaveGame
{
	GENERATED_BODY()
public:
	static constexpr int32 CurrentVersion = 1;

	UPROPERTY() int32 Version = CurrentVersion;
	/** Long package name without the PIE prefix. */
	UPROPERTY() FString MapName;
	UPROPERTY() TArray<FTOLRemovedTreeSource> RemovedSources;
	UPROPERTY() TArray<FTOLSavedCutPiece> Pieces;
};

/**
 * Keeps the forest state of the current game world: which dormant trees were cut (so they stay removed when their
 * World Partition cell streams back in), capturing it for a save and rebuilding it after a load.
 */
UCLASS()
class TREE_OF_LEGENDS_API UTOLWorldStateSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UTOLWorldStateSubsystem* Get(const UObject* WorldContextObject);
	static FString WorldSlotName(const FString& PlayerSlotName) { return PlayerSlotName + TEXT("_World"); }

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Cutting code: Source (a foliage component or a Static Mesh Actor's mesh) at SourceTransform became Tree. */
	void RecordActivation(UWorld* World, const UStaticMeshComponent* Source, const FTransform& SourceTransform, AActor* Tree);

	/** Snapshot of the forest in World. */
	UTOLWorldSaveGame* Capture(UWorld* World);

	/** Applied by RestorePending after the next map has loaded. */
	void SetPendingRestore(UTOLWorldSaveGame* Save) { PendingRestore = Save; }
	bool HasPendingRestore() const { return PendingRestore != nullptr; }
	/** Rebuilds the pending save in World (once the player exists). Returns the number of restored pieces. */
	int32 RestorePending(UWorld* World);

	// --- Multiplayer (UTOLForestNetSubsystem): pieces travel to clients in the save format. ---
	/** Server: snapshot of one cut tree or log. */
	static bool CaptureNetPiece(UTOLCutMeshData* Data, FTOLSavedCutPiece& Out);
	/** Client: rebuilds the replicated piece that owns Data from a server snapshot (geometry, leaves, cut state). */
	static bool ApplyNetPiece(UTOLCutMeshData* Data, const FTOLSavedCutPiece& Piece);
	/** Client: redraws the cut grooves of a piece from its ActiveCuts. */
	static void RefreshNetMarks(UTOLCutMeshData* Data);
	/** Client: a dormant tree the server cut. Removed now, and again whenever its level streams back in. */
	void ApplyNetRemoval(UWorld* World, const FSoftObjectPath& Mesh, const FVector& Location);

private:
	struct FTrackedSource
	{
		FSoftObjectPath Mesh;
		FTransform Transform;
		FName LevelActorName;
		TWeakObjectPtr<AActor> Tree;
	};
	struct FFrozenPiece
	{
		TWeakObjectPtr<UPrimitiveComponent> Mesh;
		FVector LinearVelocity = FVector::ZeroVector;
		FVector AngularVelocityRad = FVector::ZeroVector;
	};

	void TrackWorld(UWorld* World);
	void OnLevelAdded(ULevel* Level, UWorld* World);
	/** Removes / hides tracked sources in Level (all loaded levels when null), using Tracked[FirstEntry..]. */
	void ApplyRemovals(UWorld* World, ULevel* Level, int32 FirstEntry = 0);
	AActor* RestorePiece(UWorld* World, const FTOLSavedCutPiece& Piece);
	bool TickFrozen(float DeltaTime);

	TArray<FTrackedSource> Tracked;
	TWeakObjectPtr<UWorld> TrackedWorld;
	TArray<FFrozenPiece> Frozen;
	double FrozenSince = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<UTOLWorldSaveGame> PendingRestore;

	FDelegateHandle LevelAddedHandle;
	FTSTicker::FDelegateHandle FrozenTicker;
};

/** Cutting internals shared with the save code (defined in TOLCutTraceComponent.cpp / TOLTreeLeafSubsystem.cpp). */
namespace TOLCutRestore
{
	void RebuildCollision(UProceduralMeshComponent* Mesh);
	void ApplyMass(UProceduralMeshComponent* Mesh, const UTOLCutMeshData* Data);
	void RefreshMarks(UProceduralMeshComponent* Mesh, UTOLCutMeshData* Data, UMaterialInterface* Material);
	/** A leaf exactly like the cutting code makes them (visual only, LeafTag), attached to Parent. */
	UStaticMeshComponent* AddLeaf(UPrimitiveComponent* Parent, UStaticMesh* Mesh, UMaterialInterface* Material, const FTransform& Relative);
}
