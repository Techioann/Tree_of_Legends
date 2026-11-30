#pragma once

#include "CoreMinimal.h"
#include "Extensions/UserWidgetExtension.h"
#include "TOLSaveMenuButtons.generated.h"

class UUserWidget;

/**
 * Wires the save buttons of a menu by name, like the Settings button: B_SaveGame (pause menu) opens the save screen,
 * B_LoadGame opens the load screen, B_Continue (main menu) loads the latest save and is collapsed when there is none.
 * Buttons that don't exist in a menu are skipped, so the same call serves the main and the pause menu.
 * Lives on the menu as a widget extension, so the menu owns it and the button delegates stay valid.
 */
UCLASS()
class TREE_OF_LEGENDS_API UTOLSaveMenuButtons : public UUserWidgetExtension
{
	GENERATED_BODY()
public:
	static const FName SaveButtonName;
	static const FName LoadButtonName;
	static const FName ContinueButtonName;

	/** Call from the menu's NativeConstruct (every time: it also refreshes the Continue button). */
	static void BindTo(UUserWidget* Menu);

private:
	UFUNCTION()
	void HandleSave();
	UFUNCTION()
	void HandleLoad();
	UFUNCTION()
	void HandleContinue();
};
