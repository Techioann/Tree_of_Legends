#include "TOLSaveSubsystem.h"
#include "TOLSessionSubsystem.h"

#include "CollisionQueryParams.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "TOLCutTraceComponent.h"
#include "TOLTimeOfDay.h"
#include "TOLWorldSave.h"
#include "UObject/UnrealType.h"
#include "WorldPartition/WorldPartitionSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogTOLSave, Log, All);

namespace
{
	// BPC_PlayerStats is a Blueprint component; its variables are read and written by name.
	const FName MoneyName(TEXT("Money Current"));
	const FName SavedStatNames[] = {
		TEXT("Money Current"), TEXT("Max Health"), TEXT("Health"), TEXT("Max Stamina"), TEXT("Stamina")};
	// Name of the hand-held axe mesh on B_Character.
	const FName AxeComponentName(TEXT("Axe"));

	// Give up waiting for the player after a load, and for streaming once the player is there.
	constexpr double PawnTimeout = 60.0;
	constexpr double HoldTimeout = 15.0;

	FNumericProperty* FindNumeric(const UObject* Object, FName Name)
	{
		return Object ? CastField<FNumericProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
	}

	bool ReadStat(const UObject* Object, FName Name, double& Out)
	{
		const FNumericProperty* Property = FindNumeric(Object, Name);
		if (!Property) return false;
		const void* Value = Property->ContainerPtrToValuePtr<void>(Object);
		Out = Property->IsFloatingPoint() ? Property->GetFloatingPointPropertyValue(Value) : double(Property->GetSignedIntPropertyValue(Value));
		return FMath::IsFinite(Out);
	}

	void WriteStat(UObject* Object, FName Name, double Value)
	{
		const FNumericProperty* Property = FindNumeric(Object, Name);
		if (!Property || !FMath::IsFinite(Value)) return;
		void* Target = Property->ContainerPtrToValuePtr<void>(Object);
		if (Property->IsFloatingPoint()) Property->SetFloatingPointPropertyValue(Target, Value);
		else Property->SetIntPropertyValue(Target, int64(FMath::RoundToInt64(Value)));
	}

	UActorComponent* FindStats(const AActor* Actor)
	{
		if (!Actor) return nullptr;
		for (UActorComponent* Component : Actor->GetComponents())
			if (FindNumeric(Component, MoneyName)) return Component;
		return nullptr;
	}

	UStaticMeshComponent* FindAxeMesh(const AActor* Actor)
	{
		if (!Actor) return nullptr;
		TArray<UStaticMeshComponent*> Meshes;
		Actor->GetComponents(Meshes);
		for (UStaticMeshComponent* Mesh : Meshes)
			if (Mesh->GetFName() == AxeComponentName) return Mesh;
		return nullptr;
	}

	/** DT_Axe uses a Blueprint struct (S_Axe) whose property names carry GUID suffixes; match the authored name. */
	FProperty* FindRowProperty(const UScriptStruct* Struct, const TCHAR* Name)
	{
		if (!Struct) return nullptr;
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
			if (It->GetAuthoredName().Replace(TEXT(" "), TEXT("")).Equals(Name, ESearchCase::IgnoreCase)) return *It;
		return nullptr;
	}

	UObject* ReadRowObject(const UScriptStruct* Struct, const uint8* Row, const TCHAR* Name)
	{
		FProperty* Property = FindRowProperty(Struct, Name);
		if (!Property || !Row) return nullptr;
		const void* Value = Property->ContainerPtrToValuePtr<void>(Row);
		if (const FSoftObjectProperty* Soft = CastField<FSoftObjectProperty>(Property))
			return Soft->GetPropertyValue(Value).LoadSynchronous();
		if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
			return Object->GetObjectPropertyValue(Value);
		return nullptr;
	}

	FString ReadRowString(const UScriptStruct* Struct, const uint8* Row, const TCHAR* Name)
	{
		FProperty* Property = FindRowProperty(Struct, Name);
		if (!Property || !Row) return FString();
		const void* Value = Property->ContainerPtrToValuePtr<void>(Row);
		if (const FNameProperty* NameProp = CastField<FNameProperty>(Property))
		{
			const FName Read = NameProp->GetPropertyValue(Value);
			return Read.IsNone() ? FString() : Read.ToString();
		}
		if (const FStrProperty* Str = CastField<FStrProperty>(Property)) return Str->GetPropertyValue(Value);
		if (const FTextProperty* Text = CastField<FTextProperty>(Property)) return Text->GetPropertyValue(Value).ToString();
		return FString();
	}

	FText SlotText(int32 SlotIndex) { return FText::Format(INVTEXT("Slot {0}"), FText::AsNumber(SlotIndex + 1)); }
}

UTOLSaveSubsystem* UTOLSaveSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UTOLSaveSubsystem>() : nullptr;
}

FString UTOLSaveSubsystem::SlotName(int32 SlotIndex)
{
	return FString::Printf(TEXT("TOL_Slot_%d"), SlotIndex + 1);
}

void UTOLSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UTOLSaveSubsystem::OnPostLoadMap);
}

void UTOLSaveSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	StopTicker();
	Super::Deinitialize();
}

UWorld* UTOLSaveSubsystem::GetGameWorld() const
{
	return GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
}

APawn* UTOLSaveSubsystem::GetLocalPawn() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const APlayerController* Controller = GameInstance ? GameInstance->GetFirstLocalPlayerController(GetGameWorld()) : nullptr;
	return Controller ? Controller->GetPawn() : nullptr;
}

bool UTOLSaveSubsystem::IsInGame() const
{
	return FindStats(GetLocalPawn()) != nullptr;
}

bool UTOLSaveSubsystem::IsLoading() const
{
	if (bHoldingPawn || TickHandle.IsValid()) return true;
	// Waiting for the map to open; a map that never opened stops counting after the timeout.
	return PendingSave && FPlatformTime::Seconds() - PendingStartTime < PawnTimeout;
}

double UTOLSaveSubsystem::GetPlayTime() const
{
	const UWorld* World = PlayTimeWorld.IsValid() ? PlayTimeWorld.Get() : GetGameWorld();
	return PlayTimeBase + (World ? World->GetTimeSeconds() : 0.0);
}

bool UTOLSaveSubsystem::CanSaveNow(FText& OutReason) const
{
	OutReason = FText::GetEmpty();
	const UWorld* World = GetGameWorld();
	if (World && World->GetNetMode() == NM_Client)
	{
		OutReason = INVTEXT("Only the host can save this game.");
		return false;
	}
	if (!IsInGame())
	{
		OutReason = INVTEXT("Start or load a game first.");
		return false;
	}
	if (IsLoading())
	{
		OutReason = INVTEXT("Wait until loading has finished.");
		return false;
	}
	return true;
}

bool UTOLSaveSubsystem::SaveToSlot(int32 SlotIndex, FText& OutError)
{
	if (SlotIndex < 0 || SlotIndex >= NumSlots) { OutError = INVTEXT("Unknown save slot."); return false; }
	if (!CanSaveNow(OutError)) return false;

	APawn* Pawn = GetLocalPawn();
	const UActorComponent* Stats = FindStats(Pawn);
	UTOLSaveGame* Save = Cast<UTOLSaveGame>(UGameplayStatics::CreateSaveGameObject(UTOLSaveGame::StaticClass()));
	if (!Save || !Stats) { OutError = INVTEXT("Could not read the player."); return false; }

	Save->SavedAt = FDateTime::UtcNow();
	Save->MapName = UWorld::RemovePIEPrefix(GetGameWorld()->GetOutermost()->GetName());
	Save->PlayTimeSeconds = GetPlayTime();
	Save->PlayerTransform = Pawn->GetActorTransform();
	Save->ControlRotation = Pawn->GetControlRotation();
	if (const ATOLTimeOfDay* Time = ATOLTimeOfDay::Get(GetGameWorld())) Save->TimeOfDayHours = Time->GetHours();
	for (const FName& Name : SavedStatNames)
	{
		double Value = 0.0;
		if (ReadStat(Stats, Name, Value)) Save->Stats.Add(Name, Value);
	}
	if (const UTOLCutTraceComponent* CutTrace = Pawn->FindComponentByClass<UTOLCutTraceComponent>())
	{
		Save->AxeRow = CutTrace->AxeData.RowName;
		Save->AxeDurability = CutTrace->ToolDurability;
		const UDataTable* Table = CutTrace->AxeData.DataTable;
		const uint8* const* Row = Table && !Save->AxeRow.IsNone() ? Table->GetRowMap().Find(Save->AxeRow) : nullptr;
		Save->AxeDisplayName = Row ? ReadRowString(Table->GetRowStruct(), *Row, TEXT("Name")) : FString();
		if (Save->AxeDisplayName.IsEmpty() && !Save->AxeRow.IsNone()) Save->AxeDisplayName = Save->AxeRow.ToString();
	}

	InvalidateCache();
	if (!UGameplayStatics::SaveGameToSlot(Save, SlotName(SlotIndex), 0))
	{
		OutError = FText::Format(INVTEXT("Could not write {0} to disk."), SlotText(SlotIndex));
		return false;
	}
	// The forest (cut trees, logs) goes to its own file, so the slot list doesn't have to read all the geometry.
	const FString WorldSlot = UTOLWorldStateSubsystem::WorldSlotName(SlotName(SlotIndex));
	UTOLWorldStateSubsystem* WorldState = GetGameInstance()->GetSubsystem<UTOLWorldStateSubsystem>();
	UTOLWorldSaveGame* Forest = WorldState ? WorldState->Capture(GetGameWorld()) : nullptr;
	if (!Forest || !UGameplayStatics::SaveGameToSlot(Forest, WorldSlot, 0))
	{
		UGameplayStatics::DeleteGameInSlot(WorldSlot, 0); // never pair the new player save with an old forest
		OutError = FText::Format(INVTEXT("Could not write the forest of {0} to disk."), SlotText(SlotIndex));
		return false;
	}
	UE_LOG(LogTOLSave, Log, TEXT("Saved %s (%s, money %.2f, axe %s)."), *SlotName(SlotIndex), *Save->MapName,
		Save->Stats.FindRef(MoneyName), *Save->AxeRow.ToString());
	return true;
}

bool UTOLSaveSubsystem::LoadFromSlot(int32 SlotIndex, FText& OutError)
{
	if (SlotIndex < 0 || SlotIndex >= NumSlots) { OutError = INVTEXT("Unknown save slot."); return false; }
	const UWorld* World = GetGameWorld();
	if (!World) { OutError = INVTEXT("No game world."); return false; }
	if (World->GetNetMode() == NM_Client) { OutError = INVTEXT("Leave the host's game before loading your own save."); return false; }
	if (IsLoading()) { OutError = INVTEXT("A save is already loading."); return false; }

	UTOLSaveGame* Save = Cast<UTOLSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName(SlotIndex), 0));
	if (!Save) { OutError = FText::Format(INVTEXT("{0} is empty or damaged."), SlotText(SlotIndex)); return false; }
	if (Save->Version > UTOLSaveGame::CurrentVersion)
	{
		OutError = FText::Format(INVTEXT("{0} was made by a newer version of the game."), SlotText(SlotIndex));
		return false;
	}
	if (Save->MapName.IsEmpty() || !FPackageName::DoesPackageExist(Save->MapName))
	{
		OutError = FText::Format(INVTEXT("The map of {0} no longer exists."), SlotText(SlotIndex));
		return false;
	}

	// Saves made before the forest was saved have no world file: the forest then starts fresh.
	UTOLWorldSaveGame* Forest = Cast<UTOLWorldSaveGame>(
		UGameplayStatics::LoadGameFromSlot(UTOLWorldStateSubsystem::WorldSlotName(SlotName(SlotIndex)), 0));
	if (Forest && Forest->Version > UTOLWorldSaveGame::CurrentVersion) Forest = nullptr;
	if (UTOLWorldStateSubsystem* WorldState = GetGameInstance()->GetSubsystem<UTOLWorldStateSubsystem>())
		WorldState->SetPendingRestore(Forest);

	PendingSave = Save;
	PendingStartTime = FPlatformTime::Seconds();
	PawnFrames = 0;
	UE_LOG(LogTOLSave, Log, TEXT("Loading %s (%s, forest: %d pieces)."), *SlotName(SlotIndex), *Save->MapName,
		Forest ? Forest->Pieces.Num() : -1);

	UGameInstance* GameInstance = GetGameInstance();
	// From the main menu: host the loaded game like HOST GAME does (last name/visibility/password), so friends can join.
	if (!IsInGame() && GameInstance && UTOLSessionSubsystem::HostGameWithLastSettings(GameInstance, Save->MapName))
		return true;
	// In game (or no session event): reopen the map; a hosted game stays a listen server.
	const bool bListen = World->GetNetMode() == NM_ListenServer || !IsInGame();
	UGameplayStatics::OpenLevel(GameInstance, FName(*Save->MapName), true, bListen ? TEXT("listen") : TEXT(""));
	return true;
}

bool UTOLSaveSubsystem::DeleteSlot(int32 SlotIndex)
{
	if (SlotIndex < 0 || SlotIndex >= NumSlots) return false;
	InvalidateCache();
	UGameplayStatics::DeleteGameInSlot(UTOLWorldStateSubsystem::WorldSlotName(SlotName(SlotIndex)), 0);
	return UGameplayStatics::DeleteGameInSlot(SlotName(SlotIndex), 0);
}

FTOLSaveSlotInfo UTOLSaveSubsystem::GetSlotInfo(int32 SlotIndex) const
{
	if (const FTOLSaveSlotInfo* Cached = CachedInfo.Find(SlotIndex)) return *Cached;
	FTOLSaveSlotInfo Info;
	Info.SlotIndex = SlotIndex;
	if (SlotIndex >= 0 && SlotIndex < NumSlots && UGameplayStatics::DoesSaveGameExist(SlotName(SlotIndex), 0))
	{
		Info.bExists = true;
		const UTOLSaveGame* Save = Cast<UTOLSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName(SlotIndex), 0));
		if (!Save || Save->Version > UTOLSaveGame::CurrentVersion) Info.bUnreadable = true;
		else
		{
			Info.SavedAt = Save->SavedAt;
			Info.MapName = Save->MapName;
			Info.Money = Save->Stats.FindRef(MoneyName);
			Info.AxeName = Save->AxeDisplayName;
			Info.PlayTimeSeconds = Save->PlayTimeSeconds;
		}
	}
	CachedInfo.Add(SlotIndex, Info);
	return Info;
}

int32 UTOLSaveSubsystem::GetLatestSlot() const
{
	int32 Best = -1;
	FDateTime BestTime = FDateTime::MinValue();
	for (int32 Slot = 0; Slot < NumSlots; ++Slot)
	{
		const FTOLSaveSlotInfo Info = GetSlotInfo(Slot);
		if (Info.bExists && !Info.bUnreadable && (Best < 0 || Info.SavedAt > BestTime)) { Best = Slot; BestTime = Info.SavedAt; }
	}
	return Best;
}

bool UTOLSaveSubsystem::ContinueLatestSave(UObject* WorldContextObject)
{
	UTOLSaveSubsystem* Subsystem = Get(WorldContextObject);
	const int32 Slot = Subsystem ? Subsystem->GetLatestSlot() : -1;
	if (Slot < 0) return false;
	FText Error;
	if (Subsystem->LoadFromSlot(Slot, Error)) return true;
	UE_LOG(LogTOLSave, Warning, TEXT("Continue failed: %s"), *Error.ToString());
	return false;
}

bool UTOLSaveSubsystem::HasAnySaveGame(UObject* WorldContextObject)
{
	const UTOLSaveSubsystem* Subsystem = Get(WorldContextObject);
	return Subsystem && Subsystem->GetLatestSlot() >= 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Applying a loaded save

void UTOLSaveSubsystem::OnPostLoadMap(UWorld* World)
{
	if (!World || World->GetGameInstance() != GetGameInstance()) return;
	if (bHoldingPawn) { bHoldingPawn = false; HeldPawn.Reset(); } // the held pawn belonged to the previous map
	PlayTimeWorld = World;
	// A load whose map never opened (e.g. the session could not be created) must not hit a later new game.
	if (PendingSave && FPlatformTime::Seconds() - PendingStartTime > PawnTimeout) PendingSave = nullptr;
	if (!PendingSave)
	{
		PlayTimeBase = 0.0; // a new game (Host) or the main menu
		return;
	}
	PlayTimeBase = PendingSave->PlayTimeSeconds;
	PendingStartTime = FPlatformTime::Seconds();
	PawnFrames = 0;
	if (!TickHandle.IsValid())
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTOLSaveSubsystem::TickApply));
}

void UTOLSaveSubsystem::StopTicker()
{
	if (TickHandle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	TickHandle.Reset();
}

bool UTOLSaveSubsystem::TickApply(float)
{
	const double Now = FPlatformTime::Seconds();
	if (PendingSave)
	{
		APawn* Pawn = GetLocalPawn();
		// A couple of frames after the pawn shows up, so its components and the HUD have run BeginPlay.
		PawnFrames = FindStats(Pawn) ? PawnFrames + 1 : 0;
		UTOLWorldStateSubsystem* WorldState = GetGameInstance()->GetSubsystem<UTOLWorldStateSubsystem>();
		if (PawnFrames >= 3)
		{
			ApplyPending(Pawn);
			PendingSave = nullptr;
			if (WorldState && WorldState->HasPendingRestore()) WorldState->RestorePending(Pawn->GetWorld());
		}
		else if (Now - PendingStartTime > PawnTimeout)
		{
			UE_LOG(LogTOLSave, Warning, TEXT("Load gave up: no player appeared on the loaded map."));
			PendingSave = nullptr;
			if (WorldState) WorldState->SetPendingRestore(nullptr);
		}
		if (PendingSave) return true;
		if (!bHoldingPawn) { TickHandle.Reset(); return false; }
	}

	// Hold the pawn until the cells around the save point have streamed in and there is ground below it.
	APawn* Pawn = HeldPawn.Get();
	ACharacter* Character = Cast<ACharacter>(Pawn);
	UWorld* World = Pawn ? Pawn->GetWorld() : nullptr;
	bool bRelease = !Pawn || !World || Now - HoldStartTime > HoldTimeout;
	if (!bRelease)
	{
		const UWorldPartitionSubsystem* Partition = World->GetSubsystem<UWorldPartitionSubsystem>();
		const bool bStreamed = !Partition || Partition->IsStreamingCompleted();
		bool bGround = false;
		if (bStreamed)
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(TOLSaveGround), false, Pawn);
			FHitResult Hit;
			const FVector Start = Pawn->GetActorLocation();
			bGround = World->LineTraceSingleByChannel(Hit, Start, Start - FVector(0.0, 0.0, 5000.0), ECC_Visibility, Params);
		}
		StreamedFrames = bStreamed && bGround ? StreamedFrames + 1 : 0;
		bRelease = StreamedFrames >= 5;
	}
	if (!bRelease) return true;

	if (Character && Character->GetCharacterMovement())
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling); // lands on the ground it now finds
	if (Now - HoldStartTime > HoldTimeout)
		UE_LOG(LogTOLSave, Warning, TEXT("Released the player before streaming finished (timeout)."));
	bHoldingPawn = false;
	HeldPawn.Reset();
	TickHandle.Reset();
	return false;
}

bool UTOLSaveSubsystem::ApplyPending(APawn* Pawn)
{
	const UTOLSaveGame* Save = PendingSave;
	UActorComponent* Stats = FindStats(Pawn);
	if (!Save || !Stats) return false;

	for (const TPair<FName, double>& Stat : Save->Stats) WriteStat(Stats, Stat.Key, Stat.Value);
	if (Save->TimeOfDayHours >= 0.0 && Pawn->HasAuthority())
		if (ATOLTimeOfDay* Time = UTOLTimeOfDaySubsystem::GetOrSpawn(Pawn->GetWorld())) Time->SetHours(Save->TimeOfDayHours);

	if (UTOLCutTraceComponent* CutTrace = Pawn->FindComponentByClass<UTOLCutTraceComponent>())
		if (!Save->AxeRow.IsNone() && CutTrace->AxeData.DataTable)
		{
			FDataTableRowHandle Row;
			Row.DataTable = CutTrace->AxeData.DataTable;
			Row.RowName = Save->AxeRow;
			if (CutTrace->EquipAxe(Row, Save->AxeDurability))
			{
				// The hand-held axe shows the row's mesh and material, as after buying it in the shop.
				const uint8* const* RowData = Row.DataTable->GetRowMap().Find(Row.RowName);
				const UScriptStruct* Struct = Row.DataTable->GetRowStruct();
				if (UStaticMeshComponent* AxeMesh = RowData ? FindAxeMesh(Pawn) : nullptr)
				{
					if (UStaticMesh* Mesh = Cast<UStaticMesh>(ReadRowObject(Struct, *RowData, TEXT("Mesh"))))
						AxeMesh->SetStaticMesh(Mesh);
					if (UMaterialInterface* Material = Cast<UMaterialInterface>(ReadRowObject(Struct, *RowData, TEXT("Material"))))
						AxeMesh->SetMaterial(0, Material);
				}
			}
			else UE_LOG(LogTOLSave, Warning, TEXT("Saved axe row %s is not in DT_Axe any more; kept the default axe."), *Save->AxeRow.ToString());
		}

	Pawn->SetActorLocationAndRotation(Save->PlayerTransform.GetLocation(), Save->PlayerTransform.GetRotation(), false, nullptr,
		ETeleportType::ResetPhysics);
	if (APlayerController* Controller = Cast<APlayerController>(Pawn->GetController()))
	{
		Controller->SetControlRotation(Save->ControlRotation);
		// Loading from the pause menu left the UI input mode behind.
		Controller->SetInputMode(FInputModeGameOnly());
		Controller->SetShowMouseCursor(false);
	}
	if (ACharacter* Character = Cast<ACharacter>(Pawn))
		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
			Movement->DisableMovement();
			bHoldingPawn = true;
			HeldPawn = Pawn;
			HoldStartTime = FPlatformTime::Seconds();
			StreamedFrames = 0;
		}
	UE_LOG(LogTOLSave, Log, TEXT("Applied save at %s."), *Save->PlayerTransform.GetLocation().ToString());
	return true;
}
