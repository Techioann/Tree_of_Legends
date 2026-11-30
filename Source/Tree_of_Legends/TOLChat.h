#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InputCoreTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "TOLChat.generated.h"

class AController;
class AGameModeBase;
class APlayerController;
class APlayerState;
class STOLChatBox;
class UInputComponent;

/** One chat line. Sender is empty for system lines (player joined / left / removed, anti-spam notices). */
USTRUCT(BlueprintType)
struct FTOLChatLine
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Chat")
	FString Sender;

	UPROPERTY(BlueprintReadOnly, Category="Chat")
	FString Text;

	UPROPERTY(BlueprintReadOnly, Category="Chat")
	bool bSystem = false;
};

/**
 * Multiplayer chat, server side (listen server only; standalone games have no chat).
 * Gives every player controller a UTOLChatComponent at login, relays checked messages to all players,
 * announces joins, departures and kicks, and keeps a short history for players whose component arrives later.
 */
UCLASS()
class TREE_OF_LEGENDS_API UTOLChatSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static constexpr int32 MaxMessageLength = 120;
	static constexpr int32 HistoryLength = 30;

	static UTOLChatSubsystem* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** Server: sends Line to every player whose chat is ready, and keeps it for late joiners. */
	void Broadcast(const FTOLChatLine& Line);
	void BroadcastSystem(const FString& Text);

	/** Server: the host is removing this player; announce it as a kick instead of "left". */
	void NotifyKicked(APlayerState* PlayerState);

	const TArray<FTOLChatLine>& GetHistory() const { return History; }

	/** Name shown in chat: the same as the head tag (player name without the LAN/PIE id suffix). */
	static FString DisplayName(const APlayerState* PlayerState);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	bool IsChatWorld() const;
	void OnPostLogin(AGameModeBase* GameMode, APlayerController* Controller);
	void OnLogout(AGameModeBase* GameMode, AController* Exiting);
	void AddChatComponent(APlayerController* Controller);

	TArray<FTOLChatLine> History;
	TSet<TWeakObjectPtr<APlayerState>> Kicked;
	FDelegateHandle PostLoginHandle;
	FDelegateHandle LogoutHandle;
};

/**
 * Per-player chat on the player controller (replicated to its owner only).
 * Owner: T opens the chat box, Enter sends, Esc closes. While typing the game gets no input
 * (no movement, mouse look, wheel, axe or pause shortcuts). Lines fade after a few seconds and
 * come back while the box is open.
 * Server: validates what its owner sends (length, empty text, rate limit) before relaying it.
 */
UCLASS(ClassGroup=(TOL))
class TREE_OF_LEGENDS_API UTOLChatComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UTOLChatComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Key that opens the chat box (released, so its letter is not typed into the box). Enter sends, Esc closes. */
	UPROPERTY(EditAnywhere, Category="Chat")
	FKey OpenKey;

	/** Seconds a new line stays fully visible while the box is closed, then the fade time. */
	UPROPERTY(EditAnywhere, Category="Chat")
	float VisibleSeconds = 8.f;

	UPROPERTY(EditAnywhere, Category="Chat")
	float FadeSeconds = 2.f;

	/** Anti-spam (server): at most BurstCount messages per BurstSeconds, and MinInterval between two. */
	UPROPERTY(EditAnywhere, Category="Chat")
	int32 BurstCount = 4;

	UPROPERTY(EditAnywhere, Category="Chat")
	float BurstSeconds = 5.f;

	UPROPERTY(EditAnywhere, Category="Chat")
	float MinInterval = 0.4f;

	/** Owner: send a message (same path as typing it and pressing Enter). */
	UFUNCTION(BlueprintCallable, Category="Chat")
	void Say(const FString& Text);

	UFUNCTION(BlueprintCallable, Category="Chat")
	void OpenChat();

	UFUNCTION(BlueprintCallable, Category="Chat")
	void CloseChat();

	UFUNCTION(BlueprintPure, Category="Chat")
	bool IsChatOpen() const { return bOpen; }

	/** Lines this player has received (oldest first). */
	UFUNCTION(BlueprintPure, Category="Chat")
	TArray<FTOLChatLine> GetLines() const;

	UFUNCTION(Server, Reliable)
	void ServerReady();

	UFUNCTION(Server, Reliable)
	void ServerSay(const FString& Text);

	UFUNCTION(Client, Reliable)
	void ClientReceive(const FTOLChatLine& Line);

	UFUNCTION(Client, Reliable)
	void ClientHistory(const TArray<FTOLChatLine>& HistoryLines);

	/** Server: true once the owner's copy exists and can receive lines. */
	bool IsReadyForLines() const { return bReady; }

	/** Server and owner: deliver a line (RPC for remote owners, direct call for the host). */
	void Deliver(const FTOLChatLine& Line);

	/** Trims, drops control characters and limits the length. Empty result = nothing to send. */
	static FString CleanMessage(const FString& Text);

private:
	struct FShownLine
	{
		FTOLChatLine Line;
		double Time = 0.0;
	};

	void Receive(const FTOLChatLine& Line);
	APlayerController* GetController() const;
	bool IsLocalOwner() const;
	void SetupLocalUI();
	void TeardownLocalUI();
	void HandleOpenPressed();
	void HandleOpenReleased();
	void HandleBoxSubmit(const FString& Text);
	void RefreshBox();

	TArray<FShownLine> Lines;
	TArray<double> SentTimes;
	bool bReady = false;
	bool bOpen = false;
	bool bOpenArmed = false;
	double LastCloseTime = -1.0;

	TSharedPtr<STOLChatBox> Box;
	UPROPERTY(Transient)
	TObjectPtr<UInputComponent> ChatInput;
};
