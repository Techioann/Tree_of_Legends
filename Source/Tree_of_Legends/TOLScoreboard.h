#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InputCoreTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "TOLScoreboard.generated.h"

class AGameModeBase;
class APlayerController;
class APlayerState;
class STOLScoreboard;
class UEnhancedInputComponent;
class UInputAction;
class UInputComponent;
class UInputMappingContext;

/**
 * Player list (Tab) and money transfers, server side.
 * Gives every PlayerState a UTOLPlayerInfoComponent (public data: wallet, host flag) and every player controller a
 * UTOLScoreboardComponent (owner UI + transfer requests). Works in every game world; transfers need a second player.
 */
UCLASS()
class TREE_OF_LEGENDS_API UTOLScoreboardSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** BPC_PlayerStats "Money Current" of the player's pawn, in cents (ValueMinor). False without pawn / stats. */
	static bool ReadWalletMinor(const APlayerState* PlayerState, int64& OutMinor);
	static bool WriteWalletMinor(APlayerState* PlayerState, int64 Minor);

	/** "$12.50" */
	static FString FormatMoney(int64 Minor);

	/** "1.5", "1,50", "$2" -> cents. False for anything that is not a positive amount with at most 2 decimals. */
	static bool ParseMoney(const FString& Text, int64& OutMinor);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void OnPostLogin(AGameModeBase* GameMode, APlayerController* Controller);
	void AddComponents(APlayerController* Controller);

	FDelegateHandle PostLoginHandle;
};

/** Public per-player data on the PlayerState (replicated to everyone). The server copies it from the pawn. */
UCLASS(ClassGroup=(TOL))
class TREE_OF_LEGENDS_API UTOLPlayerInfoComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UTOLPlayerInfoComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Money of this player in cents; -1 while the pawn (and its stats) is not there. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category="Scoreboard")
	int64 WalletMinor = -1;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Scoreboard")
	bool bIsHost = false;

	/** Server: refresh WalletMinor now (after a transfer). */
	void RefreshWallet();
};

/**
 * Per-player scoreboard on the player controller (replicated to its owner only).
 * Owner: hold Tab = player list (name, host, ping, wallet). Right mouse button while it is open = focus mode
 * (cursor, list stays open): send money to another player, host can kick. Tab / Esc / right mouse closes it.
 * Server: validates transfers (amount, balance, target, cooldown) and moves the money.
 */
UCLASS(ClassGroup=(TOL))
class TREE_OF_LEGENDS_API UTOLScoreboardComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UTOLScoreboardComponent();

	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Held to show the list. */
	UPROPERTY(EditAnywhere, Category="Scoreboard")
	FKey ShowKey;

	/** Pressed while the list is shown: focus mode (mouse cursor, transfers). */
	UPROPERTY(EditAnywhere, Category="Scoreboard")
	FKey FocusKey;

	/** Server: minimum seconds between two transfers of one player. */
	UPROPERTY(EditAnywhere, Category="Scoreboard")
	float TransferCooldown = 1.f;

	UFUNCTION(BlueprintPure, Category="Scoreboard")
	bool IsShown() const { return bShown; }

	UFUNCTION(BlueprintPure, Category="Scoreboard")
	bool IsFocused() const { return bFocused; }

	/** Owner: ask the server to move AmountMinor cents to Target (same path as the Send button). */
	UFUNCTION(BlueprintCallable, Category="Scoreboard")
	void RequestTransfer(APlayerState* Target, int64 AmountMinor);

	UFUNCTION(BlueprintCallable, Category="Scoreboard")
	void Show();

	UFUNCTION(BlueprintCallable, Category="Scoreboard")
	void Hide();

	UFUNCTION(BlueprintCallable, Category="Scoreboard")
	void EnterFocus();

	UFUNCTION(Server, Reliable)
	void ServerTransfer(APlayerState* Target, int64 AmountMinor);

	UFUNCTION(Client, Reliable)
	void ClientTransferResult(bool bSuccess, const FString& Message);

	/** Last transfer result shown under the list (owner). */
	const FString& GetLastResult() const { return LastResult; }
	bool WasLastResultSuccess() const { return bLastResultSuccess; }

private:
	APlayerController* GetController() const;
	bool IsLocalOwner() const;
	void SetupLocalUI();
	void TeardownLocalUI();
	void HandleShowPressed();
	void HandleShowReleased();
	void HandleFocusAction();
	void ExitFocus();
	void SetFocusKeyBlocked(bool bBlocked);
	void TransferResult(bool bSuccess, const FString& Message);

	TSharedPtr<STOLScoreboard> Board;
	bool bShown = false;
	bool bFocused = false;
	bool bFocusKeyBlocked = false;
	double LastTransferTime = -1000.0;
	FString LastResult;
	bool bLastResultSuccess = false;

	UPROPERTY(Transient)
	TObjectPtr<UInputComponent> BoardInput;

	/** Runtime mapping (high priority) so the focus key does not also grab while the list is open. */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> FocusContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> FocusAction;

	UPROPERTY(Transient)
	TObjectPtr<UEnhancedInputComponent> FocusInput;
};
