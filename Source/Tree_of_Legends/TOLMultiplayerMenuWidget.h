#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Extensions/UserWidgetExtension.h"
#include "TOLMultiplayerMenuWidget.generated.h"

class STOLMultiplayerMenu;

UENUM(BlueprintType)
enum class ETOLMultiplayerTab : uint8
{
	Servers,
	Friends,
	Host,
	Players
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTOLMultiplayerMenuClosedSignature);

/**
 * Steam multiplayer screen (C++ Slate, styled like the save menu).
 * Main menu: SERVERS (browser, password prompt), FRIENDS (join a friend's game), HOST GAME (name, players,
 * visibility, password). In game: PLAYERS (list, kick for the host) and FRIENDS (invite). Esc = back.
 */
UCLASS(Blueprintable, meta=(DisplayName="TOL Multiplayer Menu Widget"))
class TREE_OF_LEGENDS_API UTOLMultiplayerMenuWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Multiplayer")
	ETOLMultiplayerTab Tab = ETOLMultiplayerTab::Servers;

	UPROPERTY(BlueprintAssignable, Category="Multiplayer")
	FTOLMultiplayerMenuClosedSignature OnClosed;

	UFUNCTION(BlueprintCallable, Category="Multiplayer")
	void RequestClose();

	/** Opens the screen for the first local player; HideWhileOpen has its title and buttons hidden meanwhile. */
	UFUNCTION(BlueprintCallable, Category="Multiplayer", meta=(WorldContext="WorldContextObject", DefaultToSelf="HideWhileOpen"))
	static UTOLMultiplayerMenuWidget* OpenMultiplayerMenu(UObject* WorldContextObject, ETOLMultiplayerTab InTab, UUserWidget* HideWhileOpen, int32 ZOrder = 100);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	void HandleMenuClosed();
	void HideOwnerItems();
	void RestoreOwnerItems();

	TSharedPtr<STOLMultiplayerMenu> Menu;
	TWeakObjectPtr<UUserWidget> OwnerMenu;
	TMap<TWeakObjectPtr<UWidget>, ESlateVisibility> HiddenItems;
};

/**
 * Wires menu buttons by name: B_Host opens HOST GAME, B_Join opens SERVERS on the main menu (the one with B_Host)
 * and PLAYERS in the pause menu, B_Players opens PLAYERS. Their Blueprint click handlers are replaced. A connection error that happened while no menu was
 * open (wrong password, kicked, host left) reopens the screen on the main menu so the player sees it.
 */
UCLASS()
class TREE_OF_LEGENDS_API UTOLMultiplayerMenuButtons : public UUserWidgetExtension
{
	GENERATED_BODY()
public:
	static const FName HostButtonName;
	static const FName JoinButtonName;
	static const FName PlayersButtonName;

	/** Call from the menu's NativeConstruct. */
	static void BindTo(UUserWidget* Menu);

private:
	UFUNCTION()
	void HandleHost();
	UFUNCTION()
	void HandleJoin();
	UFUNCTION()
	void HandlePlayers();
};
