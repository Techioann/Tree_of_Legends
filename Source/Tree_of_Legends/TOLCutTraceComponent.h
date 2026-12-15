#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/HitResult.h"
#include "Engine/DataTable.h"
#include "Engine/NetSerialization.h"
#include "UObject/ObjectKey.h"
#include "TOLCutMeshData.h"
#include "TOLCutTraceComponent.generated.h"

class UPrimitiveComponent;
class ATOLCutFragment;
class UMaterialInterface;
class UStaticMesh;

USTRUCT(BlueprintType)
struct FTOLDormantTreeProfile
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	FTOLTreeMeshConfiguration Model;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting")
	FDataTableRowHandle TreeData;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting", meta=(ClampMin="0.001"))
	double ResistanceMultiplier = 1.0;
	/** Minor currency units per cubic metre. 0 = use the DT_Tree "Price Per M3" column (coins) instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Value", meta=(ClampMin="0"))
	int64 UnitPricePerM3Minor = 0;
};

USTRUCT(BlueprintType)
struct FTOLChopResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	bool bApplied = false;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	bool bTreeCut = false;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	bool bToolBroken = false;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FGuid CutId;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	double ProgressGain = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	double ProgressNormalized = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	double DurabilityLoss = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	double DurabilityRemaining = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FVector WorldPlanePoint = FVector::ZeroVector;
};

/** A contact point and a plane perpendicular to the hit tree segment, before any mesh modification. */
USTRUCT(BlueprintType)
struct FTOLCutTraceResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	bool bValidTreeHit = false;

	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FHitResult Hit;

	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FVector LocalHitPoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FVector LocalPlanePoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FVector LocalPlaneNormal = FVector::UpVector;

	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FVector WorldPlanePoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	FVector WorldPlaneNormal = FVector::UpVector;

	UPROPERTY(BlueprintReadOnly, Category="Cutting")
	double DistanceAlongTrunkLocal = 0.0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTOLCutTraceCompleted, const FTOLCutTraceResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTOLChopCompleted, const FTOLChopResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTOLSegmentCutCompleted,
	const FTOLCutTraceResult&, Result, ATOLCutFragment*, Fragment);

/** Reusable trace and cut-plane calculation for the existing tree Blueprint. */
UCLASS(ClassGroup=(Cutting), meta=(BlueprintSpawnableComponent))
class TREE_OF_LEGENDS_API UTOLCutTraceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTOLCutTraceComponent();
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Optional per-mesh overrides (exact Static Mesh references). Normally leave empty: trees are
	 * configured by TreeTable rows, and resolved rows are appended here at runtime. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cutting|Activation")
	TArray<FTOLDormantTreeProfile> DormantTreeProfiles;
	/** DT_Tree (row type FTOLTreeRow). Empty = DefaultTreeData's table. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Activation")
	TObjectPtr<UDataTable> TreeTable;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Activation")
	TObjectPtr<AActor> LastActivatedTree;

	/** The existing BP_Tree_Procedural class; configure on B_Character. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Target")
	TSubclassOf<AActor> CuttableTreeClass;

	/** Reference direction for orienting preserved segment centerlines; SM_Tree's trunk runs along local +Z. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Target")
	FVector TrunkAxisLocal = FVector::UpVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Trace", meta=(ClampMin="1.0"))
	float TraceDistance = 350.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Trace")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Debug")
	bool bDrawDebug = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Debug", meta=(ClampMin="0.0"))
	float DebugDuration = 3.0f;

	/** Existing IA_Cutting path calls TraceCutFromPlayerView. Keep the Blueprint
	 * graph intact and apply one chop for each valid button press. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Geometry")
	bool bCutOnValidTrace = true;

	/** Uses the existing DT_Axe schema: chop damage and require level (prototype tier). Replicated (the server
	 * equips; every machine shows the row's mesh and material on the "Axe" component). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing=OnRep_AxeData, Category="Cutting|Axe")
	FDataTableRowHandle AxeData;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Material")
	FDataTableRowHandle DefaultTreeData;
	/** Server authoritative; replicated to the owning player (axe HUD). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category="Cutting|Axe", meta=(ClampMin="0.0"))
	double ToolDurability = 100.0;
	/** Durability a newly bought axe starts with. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Axe", meta=(ClampMin="1.0"))
	double NewAxeDurability = 100.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Axe", meta=(ClampMin="0.0"))
	double DurabilityLossPerHit = 1.0;
	/** Each missing tier multiplies progress by this factor, without integer rounding. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Axe", meta=(ClampMin="0.001", ClampMax="1.0"))
	double WeakToolEfficiency = 0.1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Axe", meta=(ClampMin="0.0"))
	double ExtraWearPerMissingTier = 3.0;
	/** Group by distance along the segment in world centimetres; opposite sides share a cut. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Progress", meta=(ClampMin="0.0"))
	double CutMergeDistance = 8.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Progress", meta=(ClampMin="0.0"))
	double MinimumPieceLength = 10.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Progress")
	TObjectPtr<UMaterialInterface> CutMarkMaterial;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Progress")
	FTOLChopResult LastChopResult;
	UPROPERTY(BlueprintAssignable, Category="Cutting")
	FTOLChopCompleted OnChopCompleted;

	/** Optional cross-section material; falls back to the hit section's material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutting|Geometry")
	TObjectPtr<UMaterialInterface> CutFaceMaterial;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Cutting|Geometry")
	TObjectPtr<ATOLCutFragment> LastCutFragment;

	UPROPERTY(BlueprintAssignable, Category="Cutting")
	FTOLCutTraceCompleted OnCutTraceCompleted;

	UPROPERTY(BlueprintAssignable, Category="Cutting")
	FTOLSegmentCutCompleted OnSegmentCutCompleted;

	/** Traces from the owning player's view, ignoring the owner. Returns true only for a configured tree. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Trace")
	bool TraceCutFromPlayerView(FTOLCutTraceResult& OutResult);

	/** Shared axe-hit path: activates dormant trees only after a successful positive chop. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Activation")
	bool ApplyTreeHit(const FHitResult& Hit, FTOLCutTraceResult& OutTrace, FTOLChopResult& OutChop);

	/** Can also consume a hit supplied by an axe animation or another Blueprint. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Trace")
	bool ComputeCutPlaneFromHit(const FHitResult& Hit, FTOLCutTraceResult& OutResult) const;

	/** Slices the connected body using the hit segment axis, including previous caps. The source keeps the root half;
	 * the detached half becomes a simulated actor. Returns false without changing the
	 * source if the plane does not create two nonempty, capped halves. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Geometry")
	bool CutHitSegment(const FTOLCutTraceResult& Cut, ATOLCutFragment*& OutFragment);

	/** Adds progress and spends durability once. Geometry changes only at the threshold. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Progress")
	bool ApplyChop(const FTOLCutTraceResult& Cut, FTOLChopResult& OutResult);
	/** Inventory/Blueprint runtime entry point; equipping explicitly supplies saved durability. Server only in
	 * multiplayer (clients buy through BuyAxe). Also shows the row's Mesh/Material on the "Axe" component. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Axe")
	bool EquipAxe(FDataTableRowHandle Row, double RemainingDurability);

	/** Shop: pays the row's Cost from BPC_PlayerStats "Money Current" and equips the axe (on the server). */
	UFUNCTION(BlueprintCallable, Category="Cutting|Axe")
	void BuyAxe(FDataTableRowHandle Row);

	/** Shop: pays the equipped axe's "Repair Cost" (DT_Axe; missing column = free) and restores full durability
	 * (on the server). Rejected when the axe is already full or the player can't afford it. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Axe")
	void RepairAxe();

	/** Full durability of the equipped axe: DT_Axe "Durability", else NewAxeDurability. */
	UFUNCTION(BlueprintPure, Category="Cutting|Axe")
	double GetAxeMaxDurability() const;

	/** Price to repair the equipped axe now: DT_Axe "Repair Cost" (the price at 0 durability) times the missing part of
	 * its durability, rounded up to cents (0 when the column or the axe is missing, or the axe is not worn). */
	UFUNCTION(BlueprintPure, Category="Cutting|Axe")
	double GetAxeRepairCost() const;

	/** Shop slot button for DT_Axe row Row: "BUY" / "FREE" for other axes; for the equipped one "REPAIR $5" /
	 * "REPAIR FREE" while worn, "EQUIPPED" when full. bEnabled also checks the player's money. */
	UFUNCTION(BlueprintPure, Category="Cutting|Axe")
	void GetShopSlotState(FDataTableRowHandle Row, FText& ButtonText, bool& bEnabled) const;

	/** Shop slot button pressed: repairs the equipped axe, otherwise buys Row. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Axe")
	void ShopSlotPressed(FDataTableRowHandle Row);

	/** Shows (axe in hand) or hides (empty hand) the "Axe" component on every machine. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Axe")
	void SetAxeInHand(bool bInHand);

	/** Multiplayer: a client's chop, traced again on the server from the client's view. */
	UFUNCTION(Server, Reliable)
	void ServerChop(FVector_NetQuantize100 TraceStart, FVector_NetQuantizeNormal Direction);
	UFUNCTION(Server, Reliable)
	void ServerSetAxeInHand(bool bInHand);
	UFUNCTION(Server, Reliable)
	void ServerBuyAxe(FDataTableRowHandle Row);
	UFUNCTION(Server, Reliable)
	void ServerRepairAxe();
	/** Applies to future activations only; never reprices existing trees/fragments. */
	UFUNCTION(BlueprintCallable, Category="Cutting|Value")
	bool SetDormantTreeUnitPrice(UStaticMesh* Model, int64 PricePerM3Minor);

	UFUNCTION(BlueprintPure, Category="Cutting|Activation")
	UDataTable* GetTreeTable() const;

	/** Editor: adds a TreeTable row Tree_<X> for every SM_Tree_<X> mesh that has none, and fills empty Mesh
	 * columns of matching rows. Same as the console command TOL.SyncTreeTable. Save DT_Tree afterwards. */
	UFUNCTION(CallInEditor, Category="Cutting|Activation")
	void SyncTreeTable();

	/** Returns the number of rows added or linked, or -1 if the table cannot be synced. */
	static int32 SyncTreeTableWithMeshes(UDataTable* Table, FName TemplateRow);

	/** Read-only lookup (explicit profile, else TreeTable) without caching; used by the editor leaf preview. */
	bool FindTreeModel(UStaticMesh* Mesh, FTOLTreeMeshConfiguration& OutModel) const;

private:
	/** Axe in hand, as seen by everyone else (the owner applies its own toggles immediately). */
	UPROPERTY(ReplicatedUsing=OnRep_AxeInHand)
	bool bNetAxeInHand = true;
	UFUNCTION()
	void OnRep_AxeInHand();
	UFUNCTION()
	void OnRep_AxeData();
	void ApplyAxeVisual();
	/** Trace from a view and apply the chop (server / standalone). */
	bool TraceAndChop(const FVector& TraceStart, const FVector& TraceEnd, FTOLCutTraceResult& OutResult);
	double LastServerChopTime = -1.0;

	/** Fills empty AxeData/DefaultTreeData tables from UTOLCutSettings; reports loudly if the axe row is missing. */
	void ResolveDefaultTables();
	/** Explicit profile, else a profile built from TreeTable (and cached). INDEX_NONE = not a tree or ambiguous. */
	int32 ResolveTreeProfileIndex(const UStaticMesh* Mesh);
	int32 FindTreeProfileIndex(const UStaticMesh* Mesh) const;
	bool BuildProfileFromTable(UStaticMesh* Mesh, FTOLDormantTreeProfile& OutProfile) const;
	TSet<TObjectKey<UStaticMesh>> NonTreeMeshes;
	bool CalculateChopValues(FDataTableRowHandle Material, double Resistance,
		double& OutGain, double& OutWear, double& OutHealth) const;
	bool TryActivateTree(const FHitResult& Hit, FTOLCutTraceResult& OutTrace, FTOLChopResult& OutChop);
	bool bDeferChopNotifications = false;
	bool SliceAtPlane(const FTOLCutTraceResult& Contact, const FVector& WorldPlanePoint, ATOLCutFragment*& OutFragment);
	void DrawCutDebug(const FVector& TraceStart, const FVector& TraceEnd, const FTOLCutTraceResult& Result) const;
};
