#include "TOLForestNet.h"

#include "Engine/ActorChannel.h"
#include "Engine/Engine.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "TOLCutMeshData.h"
#include "TOLWorldSave.h"

DEFINE_LOG_CATEGORY_STATIC(LogTOLForestNet, Log, All);

namespace
{
	/** Snapshot format version; a client ignores snapshots of another version instead of misreading them. */
	constexpr uint32 SnapshotMagic = 0x544F4C31; // "TOL1"
	/** A client waits this long for a cut tree's geometry before it removes the dormant tree anyway. */
	constexpr double RemovalWaitSeconds = 4.0;
	constexpr int32 RemovalsPerRpc = 48;
	/** Outstanding reliable bunches on the PlayerController's channel before the stream pauses. */
	constexpr int32 MaxOutstandingReliable = RELIABLE_BUFFER / 4;
}

// ---------------------------------------------------------------------------------------------------------------
// UTOLForestNetSubsystem

UTOLForestNetSubsystem* UTOLForestNetSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UTOLForestNetSubsystem>() : nullptr;
}

bool UTOLForestNetSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UTOLForestNetSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoginHandle = FGameModeEvents::GameModePostLoginEvent.AddUObject(this, &UTOLForestNetSubsystem::OnPostLogin);
}

void UTOLForestNetSubsystem::Deinitialize()
{
	FGameModeEvents::GameModePostLoginEvent.Remove(PostLoginHandle);
	Pieces.Reset();
	Blobs.Reset();
	Removals.Reset();
	PendingRemovals.Reset();
	Super::Deinitialize();
}

bool UTOLForestNetSubsystem::HasAuthority() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

void UTOLForestNetSubsystem::OnPostLogin(AGameModeBase* GameMode, APlayerController* Controller)
{
	// The event is global (PIE runs several worlds in one process): only this world's logins.
	if (GameMode && Controller && GameMode->GetWorld() == GetWorld()) AddPlayerComponent(Controller);
}

void UTOLForestNetSubsystem::AddPlayerComponent(APlayerController* Controller)
{
	// The host's own controller shares this world: nothing to stream.
	if (!Controller || Controller->IsLocalController() || Controller->FindComponentByClass<UTOLPlayerForestComponent>()) return;
	UTOLPlayerForestComponent* Stream = NewObject<UTOLPlayerForestComponent>(Controller, TEXT("TOLForestStream"));
	Stream->SetIsReplicated(true);
	Controller->AddInstanceComponent(Stream);
	Stream->RegisterComponent();
}

void UTOLForestNetSubsystem::RegisterPiece(UTOLCutMeshData* Data)
{
	if (!Data) return;
	if (HasAuthority() && !Data->NetId.IsValid()) Data->NetId = FGuid::NewGuid();
	if (!Data->NetId.IsValid()) return; // client: registers again when the id replicates
	Pieces.Add(Data->NetId, Data);
	if (!HasAuthority()) TryApply(Data);
}

void UTOLForestNetSubsystem::UnregisterPiece(UTOLCutMeshData* Data)
{
	if (!Data || !Data->NetId.IsValid()) return;
	if (const TWeakObjectPtr<UTOLCutMeshData>* Found = Pieces.Find(Data->NetId); Found && Found->Get() == Data)
	{
		Pieces.Remove(Data->NetId);
		Blobs.Remove(Data->NetId);
	}
}

UTOLCutMeshData* UTOLForestNetSubsystem::FindPiece(const FGuid& Id) const
{
	const TWeakObjectPtr<UTOLCutMeshData>* Found = Pieces.Find(Id);
	return Found ? Found->Get() : nullptr;
}

void UTOLForestNetSubsystem::ForEachPiece(TFunctionRef<void(UTOLCutMeshData*)> Function) const
{
	for (const TPair<FGuid, TWeakObjectPtr<UTOLCutMeshData>>& Pair : Pieces)
		if (UTOLCutMeshData* Data = Pair.Value.Get()) Function(Data);
}

void UTOLForestNetSubsystem::OnPieceGeometryChanged(UTOLCutMeshData* Data)
{
	if (Data) Blobs.Remove(Data->NetId);
}

void UTOLForestNetSubsystem::AddRemoval(const FSoftObjectPath& Mesh, const FVector& Location, const FGuid& PieceId)
{
	if (!HasAuthority() || Mesh.IsNull()) return;
	FTOLNetRemoval& Removal = Removals.AddDefaulted_GetRef();
	Removal.Mesh = Mesh;
	Removal.Location = Location;
	Removal.PieceId = PieceId;
}

bool UTOLForestNetSubsystem::SerializePiece(FTOLSavedCutPiece& Piece, TArray<uint8>& Bytes, bool bLoading)
{
	if (bLoading)
	{
		FMemoryReader Reader(Bytes);
		FObjectAndNameAsStringProxyArchive Ar(Reader, /*bInLoadIfFindFails=*/true);
		uint32 Magic = 0;
		Ar << Magic;
		if (Magic != SnapshotMagic) return false;
		FTOLSavedCutPiece::StaticStruct()->SerializeItem(Ar, &Piece, nullptr);
		return !Ar.IsError();
	}
	Bytes.Reset();
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Ar(Writer, false);
	uint32 Magic = SnapshotMagic;
	Ar << Magic;
	FTOLSavedCutPiece::StaticStruct()->SerializeItem(Ar, &Piece, nullptr);
	return !Ar.IsError();
}

const TArray<uint8>* UTOLForestNetSubsystem::GetSnapshot(UTOLCutMeshData* Data)
{
	if (!Data || !Data->NetId.IsValid()) return nullptr;
	FBlob& Blob = Blobs.FindOrAdd(Data->NetId);
	if (Blob.Revision == Data->NetRevision && !Blob.Bytes.IsEmpty()) return &Blob.Bytes;
	FTOLSavedCutPiece Piece;
	if (!UTOLWorldStateSubsystem::CaptureNetPiece(Data, Piece) || !SerializePiece(Piece, Blob.Bytes, false))
	{
		Blobs.Remove(Data->NetId);
		return nullptr;
	}
	Blob.Revision = Data->NetRevision;
	return &Blob.Bytes;
}

void UTOLForestNetSubsystem::ReceiveSnapshot(const FGuid& Id, int32 Revision, TArray<uint8>&& Bytes)
{
	FBlob& Blob = Blobs.FindOrAdd(Id);
	if (Revision < Blob.Revision) return; // an older transfer finished after a newer one
	Blob.Revision = Revision;
	Blob.Bytes = MoveTemp(Bytes);
	if (UTOLCutMeshData* Data = FindPiece(Id)) TryApply(Data);
}

void UTOLForestNetSubsystem::TryApply(UTOLCutMeshData* Data)
{
	if (!Data || HasAuthority()) return;
	FBlob* Blob = Blobs.Find(Data->NetId);
	// A snapshot newer than the replicated revision is fine (the property update is just late); an older one
	// would undo a cut, so it waits for the next snapshot.
	if (!Blob || Blob->Revision < Data->NetRevision || Blob->Revision <= Data->AppliedNetRevision) return;
	FTOLSavedCutPiece Piece;
	const int32 Revision = Blob->Revision;
	const bool bRead = SerializePiece(Piece, Blob->Bytes, true);
	Blobs.Remove(Data->NetId);
	if (!bRead)
	{
		UE_LOG(LogTOLForestNet, Warning, TEXT("Could not read the snapshot of %s (revision %d)."), *GetNameSafe(Data->GetOwner()), Revision);
		return;
	}
	if (!UTOLWorldStateSubsystem::ApplyNetPiece(Data, Piece))
	{
		UE_LOG(LogTOLForestNet, Warning, TEXT("Could not rebuild %s from the server snapshot (revision %d)."), *GetNameSafe(Data->GetOwner()), Revision);
		return;
	}
	Data->AppliedNetRevision = Revision;
	// Cut progress that replicated after this snapshot was taken.
	Data->ActiveCuts = Data->NetActiveCuts;
	UTOLWorldStateSubsystem::RefreshNetMarks(Data);
	UE_LOG(LogTOLForestNet, Verbose, TEXT("Applied %s revision %d."), *GetNameSafe(Data->GetOwner()), Revision);
}

void UTOLForestNetSubsystem::ReceiveRemovals(const TArray<FTOLNetRemoval>& Batch)
{
	const double Now = FPlatformTime::Seconds();
	for (const FTOLNetRemoval& Removal : Batch) PendingRemovals.Add({Removal, Now});
	ClientTick();
}

bool UTOLForestNetSubsystem::ApplyRemoval(const FTOLNetRemoval& Removal)
{
	UTOLWorldStateSubsystem* WorldState = UTOLWorldStateSubsystem::Get(this);
	if (!WorldState) return true;
	WorldState->ApplyNetRemoval(GetWorld(), Removal.Mesh, Removal.Location);
	return true;
}

void UTOLForestNetSubsystem::ClientTick()
{
	if (HasAuthority() || PendingRemovals.IsEmpty()) return;
	const double Now = FPlatformTime::Seconds();
	for (int32 I = 0; I < PendingRemovals.Num();)
	{
		const FPendingRemoval& Pending = PendingRemovals[I];
		const UTOLCutMeshData* Tree = Pending.Removal.PieceId.IsValid() ? FindPiece(Pending.Removal.PieceId) : nullptr;
		// Keep the dormant tree until its cut replacement is visible (or the replacement never shows up).
		const bool bReplacementReady = !Tree || Tree->AppliedNetRevision > 0 || Tree->NetRevision == 0;
		if (!bReplacementReady && Now - Pending.Since < RemovalWaitSeconds && Pending.Removal.PieceId.IsValid())
		{
			++I;
			continue;
		}
		ApplyRemoval(Pending.Removal);
		PendingRemovals.RemoveAt(I);
	}
}

// ---------------------------------------------------------------------------------------------------------------
// UTOLPlayerForestComponent

UTOLPlayerForestComponent::UTOLPlayerForestComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	SetIsReplicatedByDefault(true);
}

void UTOLPlayerForestComponent::BeginPlay()
{
	Super::BeginPlay();
	// The client copy announces itself; RPCs sent before it existed there would be lost.
	if (GetOwnerRole() != ROLE_Authority) ServerReady();
}

void UTOLPlayerForestComponent::ServerReady_Implementation()
{
	bClientReady = true;
	UE_LOG(LogTOLForestNet, Log, TEXT("%s is ready for the forest stream."), *GetNameSafe(GetOwner()));
}

void UTOLPlayerForestComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (GetOwnerRole() == ROLE_Authority) Pump();
	else if (UTOLForestNetSubsystem* Forest = UTOLForestNetSubsystem::Get(this)) Forest->ClientTick();
}

bool UTOLPlayerForestComponent::StartNextTransfer(UTOLForestNetSubsystem* Forest)
{
	// Nearest piece first: what the player is looking at should appear first after joining.
	const APlayerController* Controller = Cast<APlayerController>(GetOwner());
	const AActor* Viewer = Controller ? (Controller->GetPawn() ? static_cast<const AActor*>(Controller->GetPawn()) : Controller->GetViewTarget()) : nullptr;
	const FVector Origin = Viewer ? Viewer->GetActorLocation() : FVector::ZeroVector;
	UTOLCutMeshData* Best = nullptr;
	double BestDistance = TNumericLimits<double>::Max();
	Forest->ForEachPiece([&](UTOLCutMeshData* Data)
	{
		if (Data->NetRevision <= 0 || !Data->GetOwner()) return;
		const int32* Sent = SentRevision.Find(Data->NetId);
		if (Sent && *Sent == Data->NetRevision) return;
		const double Distance = FVector::DistSquared(Origin, Data->GetOwner()->GetActorLocation());
		if (Distance < BestDistance) { BestDistance = Distance; Best = Data; }
	});
	if (!Best) return false;
	const TArray<uint8>* Snapshot = Forest->GetSnapshot(Best);
	if (!Snapshot || Snapshot->IsEmpty())
	{
		SentRevision.Add(Best->NetId, Best->NetRevision); // can't be captured: don't retry every frame
		return true;
	}
	SendingId = Best->NetId;
	SendingRevision = Best->NetRevision;
	SendingBytes = *Snapshot;
	SendingOffset = 0;
	return true;
}

void UTOLPlayerForestComponent::Pump()
{
	if (!bClientReady) return;
	APlayerController* Controller = Cast<APlayerController>(GetOwner());
	UNetConnection* Connection = Controller ? Controller->GetNetConnection() : nullptr;
	UTOLForestNetSubsystem* Forest = UTOLForestNetSubsystem::Get(this);
	if (!Connection || !Forest) return;
	UActorChannel* Channel = Connection->FindActorChannelRef(Controller);
	auto Saturated = [&]()
	{
		return !Connection->IsNetReady() || (Channel && Channel->NumOutRec > MaxOutstandingReliable);
	};

	const TArray<FTOLNetRemoval>& Removals = Forest->GetRemovals();
	while (SentRemovals < Removals.Num() && !Saturated())
	{
		const int32 Count = FMath::Min(RemovalsPerRpc, Removals.Num() - SentRemovals);
		ClientRemovals(TArray<FTOLNetRemoval>(Removals.GetData() + SentRemovals, Count));
		SentRemovals += Count;
	}

	for (int32 Chunk = 0; Chunk < MaxChunksPerTick && !Saturated(); ++Chunk)
	{
		if (SendingId.IsValid())
		{
			// The piece was cut again or is gone (sold): restart with its current state.
			const UTOLCutMeshData* Data = Forest->FindPiece(SendingId);
			if (!Data || Data->NetRevision != SendingRevision)
			{
				SendingId.Invalidate();
				SendingBytes.Reset();
			}
		}
		if (!SendingId.IsValid() && !StartNextTransfer(Forest)) break;
		if (!SendingId.IsValid()) continue;
		const int32 Size = FMath::Min(ChunkBytes, SendingBytes.Num() - SendingOffset);
		ClientPieceChunk(SendingId, SendingRevision, SendingBytes.Num(), SendingOffset,
			TArray<uint8>(SendingBytes.GetData() + SendingOffset, Size));
		SendingOffset += Size;
		if (SendingOffset >= SendingBytes.Num())
		{
			SentRevision.Add(SendingId, SendingRevision);
			SendingId.Invalidate();
			SendingBytes.Reset();
		}
	}
}

void UTOLPlayerForestComponent::ClientPieceChunk_Implementation(FGuid Id, int32 Revision, int32 TotalSize, int32 Offset, const TArray<uint8>& Bytes)
{
	constexpr int32 MaxSnapshotBytes = 32 * 1024 * 1024;
	if (TotalSize <= 0 || TotalSize > MaxSnapshotBytes) return;
	if (Offset == 0)
	{
		ReceivingId = Id;
		ReceivingRevision = Revision;
		ReceivingTotal = TotalSize;
		ReceivingBytes.Reset(TotalSize);
	}
	// Chunks of one transfer arrive in order (reliable, one channel); anything else is a stale remainder.
	if (Id != ReceivingId || Revision != ReceivingRevision || Offset != ReceivingBytes.Num() || TotalSize != ReceivingTotal
		|| Offset + Bytes.Num() > TotalSize) return;
	ReceivingBytes.Append(Bytes);
	if (ReceivingBytes.Num() < ReceivingTotal) return;
	if (UTOLForestNetSubsystem* Forest = UTOLForestNetSubsystem::Get(this))
		Forest->ReceiveSnapshot(ReceivingId, ReceivingRevision, MoveTemp(ReceivingBytes));
	ReceivingId.Invalidate();
	ReceivingBytes.Reset();
	ReceivingTotal = 0;
}

void UTOLPlayerForestComponent::ClientRemovals_Implementation(const TArray<FTOLNetRemoval>& Batch)
{
	if (UTOLForestNetSubsystem* Forest = UTOLForestNetSubsystem::Get(this)) Forest->ReceiveRemovals(Batch);
}
