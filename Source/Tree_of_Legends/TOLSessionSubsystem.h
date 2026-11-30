#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSessionSettings.h"
#include "TOLSessionSubsystem.generated.h"

class AGameModeBase;
class APlayerState;
class UNetDriver;
class UGameViewportClient;
class SWidget;
class FOnlineSessionSearch;
class FOnlineSessionSearchResult;
struct FUniqueNetIdRepl;

UENUM(BlueprintType)
enum class ETOLSessionVisibility : uint8
{
	Public,       // listed in the server browser
	FriendsOnly,  // not listed; Steam friends join from the Friends tab
	InviteOnly    // only invited players
};

USTRUCT(BlueprintType)
struct FTOLHostSettings
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Session") FString ServerName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Session") int32 MaxPlayers = 4;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Session") ETOLSessionVisibility Visibility = ETOLSessionVisibility::Public;
	/** Empty = no password. Never advertised; the host checks it when a player logs in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Session") FString Password;
};

/** One row of the server browser. */
struct FTOLServerEntry
{
	FString Name;
	FString Host;
	int32 Players = 0;
	int32 MaxPlayers = 0;
	int32 PingMs = -1;
	bool bPassword = false;
	int32 ResultIndex = INDEX_NONE;
};

/** One Steam friend. */
struct FTOLFriendEntry
{
	FString Name;
	FUniqueNetIdPtr Id;
	bool bOnline = false;
	bool bPlayingThisGame = false;
	bool bJoinable = false;
	bool bInMyGame = false;
	FString Status;
};

/** One player of the current game (from the GameState). */
struct FTOLPlayerEntry
{
	FString Name;
	int32 PingMs = 0;
	bool bHost = false;
	bool bLocal = false;
	TWeakObjectPtr<APlayerState> PlayerState;
};

DECLARE_MULTICAST_DELEGATE(FTOLSessionListChanged);

/**
 * Steam multiplayer for the menus: hosting (name, player limit, visibility, password), server browser, Steam
 * friends (join the game a friend plays, invite friends), players of the current game (kick), invites.
 *
 * Passwords are checked by the host: the joining client sends the password as a travel URL option, and a
 * PreLogin hook rejects a wrong one (the client gets "Wrong password" back). Players the host invited skip it.
 * Sessions are cleaned up whenever a standalone map (the main menu) loads.
 */
UCLASS(Config=GameUserSettings)
class TREE_OF_LEGENDS_API UTOLSessionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UTOLSessionSubsystem* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---- Hosting -----------------------------------------------------------------------------------------
	/** Map that a hosted game opens (as a listen server). */
	UPROPERTY(Config, EditAnywhere, Category="Session")
	FString GameMap = TEXT("/Game/Maps/World");

	/** Remembers the settings (not the password) and creates the session; the game map opens when it is ready.
	 * Without a working online subsystem the map still opens as a listen server, just without a session. */
	bool HostGame(const FTOLHostSettings& Settings, const FString& MapOverride = FString());
	/** Host with the settings of the HOST GAME tab (used by Load from the main menu). */
	UFUNCTION(BlueprintCallable, Category="Session", meta=(WorldContext="WorldContextObject"))
	static bool HostGameWithLastSettings(UObject* WorldContextObject, const FString& MapOverride);

	FTOLHostSettings GetLastHostSettings() const;
	void SetLastHostSettings(const FTOLHostSettings& Settings);
	FString DefaultServerName() const;

	// ---- Server browser ----------------------------------------------------------------------------------
	bool RefreshServers();
	bool IsSearchingServers() const { return bSearchingServers; }
	const TArray<FTOLServerEntry>& GetServers() const { return Servers; }
	FTOLSessionListChanged OnServersChanged;

	// ---- Friends ------------------------------------------------------------------------------------------
	bool RefreshFriends();
	bool IsReadingFriends() const { return bReadingFriends; }
	const TArray<FTOLFriendEntry>& GetFriends() const { return Friends; }
	FTOLSessionListChanged OnFriendsChanged;
	bool JoinFriend(const FTOLFriendEntry& Friend);
	bool InviteFriend(const FTOLFriendEntry& Friend);
	/** Steam overlay invite dialog. */
	bool ShowInviteOverlay();

	// ---- Joining ------------------------------------------------------------------------------------------
	/** Joins a browser row. A locked server without Password raises the password prompt instead. */
	bool JoinServer(int32 ResultIndex, const FString& Password = FString());
	/** Set when a server needs a password before joining (browser, friend, invite); the menu asks for it. */
	bool IsPasswordRequired() const { return PendingResult.IsValid(); }
	FString GetPendingServerName() const;
	void SubmitPassword(const FString& Password);
	void CancelPendingJoin();
	bool IsJoining() const { return bJoining; }

	// ---- Current game -------------------------------------------------------------------------------------
	bool IsInOnlineGame() const;
	bool IsHosting() const;
	TArray<FTOLPlayerEntry> GetPlayers() const;
	bool KickPlayer(const FTOLPlayerEntry& Player);
	/** Name, visibility, password and player count of the game we are in (empty when not in one). */
	FText GetCurrentGameSummary() const;

	// ---- Status line ----------------------------------------------------------------------------------------
	FText GetStatus() const { return Status; }
	bool IsStatusError() const { return bStatusError; }
	/** An error that happened while no menu was open (e.g. wrong password -> back in the main menu).
	 * OutTitle is set when the player was in a game and lost it (host left, kicked, connection lost):
	 * the menu shows that as a dialog with OK. Join errors have no title and only use the status line. */
	bool TakeUnseenError(FText& OutError, FText* OutTitle = nullptr);
	bool HasUnseenError() const { return bUnseenError; }
	void ClearStatus() { Status = FText::GetEmpty(); bStatusError = false; }

	/** Online platform name for the UI ("Steam", "NULL", or empty when there is none). */
	FString GetPlatformName() const;
	/** Steam name of the local player (empty without an online subsystem). */
	FString GetLocalNickname() const;

private:
	UPROPERTY(Config) FString LastServerName;
	UPROPERTY(Config) int32 LastMaxPlayers = 4;
	UPROPERTY(Config) uint8 LastVisibility = 0;
	FString LastPassword; // memory only

	IOnlineSessionPtr Sessions() const;
	FUniqueNetIdPtr LocalUserId() const;
	void SetStatus(const FText& Text, bool bError = false);

	void CreateSessionNow();
	void OnCreateSessionComplete(FName SessionName, bool bOk);
	void OpenGameMap();
	void DestroySessionThen(TFunction<void()> Next);
	void OnDestroySessionComplete(FName SessionName, bool bOk);

	void OnFindSessionsComplete(bool bOk);
	void OnFindFriendSessionComplete(int32 LocalUserNum, bool bOk, const TArray<FOnlineSessionSearchResult>& Results);
	void OnReadFriendsComplete(int32 LocalUserNum, bool bOk, const FString& ListName, const FString& Error);
	void OnInviteAccepted(const bool bOk, const int32 ControllerId, FUniqueNetIdPtr UserId, const FOnlineSessionSearchResult& Result);

	void JoinResult(const FOnlineSessionSearchResult& Result, const FString& Password);
	void JoinResultNow(const FOnlineSessionSearchResult& Result, const FString& Password);
	void OnJoinSessionComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result);

	void OnPreLogin(AGameModeBase* GameMode, const FUniqueNetIdRepl& NewPlayer, FString& ErrorMessage);
	void OnPostLoadMap(UWorld* World);
	void OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error);
	void OnNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Error);
	/** bLostConnection: the connection died (timeout, closed socket) instead of the host telling us why. */
	void HandleConnectionError(const FString& Error, bool bLostConnection);

	// Client: "waiting for the host" banner while no packets arrive, until the connection times out.
	bool TickConnection(float DeltaTime);
	void ShowLostBanner(UWorld* World);
	void HideLostBanner();
	FTSTicker::FDelegateHandle ConnectionTicker;
	TSharedPtr<SWidget> LostBanner;
	TWeakObjectPtr<UGameViewportClient> LostBannerViewport;
	float LostRemaining = 0.f;
	/** The host's failure message is followed by "connection lost" once the socket closes: keep the first reason. */
	TWeakObjectPtr<UNetDriver> ReportedDriver;

	FTOLHostSettings PendingHost;
	FString PendingMap;
	bool bHostPending = false;
	FString HostPassword;                 // server: the password of the game we host
	TSet<FString> InvitedIds;             // server: players invited by the host skip the password
	FTOLHostSettings ActiveHost;          // server: settings of the hosted game
	bool bHosting = false;

	TSharedPtr<FOnlineSessionSearch> Search;
	TArray<FTOLServerEntry> Servers;
	bool bSearchingServers = false;

	TArray<FTOLFriendEntry> Friends;
	bool bReadingFriends = false;

	TSharedPtr<FOnlineSessionSearchResult> PendingResult; // waiting for a password
	TSharedPtr<FOnlineSessionSearchResult> LastJoinResult; // re-prompt after "wrong password"
	FString PendingPassword;              // sent with the travel URL after JoinSession
	bool bJoining = false;
	double JoinStartTime = 0.0;

	TFunction<void()> AfterDestroy;
	FDelegateHandle CreateHandle, DestroyHandle, FindHandle, FindFriendHandle, JoinHandle, InviteHandle;
	FDelegateHandle PreLoginHandle, PostLoadHandle, TravelFailureHandle, NetworkFailureHandle;

	FText Status;
	FText UnseenTitle;
	bool bStatusError = false;
	bool bUnseenError = false;
};
