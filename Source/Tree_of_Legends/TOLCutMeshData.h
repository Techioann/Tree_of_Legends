#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataTable.h"
#include "TOLCutMeshData.generated.h"

/** Centerline in the procedural mesh's local space. Preserved through subsequent cuts. */
USTRUCT(BlueprintType)
struct FTOLCutSegment
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	FVector Start = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	FVector End = FVector::UpVector;
};

UENUM(BlueprintType)
enum class ETOLCutSegmentMode : uint8
{
	Automatic,
	Authored
};

/** Segment coordinates use the selected static mesh's local space (LOD 0). */
USTRUCT(BlueprintType)
struct FTOLTreeMeshConfiguration
{
	GENERATED_BODY()
	/** Empty preserves SourceTree's existing mesh, including SM_Tree. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	TObjectPtr<class UStaticMesh> Mesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	ETOLCutSegmentMode SegmentMode = ETOLCutSegmentMode::Automatic;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	TArray<FTOLCutSegment> AuthoredSegments;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	FVector TrunkAxisLocal = FVector::UpVector;
};

USTRUCT(BlueprintType)
struct FTOLActiveCut
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FGuid Id;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	int32 SegmentIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FVector LocalPlanePoint = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FVector AxisLocal = FVector::UpVector;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	double Progress = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	double RequiredProgress = 1.0;
};

/**
 * Optional authored centerlines; generated from straight mesh rails when absent.
 *
 * Multiplayer: only the server cuts. Each piece has a NetId; NetRevision goes up whenever its geometry changes, and
 * the server streams the piece's geometry snapshot to every client (UTOLForestNetSubsystem / UTOLPlayerForestComponent),
 * which rebuilds the same mesh on the replicated actor. Cut progress (grooves) replicates as NetActiveCuts.
 */
UCLASS(ClassGroup=(Cutting), meta=(BlueprintSpawnableComponent))
class TREE_OF_LEGENDS_API UTOLCutMeshData : public UActorComponent
{
	GENERATED_BODY()
public:
	UTOLCutMeshData();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Stable id of this piece across the network (server assigned). */
	UPROPERTY(ReplicatedUsing=OnRep_NetId, Transient)
	FGuid NetId;
	/** Geometry version; 0 = untouched level tree that every machine builds itself. */
	UPROPERTY(ReplicatedUsing=OnRep_NetRevision, Transient)
	int32 NetRevision = 0;
	/** Server copy of ActiveCuts for clients (snapshots may arrive later than newer cut progress). */
	UPROPERTY(ReplicatedUsing=OnRep_NetActiveCuts, Transient)
	TArray<FTOLActiveCut> NetActiveCuts;
	/** Client: revision of the snapshot that was applied to this piece. */
	int32 AppliedNetRevision = 0;

	/** Server: geometry changed (cut, activation, loaded from a save); clients get a new snapshot. */
	void PublishNetGeometry();
	/** Server: cut progress changed. */
	void PublishNetCuts();

	/** Server: the player who last cut or carried this piece (gets the money when it is sold). */
	void SetLastHolder(class APawn* Pawn);
	/** The player credited for selling Piece: last carrier/cutter, else the first local player. */
	UFUNCTION(BlueprintPure, Category="Cutting|Value", meta=(DefaultToSelf="Piece"))
	static class APawn* GetCreditedPawn(AActor* Piece);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cutting|Model")
	FTOLTreeMeshConfiguration Model;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Validation")
	FString ValidationMessage;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Validation")
	bool bSegmentsValid = false;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Validation")
	bool bGeometryModified = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	TArray<FTOLCutSegment> Segments;

	/** Existing DT_Tree row. Empty uses the cutting component's default row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Material")
	FDataTableRowHandle TreeData;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Material", meta=(ClampMin="0.001"))
	double ResistanceMultiplier = 1.0;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting")
	TArray<FTOLActiveCut> ActiveCuts;
	UPROPERTY(Transient)
	TObjectPtr<class UProceduralMeshComponent> CutMarks;

	/** 100 minor units = one displayed coin. Zero leaves the price unconfigured. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cutting|Value", meta=(ClampMin="0"))
	int64 UnitPricePerM3Minor = 0;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Value")
	double VolumeM3 = 0;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Value")
	int64 ValueMinor = 0;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Value")
	bool bValuationValid = false;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Value")
	FString ValuationMessage;

	UFUNCTION(BlueprintCallable, Category="Cutting|Value")
	static bool MeasureMeshVolume(class UProceduralMeshComponent* Mesh, double& OutVolumeM3, FString& OutError);
	/** Pricing may be configured only before the first chop; it never refills a fragment's value. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Value")
	bool ConfigureValuation(int64 PricePerM3Minor, FString& OutError);
	UFUNCTION(BlueprintPure, Category="Cutting|Value")
	FText GetValueText() const;
	void CommitSplitValuation(UTOLCutMeshData* Fragment, double KeptVolume, double DetachedVolume);

	/** Runtime configuration; refuses to change material while cuts are in progress. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Material")
	bool ConfigureMaterial(FDataTableRowHandle MaterialRow, double Resistance = 1.0);
	UFUNCTION(BlueprintCallable, Category="Cutting|Progress")
	void CancelAllCuts();

	/** Commits a validated model atomically. Rejects reconfiguration after any chop/slice. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Model")
	bool InitializeTree(class UStaticMeshComponent* SourceTree,
		class UProceduralMeshComponent* ProceduralTree, FString& OutError);
	/** Runtime alternative to editing the Blueprint's model defaults. Rolls back on failure. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Model")
	bool ConfigureModel(const FTOLTreeMeshConfiguration& Configuration,
		class UStaticMeshComponent* SourceTree, class UProceduralMeshComponent* ProceduralTree, FString& OutError);
	UFUNCTION(BlueprintCallable, Category="Cutting|Validation")
	bool ValidateTreeConfiguration(class UStaticMeshComponent* SourceTree, FString& OutError) const;

	/** Segments a model would use once activated (authored, or detected from LOD 0). Empty if unreadable. */
	static TArray<FTOLCutSegment> ComputeModelSegments(class UStaticMesh* Mesh, const FTOLTreeMeshConfiguration& Configuration);

	bool EnsureSegments(class UProceduralMeshComponent* Mesh);
	void MarkChopped() { bHasBeenChopped = true; }
	void MarkGeometryModified() { bGeometryModified = true; bHasBeenChopped = true; }
	void InheritBinding(const UTOLCutMeshData* Parent, class UProceduralMeshComponent* FragmentMesh);
	FVector GetTrunkAxis(const FVector& LegacyAxis) const;
	class UProceduralMeshComponent* GetBoundMesh() const { return BoundMesh.Get(); }

private:
	/** Save games read and restore the binding below (TOLWorldSave.cpp). */
	friend struct FTOLCutMeshDataSaveAccess;
	static TArray<FTOLCutSegment> DetectSegments(class UProceduralMeshComponent* Mesh);
	static bool ValidateSegments(const TArray<FTOLCutSegment>& InSegments,
		class UProceduralMeshComponent* Mesh, FString& OutError);
	uint32 ConfigurationHash() const;
	bool CheckBinding(class UProceduralMeshComponent* Mesh);
	UFUNCTION()
	void OnRep_NetId();
	UFUNCTION()
	void OnRep_NetRevision();
	UFUNCTION()
	void OnRep_NetActiveCuts();
	TWeakObjectPtr<class APawn> LastHolder;
	UPROPERTY(Transient)
	TObjectPtr<class UStaticMesh> BoundSourceMesh;
	UPROPERTY(Transient)
	TObjectPtr<class UStaticMeshComponent> BoundSource;
	UPROPERTY(Transient)
	TObjectPtr<class UProceduralMeshComponent> BoundMesh;
	uint32 BoundConfigurationHash = 0;
	bool bHasBeenChopped = false;
	bool bFragment = false;
	bool bModelConfigured = false;
};
