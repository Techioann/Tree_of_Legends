#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TOLSaveGame.h"
#include "TOLSaveMenuWidget.generated.h"

class STOLSaveMenu;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTOLSaveMenuClosedSignature);

/**
 * Save / Load screen with one card per save slot (date, coins, axe, play time). Built in C++ (Slate), styled like
 * the settings menu. Save mode asks before overwriting; Load mode asks before throwing away a running game.
 * Esc = back / cancel dialog.
 */
UCLASS(Blueprintable, meta=(DisplayName="TOL Save Menu Widget"))
class TREE_OF_LEGENDS_API UTOLSaveMenuWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Save")
	ETOLSaveMenuMode Mode = ETOLSaveMenuMode::Load;

	/** Fired after the menu has removed itself from the screen. */
	UPROPERTY(BlueprintAssignable, Category="Save")
	FTOLSaveMenuClosedSignature OnClosed;

	UFUNCTION(BlueprintCallable, Category="Save")
	void RequestClose();

	/**
	 * Opens the save or load screen for the first local player. HideWhileOpen (the calling menu, by default) has its
	 * title and buttons hidden until this closes, then gets keyboard focus back.
	 */
	UFUNCTION(BlueprintCallable, Category="Save", meta=(WorldContext="WorldContextObject", DefaultToSelf="HideWhileOpen"))
	static UTOLSaveMenuWidget* OpenSaveMenu(UObject* WorldContextObject, ETOLSaveMenuMode InMode, UUserWidget* HideWhileOpen, int32 ZOrder = 100);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	void HandleMenuClosed();
	void HideOwnerItems();
	void RestoreOwnerItems();

	TSharedPtr<STOLSaveMenu> Menu;
	TWeakObjectPtr<UUserWidget> OwnerMenu;
	TMap<TWeakObjectPtr<UWidget>, ESlateVisibility> HiddenItems;
};
