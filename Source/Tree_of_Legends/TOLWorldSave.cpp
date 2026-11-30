#include "TOLWorldSave.h"

#include "CollisionQueryParams.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Compression.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "TOLCutFragment.h"
#include "TOLCutTraceComponent.h"
#include "TOLForestNet.h"
#include "TOLTreeActivationSubsystem.h"
#include "TOLTreeLeafSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogTOLWorldSave, Log, All);

/** Reads and restores UTOLCutMeshData's private binding state (friend of UTOLCutMeshData). */
struct FTOLCutMeshDataSaveAccess
{
	static bool IsChopped(const UTOLCutMeshData* Data) { return Data->bHasBeenChopped; }
	static bool IsModelConfigured(const UTOLCutMeshData* Data) { return Data->bModelConfigured; }

	static void Export(const UTOLCutMeshData* Data, FTOLSavedCutPiece& Piece)
	{
		Piece.Model = Data->Model;
		Piece.Segments = Data->Segments;
		Piece.TreeData = Data->TreeData;
		Piece.ResistanceMultiplier = Data->ResistanceMultiplier;
		Piece.ActiveCuts = Data->ActiveCuts;
		Piece.UnitPricePerM3Minor = Data->UnitPricePerM3Minor;
		Piece.VolumeM3 = Data->VolumeM3;
		Piece.ValueMinor = Data->ValueMinor;
		Piece.bValuationValid = Data->bValuationValid;
		Piece.ValuationMessage = Data->ValuationMessage;
		Piece.bModelConfigured = Data->bModelConfigured;
		Piece.bGeometryModified = Data->bGeometryModified;
		Piece.bChopped = Data->bHasBeenChopped;
		Piece.BoundSourceMesh = FSoftObjectPath(Data->BoundSourceMesh.Get());
	}

	/** Cut progress, value and chopped flags; the geometry binding is set by the callers below. */
	static void ImportState(UTOLCutMeshData* Data, const FTOLSavedCutPiece& Piece)
	{
		Data->ActiveCuts = Piece.ActiveCuts;
		Data->UnitPricePerM3Minor = Piece.UnitPricePerM3Minor;
		Data->VolumeM3 = Piece.VolumeM3;
		Data->ValueMinor = Piece.ValueMinor;
		Data->bValuationValid = Piece.bValuationValid;
		Data->ValuationMessage = Piece.ValuationMessage;
		Data->bGeometryModified = Piece.bGeometryModified;
		Data->bHasBeenChopped = Piece.bChopped || Piece.bGeometryModified || !Piece.ActiveCuts.IsEmpty();
	}

	/** After ConfigureModel bound the tree to its fresh model, put the saved cut state on top. */
	static void RestoreTree(UTOLCutMeshData* Data, const FTOLSavedCutPiece& Piece)
	{
		if (!Piece.Segments.IsEmpty()) Data->Segments = Piece.Segments;
		ImportState(Data, Piece);
		Data->BoundConfigurationHash = Data->ConfigurationHash();
		Data->bSegmentsValid = true;
	}

	/** Same binding as InheritBinding gives a freshly cut log, rebuilt from the saved values. */
	static void RestoreFragment(UTOLCutMeshData* Data, const FTOLSavedCutPiece& Piece, UProceduralMeshComponent* Mesh)
	{
		Data->Segments = Piece.Segments;
		Data->TreeData = Piece.TreeData;
		Data->ResistanceMultiplier = Piece.ResistanceMultiplier;
		Data->Model = Piece.Model;
		Data->bModelConfigured = Piece.bModelConfigured;
		Data->BoundSourceMesh = Cast<UStaticMesh>(Piece.BoundSourceMesh.TryLoad());
		Data->BoundSource = nullptr;
		Data->BoundMesh = Mesh;
		Data->bFragment = true;
		ImportState(Data, Piece);
		Data->MarkGeometryModified();
		Data->BoundConfigurationHash = Data->ConfigurationHash();
		Data->bSegmentsValid = true;
		Data->ValidationMessage = TEXT("Segment binding restored from a save game.");
	}
};

namespace
{
	// Sections are stored as a compact binary blob: a tree has thousands of vertices, and tagged property
	// serialization would write every field name for each one.
	constexpr int32 MaxSections = 256;
	constexpr int32 MaxVertices = 8 * 1024 * 1024;
	// Foliage and Static Mesh Actor sources are matched by position (instance indices are not stable).
	constexpr double SourceMatchDistanceSq = 4.0; // 2 cm

	void WriteGeometry(UProceduralMeshComponent* Mesh, TArray<uint8>& Out, int32& OutRawSize)
	{
		TArray<uint8> Raw;
		FMemoryWriter Ar(Raw);
		int32 NumSections = Mesh->GetNumSections();
		Ar << NumSections;
		for (int32 S = 0; S < NumSections; ++S)
		{
			const FProcMeshSection* Section = Mesh->GetProcMeshSection(S);
			uint8 Flags = Section ? uint8((Section->bEnableCollision ? 1 : 0) | (Section->bSectionVisible ? 2 : 0)) : 0;
			int32 NumVertices = Section ? Section->ProcVertexBuffer.Num() : 0;
			Ar << Flags << NumVertices;
			for (int32 V = 0; V < NumVertices; ++V)
			{
				const FProcMeshVertex& Vertex = Section->ProcVertexBuffer[V];
				// Positions stay double: the cutting code welds and matches cap vertices by position.
				FVector Position = Vertex.Position;
				FVector3f Normal(Vertex.Normal), Tangent(Vertex.Tangent.TangentX);
				uint8 Flip = Vertex.Tangent.bFlipTangentY ? 1 : 0;
				FColor Color = Vertex.Color;
				FVector2f UV0(Vertex.UV0), UV1(Vertex.UV1), UV2(Vertex.UV2), UV3(Vertex.UV3);
				Ar << Position << Normal << Tangent << Flip << Color << UV0 << UV1 << UV2 << UV3;
			}
			TArray<uint32> Indices = Section ? Section->ProcIndexBuffer : TArray<uint32>();
			Ar << Indices;
		}
		int32 Compressed = FCompression::CompressMemoryBound(NAME_Oodle, Raw.Num());
		Out.SetNumUninitialized(Compressed);
		if (FCompression::CompressMemory(NAME_Oodle, Out.GetData(), Compressed, Raw.GetData(), Raw.Num()))
		{
			Out.SetNum(Compressed);
			OutRawSize = Raw.Num();
		}
		else
		{
			Out = MoveTemp(Raw);
			OutRawSize = 0; // stored uncompressed
		}
	}

	bool ReadGeometry(const FTOLSavedCutPiece& Piece, TArray<FProcMeshSection>& Out)
	{
		TArray<uint8> Raw;
		if (Piece.GeometryRawSize > 0)
		{
			Raw.SetNumUninitialized(Piece.GeometryRawSize);
			if (!FCompression::UncompressMemory(NAME_Oodle, Raw.GetData(), Raw.Num(), Piece.Geometry.GetData(), Piece.Geometry.Num()))
				return false;
		}
		else Raw = Piece.Geometry;
		FMemoryReader Ar(Raw);
		int32 NumSections = 0;
		Ar << NumSections;
		if (Ar.IsError() || NumSections <= 0 || NumSections > MaxSections) return false;
		Out.SetNum(NumSections);
		for (FProcMeshSection& Section : Out)
		{
			uint8 Flags = 0;
			int32 NumVertices = 0;
			Ar << Flags << NumVertices;
			if (Ar.IsError() || NumVertices < 0 || NumVertices > MaxVertices) return false;
			Section.bEnableCollision = (Flags & 1) != 0;
			Section.bSectionVisible = (Flags & 2) != 0;
			Section.SectionLocalBox.Init();
			Section.ProcVertexBuffer.SetNum(NumVertices);
			for (FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
			{
				FVector Position;
				FVector3f Normal, Tangent;
				uint8 Flip = 0;
				FColor Color;
				FVector2f UV0, UV1, UV2, UV3;
				Ar << Position << Normal << Tangent << Flip << Color << UV0 << UV1 << UV2 << UV3;
				Vertex.Position = Position;
				Vertex.Normal = FVector(Normal);
				Vertex.Tangent = FProcMeshTangent(FVector(Tangent), Flip != 0);
				Vertex.Color = Color;
				Vertex.UV0 = FVector2D(UV0); Vertex.UV1 = FVector2D(UV1); Vertex.UV2 = FVector2D(UV2); Vertex.UV3 = FVector2D(UV3);
				Section.SectionLocalBox += Position;
			}
			Ar << Section.ProcIndexBuffer;
			if (Ar.IsError() || Section.ProcIndexBuffer.Num() % 3 != 0) return false;
			for (const uint32 Index : Section.ProcIndexBuffer)
				if (Index >= uint32(NumVertices)) return false;
		}
		return !Ar.IsError();
	}

	/** A save must point at an asset; a runtime material instance is saved as the asset it was made from. */
	FSoftObjectPath MaterialPath(UMaterialInterface* Material)
	{
		while (const UMaterialInstanceDynamic* Dynamic = Cast<UMaterialInstanceDynamic>(Material)) Material = Dynamic->Parent;
		return Material && Material->IsAsset() ? FSoftObjectPath(Material) : FSoftObjectPath();
	}

	UMaterialInterface* LoadMaterial(const FSoftObjectPath& Path)
	{
		return Path.IsNull() ? nullptr : Cast<UMaterialInterface>(Path.TryLoad());
	}

	bool IsLeaf(const UStaticMeshComponent* Mesh)
	{
		return Mesh && (Mesh->IsA<UInstancedStaticMeshComponent>() || Mesh->ComponentHasTag(UTOLTreeLeafSubsystem::LeafTag));
	}

	/** The hidden Static Mesh Component of a procedural tree (not one of its leaves). */
	UStaticMeshComponent* FindSourceMesh(const AActor* Tree)
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Tree);
		for (UStaticMeshComponent* Mesh : Meshes)
			if (!IsLeaf(Mesh)) return Mesh;
		return nullptr;
	}

	void SetSections(UProceduralMeshComponent* Mesh, TArray<FProcMeshSection>& Sections, const TArray<FSoftObjectPath>& Materials, bool bLog)
	{
		Mesh->ClearAllMeshSections();
		for (int32 S = 0; S < Sections.Num(); ++S)
		{
			if (bLog) { Sections[S].bEnableCollision = true; Sections[S].bSectionVisible = true; } // as SliceAtPlane makes logs
			Mesh->SetProcMeshSection(S, Sections[S]);
			if (Materials.IsValidIndex(S))
				if (UMaterialInterface* Material = LoadMaterial(Materials[S])) Mesh->SetMaterial(S, Material);
		}
	}

	void RestoreLeaves(UProceduralMeshComponent* Mesh, const TArray<FTOLSavedLeaf>& Leaves)
	{
		for (const FTOLSavedLeaf& Leaf : Leaves)
			TOLCutRestore::AddLeaf(Mesh, Cast<UStaticMesh>(Leaf.Mesh.TryLoad()), LoadMaterial(Leaf.Material), Leaf.Relative);
	}

	/** Leaf components attached to a piece (not the dormant instanced leaves). */
	void ClearLeaves(UProceduralMeshComponent* Mesh)
	{
		TArray<USceneComponent*> Children = Mesh->GetAttachChildren();
		for (USceneComponent* Child : Children)
		{
			UStaticMeshComponent* Leaf = Cast<UStaticMeshComponent>(Child);
			if (IsValid(Leaf) && !Leaf->IsA<UInstancedStaticMeshComponent>() && Leaf->ComponentHasTag(UTOLTreeLeafSubsystem::LeafTag))
				Leaf->DestroyComponent();
		}
	}

	/** Geometry, materials, leaves, physics and cut state of one piece (the shared part of a save and a net snapshot). */
	void CapturePieceState(AActor* Actor, UTOLCutMeshData* Data, UProceduralMeshComponent* Mesh, FTOLSavedCutPiece& Piece)
	{
		Piece.bFragment = Actor->IsA<ATOLCutFragment>();
		FTOLCutMeshDataSaveAccess::Export(Data, Piece);
		WriteGeometry(Mesh, Piece.Geometry, Piece.GeometryRawSize);
		for (int32 S = 0; S < Mesh->GetNumSections(); ++S) Piece.SectionMaterials.Add(MaterialPath(Mesh->GetMaterial(S)));
		Piece.bSimulating = Mesh->IsSimulatingPhysics();
		if (Piece.bSimulating)
		{
			Piece.LinearVelocity = Mesh->GetPhysicsLinearVelocity();
			Piece.AngularVelocityRad = Mesh->GetPhysicsAngularVelocityInRadians();
		}
		for (USceneComponent* Child : Mesh->GetAttachChildren())
		{
			const UStaticMeshComponent* Leaf = Cast<UStaticMeshComponent>(Child);
			if (!IsValid(Leaf) || Leaf->IsA<UInstancedStaticMeshComponent>() || !Leaf->ComponentHasTag(UTOLTreeLeafSubsystem::LeafTag)) continue;
			FTOLSavedLeaf& Saved = Piece.Leaves.AddDefaulted_GetRef();
			Saved.Mesh = FSoftObjectPath(Leaf->GetStaticMesh());
			Saved.Material = MaterialPath(Leaf->GetMaterial(0));
			Saved.Relative = Leaf->GetRelativeTransform();
		}
		if (Piece.bFragment) Piece.Transform = Mesh->GetComponentTransform();
		else
		{
			Piece.TreeClass = FSoftClassPath(Actor->GetClass());
			Piece.Tags = Actor->Tags;
			Piece.Transform = Actor->GetActorTransform();
			if (const UStaticMeshComponent* Source = FindSourceMesh(Actor))
				for (int32 M = 0; M < Source->GetNumMaterials(); ++M) Piece.SourceMaterials.Add(MaterialPath(Source->GetMaterial(M)));
		}
	}

	/** The procedural mesh that carries a piece's geometry (not its cut-mark overlay). */
	UProceduralMeshComponent* FindPieceMesh(UTOLCutMeshData* Data)
	{
		if (UProceduralMeshComponent* Bound = Data->GetBoundMesh()) return Bound;
		if (const ATOLCutFragment* Fragment = Cast<ATOLCutFragment>(Data->GetOwner())) return Fragment->CutMesh;
		TInlineComponentArray<UProceduralMeshComponent*> Meshes(Data->GetOwner());
		for (UProceduralMeshComponent* Mesh : Meshes)
			if (Mesh != Data->CutMarks) return Mesh;
		return nullptr;
	}

	APawn* LocalPawn(const UWorld* World)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		return Controller ? Controller->GetPawn() : nullptr;
	}

	/** The player's cutting component: tree models for leaf removal, and the cut-mark material. */
	const UTOLCutTraceComponent* FindCutter(const UWorld* World)
	{
		const APawn* Pawn = LocalPawn(World);
		const UTOLCutTraceComponent* Cutter = Pawn ? Pawn->FindComponentByClass<UTOLCutTraceComponent>() : nullptr;
		return Cutter ? Cutter : GetDefault<UTOLCutTraceComponent>();
	}
}

// ---------------------------------------------------------------------------------------------------------------

UTOLWorldStateSubsystem* UTOLWorldStateSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UTOLWorldStateSubsystem>() : nullptr;
}

void UTOLWorldStateSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &UTOLWorldStateSubsystem::OnLevelAdded);
}

void UTOLWorldStateSubsystem::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
	if (FrozenTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(FrozenTicker);
	FrozenTicker.Reset();
	Super::Deinitialize();
}

void UTOLWorldStateSubsystem::TrackWorld(UWorld* World)
{
	if (TrackedWorld.Get() == World) return;
	Tracked.Reset();
	Frozen.Reset();
	TrackedWorld = World;
}

void UTOLWorldStateSubsystem::RecordActivation(UWorld* World, const UStaticMeshComponent* Source, const FTransform& SourceTransform, AActor* Tree)
{
	if (!World || !Source || !Source->GetStaticMesh()) return;
	TrackWorld(World);
	FTrackedSource& Entry = Tracked.AddDefaulted_GetRef();
	Entry.Mesh = FSoftObjectPath(Source->GetStaticMesh());
	Entry.Transform = SourceTransform;
	Entry.Tree = Tree;
	// Clients remove the same dormant tree once the cut tree reaches them.
	if (UTOLForestNetSubsystem* Forest = World->GetSubsystem<UTOLForestNetSubsystem>())
	{
		const UTOLCutMeshData* Data = Tree ? Tree->FindComponentByClass<UTOLCutMeshData>() : nullptr;
		Forest->AddRemoval(Entry.Mesh, SourceTransform.GetLocation(), Data ? Data->NetId : FGuid());
	}
}

UTOLWorldSaveGame* UTOLWorldStateSubsystem::Capture(UWorld* World)
{
	UTOLWorldSaveGame* Save = Cast<UTOLWorldSaveGame>(UGameplayStatics::CreateSaveGameObject(UTOLWorldSaveGame::StaticClass()));
	if (!Save || !World) return nullptr;
	Save->MapName = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());

	TMap<const AActor*, int32> PieceOf;
	TSet<FName> LevelTreeNames;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed()) continue;
		UTOLCutMeshData* Data = Actor->FindComponentByClass<UTOLCutMeshData>();
		UProceduralMeshComponent* Mesh = Data ? Data->GetBoundMesh() : nullptr;
		if (!IsValid(Mesh) || Mesh->GetOwner() != Actor || Mesh->GetNumSections() == 0) continue;
		const bool bFragment = Actor->IsA<ATOLCutFragment>();
		// An untouched procedural tree is rebuilt by the level itself.
		if (!bFragment && !Data->bGeometryModified && Data->ActiveCuts.IsEmpty() && !FTOLCutMeshDataSaveAccess::IsChopped(Data)) continue;

		const int32 Index = Save->Pieces.Num();
		FTOLSavedCutPiece& Piece = Save->Pieces.AddDefaulted_GetRef();
		CapturePieceState(Actor, Data, Mesh, Piece);
		if (!bFragment)
		{
			// A cut procedural tree that was placed in the level: the level copy must go when this is restored.
			if (Actor->IsNetStartupActor())
			{
				FTOLRemovedTreeSource& Removed = Save->RemovedSources.AddDefaulted_GetRef();
				Removed.LevelActorName = Actor->GetFName();
				Removed.Transform = Actor->GetActorTransform();
				Removed.PieceIndex = Index;
				LevelTreeNames.Add(Actor->GetFName());
			}
		}
		PieceOf.Add(Actor, Index);
	}

	if (TrackedWorld.Get() == World)
		for (const FTrackedSource& Entry : Tracked)
		{
			if (!Entry.LevelActorName.IsNone() && LevelTreeNames.Contains(Entry.LevelActorName)) continue;
			FTOLRemovedTreeSource& Removed = Save->RemovedSources.AddDefaulted_GetRef();
			Removed.Mesh = Entry.Mesh;
			Removed.Transform = Entry.Transform;
			Removed.LevelActorName = Entry.LevelActorName;
			const int32* Piece = Entry.Tree.IsValid() ? PieceOf.Find(Entry.Tree.Get()) : nullptr;
			Removed.PieceIndex = Piece ? *Piece : INDEX_NONE;
		}

	int32 Logs = 0;
	for (const FTOLSavedCutPiece& Piece : Save->Pieces) Logs += Piece.bFragment ? 1 : 0;
	UE_LOG(LogTOLWorldSave, Log, TEXT("Captured forest of %s: %d cut trees, %d logs, %d removed trees."), *Save->MapName,
		Save->Pieces.Num() - Logs, Logs, Save->RemovedSources.Num());
	return Save;
}

int32 UTOLWorldStateSubsystem::RestorePending(UWorld* World)
{
	UTOLWorldSaveGame* Save = PendingRestore;
	PendingRestore = nullptr;
	if (!Save || !World) return 0;
	const FString MapName = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	if (Save->MapName != MapName)
	{
		UE_LOG(LogTOLWorldSave, Warning, TEXT("Forest save is for %s, not %s; the forest starts fresh."), *Save->MapName, *MapName);
		return 0;
	}
	TrackWorld(World);

	TArray<AActor*> Restored;
	int32 Failed = 0;
	for (const FTOLSavedCutPiece& Piece : Save->Pieces)
	{
		AActor* Actor = RestorePiece(World, Piece);
		Failed += Actor ? 0 : 1;
		Restored.Add(Actor);
	}
	for (const FTOLRemovedTreeSource& Removed : Save->RemovedSources)
	{
		FTrackedSource& Entry = Tracked.AddDefaulted_GetRef();
		Entry.Mesh = Removed.Mesh;
		Entry.Transform = Removed.Transform;
		Entry.LevelActorName = Removed.LevelActorName;
		Entry.Tree = Restored.IsValidIndex(Removed.PieceIndex) ? Restored[Removed.PieceIndex] : nullptr;
		// Players who join later get the same removals (level-placed trees are replicated actors: destroying them is enough).
		if (UTOLForestNetSubsystem* Forest = World->GetSubsystem<UTOLForestNetSubsystem>(); Forest && Removed.LevelActorName.IsNone())
		{
			const UTOLCutMeshData* Data = Entry.Tree.IsValid() ? Entry.Tree->FindComponentByClass<UTOLCutMeshData>() : nullptr;
			Forest->AddRemoval(Removed.Mesh, Removed.Transform.GetLocation(), Data ? Data->NetId : FGuid());
		}
	}
	ApplyRemovals(World, nullptr);

	if (!Frozen.IsEmpty() && !FrozenTicker.IsValid())
	{
		FrozenSince = FPlatformTime::Seconds();
		FrozenTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTOLWorldStateSubsystem::TickFrozen));
	}
	UE_LOG(LogTOLWorldSave, Log, TEXT("Restored forest of %s: %d of %d pieces (%d failed), %d removed trees."), *MapName,
		Save->Pieces.Num() - Failed, Save->Pieces.Num(), Failed, Save->RemovedSources.Num());
	return Save->Pieces.Num() - Failed;
}

AActor* UTOLWorldStateSubsystem::RestorePiece(UWorld* World, const FTOLSavedCutPiece& Piece)
{
	TArray<FProcMeshSection> Sections;
	if (!ReadGeometry(Piece, Sections))
	{
		UE_LOG(LogTOLWorldSave, Warning, TEXT("Skipped a saved %s: its geometry is damaged."), Piece.bFragment ? TEXT("log") : TEXT("tree"));
		return nullptr;
	}
	const UTOLCutTraceComponent* Cutter = FindCutter(World);
	UMaterialInterface* MarkMaterial = Cutter ? Cutter->CutMarkMaterial.Get() : nullptr;

	if (Piece.bFragment)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATOLCutFragment* Fragment = World->SpawnActor<ATOLCutFragment>(ATOLCutFragment::StaticClass(), Piece.Transform, Params);
		if (!Fragment || !Fragment->CutData) return nullptr;
		UTOLCutMeshData* Data = Fragment->CutData;
		FTOLCutMeshDataSaveAccess::RestoreFragment(Data, Piece, Fragment->CutMesh);
		SetSections(Fragment->CutMesh, Sections, Piece.SectionMaterials, /*bLog=*/true);
		RestoreLeaves(Fragment->CutMesh, Piece.Leaves);
		TOLCutRestore::RebuildCollision(Fragment->CutMesh);
		TOLCutRestore::ApplyMass(Fragment->CutMesh, Data);
		TOLCutRestore::RefreshMarks(Fragment->CutMesh, Data, MarkMaterial);
		// Physics starts once the ground under the log has streamed in (TickFrozen); before that it would fall through.
		if (Piece.bSimulating) Frozen.Add({Fragment->CutMesh, Piece.LinearVelocity, Piece.AngularVelocityRad});
		Data->PublishNetGeometry();
		return Fragment;
	}

	UClass* Class = Piece.TreeClass.TryLoadClass<AActor>();
	if (!Class)
	{
		UE_LOG(LogTOLWorldSave, Warning, TEXT("Skipped a saved tree: class %s not found."), *Piece.TreeClass.ToString());
		return nullptr;
	}
	// The same steps as UTOLCutTraceComponent::TryActivateTree, then the saved geometry and cut state on top.
	AActor* Tree = World->SpawnActorDeferred<AActor>(Class, Piece.Transform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn, ESpawnActorScaleMethod::OverrideRootScale);
	if (!Tree) return nullptr;
	Tree->SetActorHiddenInGame(true);
	Tree->SetActorEnableCollision(false);
	Tree->Tags = Piece.Tags;
	Tree->FinishSpawning(Piece.Transform, false, nullptr, ESpawnActorScaleMethod::OverrideRootScale);
	UTOLCutMeshData* Data = Tree->FindComponentByClass<UTOLCutMeshData>();
	UStaticMeshComponent* Source = FindSourceMesh(Tree);
	UProceduralMeshComponent* Mesh = Tree->FindComponentByClass<UProceduralMeshComponent>();
	FString Error = TEXT("the tree class has no cut data, source mesh or procedural mesh");
	if (Data && Source && Mesh)
	{
		Data->TreeData = Piece.TreeData;
		Data->ResistanceMultiplier = Piece.ResistanceMultiplier;
		Source->EmptyOverrideMaterials();
		for (int32 M = 0; M < Piece.SourceMaterials.Num(); ++M)
			if (UMaterialInterface* Material = LoadMaterial(Piece.SourceMaterials[M])) Source->SetMaterial(M, Material);
		if (Data->ConfigureModel(Piece.Model, Source, Mesh, Error)) Error.Empty();
	}
	if (!Error.IsEmpty())
	{
		UE_LOG(LogTOLWorldSave, Warning, TEXT("Skipped a saved tree of %s: %s"), *Class->GetName(), *Error);
		Tree->Destroy();
		return nullptr;
	}
	SetSections(Mesh, Sections, Piece.SectionMaterials, /*bLog=*/false);
	FTOLCutMeshDataSaveAccess::RestoreTree(Data, Piece);
	RestoreLeaves(Mesh, Piece.Leaves);
	Tree->SetActorHiddenInGame(false);
	Tree->SetActorEnableCollision(true);
	Source->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (Data->CutMarks) Data->CutMarks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (!Mesh->bUseComplexAsSimpleCollision) TOLCutRestore::RebuildCollision(Mesh);
	TOLCutRestore::RefreshMarks(Mesh, Data, MarkMaterial);
	if (Piece.bSimulating)
	{
		TOLCutRestore::ApplyMass(Mesh, Data);
		Frozen.Add({Mesh, Piece.LinearVelocity, Piece.AngularVelocityRad});
	}
	Data->PublishNetGeometry();
	return Tree;
}

// ---------------------------------------------------------------------------------------------------------------
// Multiplayer snapshots

bool UTOLWorldStateSubsystem::CaptureNetPiece(UTOLCutMeshData* Data, FTOLSavedCutPiece& Out)
{
	AActor* Actor = Data ? Data->GetOwner() : nullptr;
	UProceduralMeshComponent* Mesh = Data ? Data->GetBoundMesh() : nullptr;
	if (!IsValid(Actor) || !IsValid(Mesh) || Mesh->GetOwner() != Actor || Mesh->GetNumSections() == 0) return false;
	Out = FTOLSavedCutPiece();
	CapturePieceState(Actor, Data, Mesh, Out);
	return true;
}

void UTOLWorldStateSubsystem::RefreshNetMarks(UTOLCutMeshData* Data)
{
	UProceduralMeshComponent* Mesh = Data ? FindPieceMesh(Data) : nullptr;
	if (!Mesh) return;
	const UTOLCutTraceComponent* Cutter = FindCutter(Data->GetWorld());
	TOLCutRestore::RefreshMarks(Mesh, Data, Cutter ? Cutter->CutMarkMaterial.Get() : nullptr);
}

bool UTOLWorldStateSubsystem::ApplyNetPiece(UTOLCutMeshData* Data, const FTOLSavedCutPiece& Piece)
{
	AActor* Actor = Data ? Data->GetOwner() : nullptr;
	if (!IsValid(Actor)) return false;
	TArray<FProcMeshSection> Sections;
	if (!ReadGeometry(Piece, Sections)) return false;
	const UTOLCutTraceComponent* Cutter = FindCutter(Actor->GetWorld());
	UMaterialInterface* MarkMaterial = Cutter ? Cutter->CutMarkMaterial.Get() : nullptr;

	if (ATOLCutFragment* Fragment = Cast<ATOLCutFragment>(Actor))
	{
		UProceduralMeshComponent* Mesh = Fragment->CutMesh;
		if (!Mesh || !Piece.bFragment) return false;
		const bool bWasSimulating = Mesh->IsSimulatingPhysics();
		FTOLCutMeshDataSaveAccess::RestoreFragment(Data, Piece, Mesh);
		ClearLeaves(Mesh);
		SetSections(Mesh, Sections, Piece.SectionMaterials, /*bLog=*/true);
		RestoreLeaves(Mesh, Piece.Leaves);
		TOLCutRestore::RebuildCollision(Mesh);
		TOLCutRestore::ApplyMass(Mesh, Data);
		TOLCutRestore::RefreshMarks(Mesh, Data, MarkMaterial);
		Actor->SetActorHiddenInGame(false);
		Actor->SetActorEnableCollision(true);
		// The log's position comes from the server (replicated movement); simulating locally lets the engine
		// blend toward it smoothly instead of snapping every update.
		if (Piece.bSimulating || bWasSimulating) Mesh->SetSimulatePhysics(true);
		return true;
	}

	UStaticMeshComponent* Source = FindSourceMesh(Actor);
	UProceduralMeshComponent* Mesh = FindPieceMesh(Data);
	if (!Source || !Mesh || Piece.bFragment) return false;
	// First snapshot (or a different model): bind the tree to its model like the server's activation did.
	if (!FTOLCutMeshDataSaveAccess::IsModelConfigured(Data) || Data->Model.Mesh != Piece.Model.Mesh)
	{
		if (FTOLCutMeshDataSaveAccess::IsChopped(Data)) return false;
		Data->TreeData = Piece.TreeData;
		Data->ResistanceMultiplier = Piece.ResistanceMultiplier;
		Data->ActiveCuts.Reset();
		Source->EmptyOverrideMaterials();
		for (int32 M = 0; M < Piece.SourceMaterials.Num(); ++M)
			if (UMaterialInterface* Material = LoadMaterial(Piece.SourceMaterials[M])) Source->SetMaterial(M, Material);
		FString Error;
		if (!Data->ConfigureModel(Piece.Model, Source, Mesh, Error))
		{
			UE_LOG(LogTOLWorldSave, Warning, TEXT("Client could not bind %s to its model: %s"), *Actor->GetName(), *Error);
			return false;
		}
	}
	SetSections(Mesh, Sections, Piece.SectionMaterials, /*bLog=*/false);
	FTOLCutMeshDataSaveAccess::RestoreTree(Data, Piece);
	ClearLeaves(Mesh);
	RestoreLeaves(Mesh, Piece.Leaves);
	Actor->SetActorHiddenInGame(false);
	Actor->SetActorEnableCollision(true);
	Source->SetVisibility(false);
	Source->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (Data->CutMarks) Data->CutMarks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetVisibility(true);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (!Mesh->bUseComplexAsSimpleCollision) TOLCutRestore::RebuildCollision(Mesh);
	TOLCutRestore::RefreshMarks(Mesh, Data, MarkMaterial);
	return true;
}

void UTOLWorldStateSubsystem::ApplyNetRemoval(UWorld* World, const FSoftObjectPath& Mesh, const FVector& Location)
{
	if (!World || Mesh.IsNull()) return;
	TrackWorld(World);
	const int32 First = Tracked.Num();
	FTrackedSource& Entry = Tracked.AddDefaulted_GetRef();
	Entry.Mesh = Mesh;
	Entry.Transform = FTransform(Location);
	ApplyRemovals(World, nullptr, First);
}

void UTOLWorldStateSubsystem::OnLevelAdded(ULevel* Level, UWorld* World)
{
	// A World Partition cell (or sublevel) streamed in: its trees must not grow back.
	if (Level && World && World == TrackedWorld.Get() && !Tracked.IsEmpty()) ApplyRemovals(World, Level);
}

void UTOLWorldStateSubsystem::ApplyRemovals(UWorld* World, ULevel* Level, int32 FirstEntry)
{
	if (!World || Tracked.Num() <= FirstEntry) return;
	TArrayView<const FTrackedSource> Entries(Tracked.GetData() + FirstEntry, Tracked.Num() - FirstEntry);
	UTOLTreeLeafSubsystem* Leaves = World->GetSubsystem<UTOLTreeLeafSubsystem>();
	UTOLTreeActivationSubsystem* Registry = World->GetSubsystem<UTOLTreeActivationSubsystem>();
	const UTOLCutTraceComponent* Cutter = FindCutter(World);

	TArray<AActor*> Actors;
	if (Level) Actors = ObjectPtrDecay(Level->Actors);
	else for (TActorIterator<AActor> It(World); It; ++It) Actors.Add(*It);

	int32 Removed = 0;
	for (AActor* Actor : Actors)
	{
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed()) continue;

		// A procedural tree placed in the level that was cut: the restored copy replaces it.
		if (Actor->IsNetStartupActor() && Actor->FindComponentByClass<UTOLCutMeshData>())
		{
			if (Entries.ContainsByPredicate([&](const FTrackedSource& Entry) { return Entry.LevelActorName == Actor->GetFName(); }))
			{
				Actor->Destroy();
				++Removed;
			}
			continue;
		}

		TInlineComponentArray<UStaticMeshComponent*> Meshes(Actor);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (!IsValid(Mesh) || !Mesh->GetStaticMesh() || Mesh->ComponentHasTag(UTOLTreeLeafSubsystem::LeafTag)) continue;
			const FSoftObjectPath MeshPath(Mesh->GetStaticMesh());
			if (UInstancedStaticMeshComponent* Instances = Cast<UInstancedStaticMeshComponent>(Mesh))
			{
				// Foliage: remove every tracked instance of this mesh, highest index first (removal swaps).
				TArray<TPair<int32, FTransform>> Matches;
				for (const FTrackedSource& Entry : Entries)
				{
					if (Entry.Mesh != MeshPath || !Entry.LevelActorName.IsNone()) continue;
					const FVector Where = Entry.Transform.GetLocation();
					for (int32 I = 0; I < Instances->GetInstanceCount(); ++I)
					{
						FTransform Instance;
						if (Instances->GetInstanceTransform(I, Instance, /*bWorldSpace=*/true)
							&& FVector::DistSquared(Instance.GetLocation(), Where) < SourceMatchDistanceSq)
						{
							if (!Matches.ContainsByPredicate([I](const TPair<int32, FTransform>& M) { return M.Key == I; })) Matches.Add({I, Instance});
							break;
						}
					}
				}
				if (Matches.IsEmpty()) continue;
				Matches.Sort([](const TPair<int32, FTransform>& A, const TPair<int32, FTransform>& B) { return A.Key > B.Key; });
				FTOLTreeMeshConfiguration Model;
				const bool bModel = Cutter && Cutter->FindTreeModel(Instances->GetStaticMesh(), Model);
				for (const TPair<int32, FTransform>& Match : Matches)
				{
					if (!Instances->RemoveInstance(Match.Key)) continue;
					if (Leaves && bModel) Leaves->RemoveDormantInstanceLeaves(Instances, Match.Value, Model);
					++Removed;
				}
				continue;
			}
			// A placed Static Mesh Actor tree: hidden exactly as when it was activated.
			const AStaticMeshActor* Placed = Cast<AStaticMeshActor>(Actor);
			if (!Placed || Placed->GetStaticMeshComponent() != Mesh || !Mesh->IsVisible()) continue;
			for (const FTrackedSource& Entry : Entries)
			{
				if (Entry.Mesh != MeshPath || !Entry.LevelActorName.IsNone()
					|| FVector::DistSquared(Mesh->GetComponentLocation(), Entry.Transform.GetLocation()) >= SourceMatchDistanceSq) continue;
				Mesh->SetSimulatePhysics(false);
				Mesh->SetVisibility(false, true);
				Mesh->SetHiddenInGame(true, true);
				Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				if (Registry && Entry.Tree.IsValid() && Registry->BeginActivation(Mesh) && !Registry->CommitActivation(Mesh, Entry.Tree.Get()))
					Registry->AbortActivation(Mesh);
				++Removed;
				break;
			}
		}
	}
	if (Removed > 0)
		UE_LOG(LogTOLWorldSave, Log, TEXT("Removed %d cut trees from %s."), Removed, Level ? *GetNameSafe(Level->GetOuter()) : TEXT("the loaded world"));
}

bool UTOLWorldStateSubsystem::TickFrozen(float)
{
	UWorld* World = TrackedWorld.Get();
	const APawn* Pawn = LocalPawn(World);
	const bool bWaitedLong = FPlatformTime::Seconds() - FrozenSince > 20.0;
	for (int32 I = Frozen.Num() - 1; I >= 0; --I)
	{
		UPrimitiveComponent* Mesh = Frozen[I].Mesh.Get();
		if (!World || !IsValid(Mesh) || Mesh->GetWorld() != World || Mesh->IsSimulatingPhysics())
		{
			Frozen.RemoveAtSwap(I); // gone, or already woken (cut or grabbed)
			continue;
		}
		const FBoxSphereBounds Bounds = Mesh->Bounds;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(TOLRestoreGround), false, Mesh->GetOwner());
		FHitResult Hit;
		const bool bGround = World->LineTraceSingleByChannel(Hit, Bounds.Origin,
			Bounds.Origin - FVector(0.0, 0.0, Bounds.BoxExtent.Z + 300.0), ECC_Visibility, Params);
		// Something with no ground right below (e.g. it was falling into a gap): release it once the player has
		// been around for a while, so it doesn't hang in the air forever.
		const bool bNearPlayer = Pawn && bWaitedLong && FVector::DistSquared(Pawn->GetActorLocation(), Bounds.Origin) < FMath::Square(15000.0);
		if (!bGround && !bNearPlayer) continue;
		Mesh->SetSimulatePhysics(true);
		if (Frozen[I].LinearVelocity.SizeSquared() > 100.0 || Frozen[I].AngularVelocityRad.SizeSquared() > 0.01)
		{
			Mesh->SetPhysicsLinearVelocity(Frozen[I].LinearVelocity);
			Mesh->SetPhysicsAngularVelocityInRadians(Frozen[I].AngularVelocityRad);
		}
		else Mesh->PutRigidBodyToSleep(); // it was lying still: stay put instead of settling again
		Frozen.RemoveAtSwap(I);
	}
	if (!Frozen.IsEmpty()) return true;
	FrozenTicker.Reset();
	return false;
}
