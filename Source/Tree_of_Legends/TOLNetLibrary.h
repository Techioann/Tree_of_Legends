#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TOLNetLibrary.generated.h"

class UUserWidget;

UCLASS()
class TREE_OF_LEGENDS_API UTOLNetLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/**
	 * Name for a head tag widget (WBP_HeadTag in a widget component above a character): the name of the player who
	 * controls THAT character, not of the local player. LAN/PIE names lose their "-<32 hex>" id suffix.
	 */
	UFUNCTION(BlueprintPure, Category="Multiplayer", meta=(DefaultToSelf="Widget"))
	static FText GetHeadTagName(UUserWidget* Widget);

	/** Player name without the "-<32 hex>" id suffix that LAN/null online subsystems append. */
	UFUNCTION(BlueprintPure, Category="Multiplayer")
	static FString CleanPlayerName(const FString& Name);
};
