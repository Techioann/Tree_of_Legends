#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TOLSaveGame.h"
#include "TOLSaveSubsystem.generated.h"

class APawn;
class UWorld;

/**
 * Save slots for Tree of Legends (Saved/SaveGames/TOL_Slot_N.sav).
 * Saving stores the local player: position, camera, BPC_PlayerStats values (money, health, stamina) and the equipped
 * axe with its durability. Loading opens the saved map (from the main menu through BP_GI_Base CreateSession, like
 * Host), waits for the player pawn, applies the stored state, and holds the pawn in place until the ground around
 * it has streamed in, so a far-away save point doesn't drop the player through unloaded terrain.
 */
UCLASS()
class TREE_OF_LEGENDS_API UTOLSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static constexpr int32 NumSlots = 3;

	static UTOLSaveSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Writes the current game to a slot (0-based). Fails on the main menu or on a client. */
	UFUNCTION(BlueprintCallable, Category="Save")
	bool SaveToSlot(int32 SlotIndex, FText& OutError);

	/** Opens the slot's map and restores the player there. */
	UFUNCTION(BlueprintCallable, Category="Save")
	bool LoadFromSlot(int32 SlotIndex, FText& OutError);

	UFUNCTION(BlueprintCallable, Category="Save")
	bool DeleteSlot(int32 SlotIndex);

	UFUNCTION(BlueprintPure, Category="Save")
	FTOLSaveSlotInfo GetSlotInfo(int32 SlotIndex) const;

	/** Most recently written slot, or -1 when there are no usable saves. */
	UFUNCTION(BlueprintPure, Category="Save")
	int32 GetLatestSlot() const;

	/** False on the main menu (no player) or on a client of someone else's game; OutReason says why. */
	UFUNCTION(BlueprintPure, Category="Save")
	bool CanSaveNow(FText& OutReason) const;

	/** True while a running game (a player pawn) exists, i.e. loading would throw away current progress. */
	UFUNCTION(BlueprintPure, Category="Save")
	bool IsInGame() const;

	/** A load is opening its map or still placing the player. */
	UFUNCTION(BlueprintPure, Category="Save")
	bool IsLoading() const;

	/** Main menu "Continue": loads the most recent save. Returns false when there is none. */
	UFUNCTION(BlueprintCallable, Category="Save", meta=(WorldContext="WorldContextObject"))
	static bool ContinueLatestSave(UObject* WorldContextObject);

	UFUNCTION(BlueprintPure, Category="Save", meta=(WorldContext="WorldContextObject"))
	static bool HasAnySaveGame(UObject* WorldContextObject);

	static FString SlotName(int32 SlotIndex);

private:
	void OnPostLoadMap(UWorld* World);
	bool TickApply(float DeltaTime);
	bool ApplyPending(APawn* Pawn);
	void StopTicker();
	UWorld* GetGameWorld() const;
	APawn* GetLocalPawn() const;
	double GetPlayTime() const;
	void InvalidateCache() const { CachedInfo.Reset(); }

	/** Save being loaded; applied to the next player pawn that appears. */
	UPROPERTY(Transient)
	TObjectPtr<UTOLSaveGame> PendingSave;

	double PendingStartTime = 0.0;
	int32 PawnFrames = 0;
	/** After applying: wait for streaming and ground under the pawn, then give movement back. */
	bool bHoldingPawn = false;
	double HoldStartTime = 0.0;
	int32 StreamedFrames = 0;
	TWeakObjectPtr<APawn> HeldPawn;

	/** Play time of the loaded save; the current world's time is added on top. */
	double PlayTimeBase = 0.0;
	TWeakObjectPtr<UWorld> PlayTimeWorld;

	FDelegateHandle PostLoadHandle;
	FTSTicker::FDelegateHandle TickHandle;

	mutable TMap<int32, FTOLSaveSlotInfo> CachedInfo;
};
