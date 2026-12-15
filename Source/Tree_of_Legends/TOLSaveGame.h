#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "TOLSaveGame.generated.h"

/** Which way the save menu works: pick a slot to write, or a slot to load. */
UENUM(BlueprintType)
enum class ETOLSaveMenuMode : uint8
{
	Save,
	Load
};

/** Contents of one save slot. Only the local player's state is stored; the world (cut trees, logs) starts fresh. */
UCLASS()
class TREE_OF_LEGENDS_API UTOLSaveGame : public USaveGame
{
	GENERATED_BODY()
public:
	static constexpr int32 CurrentVersion = 1;

	UPROPERTY() int32 Version = CurrentVersion;
	/** UTC. */
	UPROPERTY() FDateTime SavedAt;
	/** Long package name without the PIE prefix, e.g. /Game/Maps/World. */
	UPROPERTY() FString MapName;
	UPROPERTY() double PlayTimeSeconds = 0.0;

	UPROPERTY() FTransform PlayerTransform;
	UPROPERTY() FRotator ControlRotation = FRotator::ZeroRotator;

	/** BPC_PlayerStats values, by property name (Money Current, Health, Max Health, Stamina, Max Stamina). */
	UPROPERTY() TMap<FName, double> Stats;

	/** DT_Axe row on the CutTrace component, and its remaining durability. */
	UPROPERTY() FName AxeRow;
	UPROPERTY() double AxeDurability = 100.0;
	/** For the slot list only (DT_Axe Name column, or the row name). */
	UPROPERTY() FString AxeDisplayName;

	/** Time of day (0..24 hours, ATOLTimeOfDay); -1 = saved before day and night existed. */
	UPROPERTY() double TimeOfDayHours = -1.0;
};

/** What the save menu shows for a slot. */
USTRUCT(BlueprintType)
struct TREE_OF_LEGENDS_API FTOLSaveSlotInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Save") int32 SlotIndex = 0;
	UPROPERTY(BlueprintReadOnly, Category="Save") bool bExists = false;
	/** True when the file exists but can't be used (corrupt, or made by a newer version of the game). */
	UPROPERTY(BlueprintReadOnly, Category="Save") bool bUnreadable = false;
	UPROPERTY(BlueprintReadOnly, Category="Save") FDateTime SavedAt;
	UPROPERTY(BlueprintReadOnly, Category="Save") FString MapName;
	UPROPERTY(BlueprintReadOnly, Category="Save") double Money = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="Save") FString AxeName;
	UPROPERTY(BlueprintReadOnly, Category="Save") double PlayTimeSeconds = 0.0;
};
