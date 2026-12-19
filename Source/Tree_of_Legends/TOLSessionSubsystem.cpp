#include "TOLSessionSubsystem.h"

#include "Engine/Engine.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/GameViewportClient.h"
#include "Net/DataChannel.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interfaces/OnlineExternalUIInterface.h"
#include "Interfaces/OnlineFriendsInterface.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Interfaces/OnlinePresenceInterface.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Online/OnlineSessionNames.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "TimerManager.h"
#include "UObject/UObjectGlobals.h"
#include "TOLChat.h"

DEFINE_LOG_CATEGORY_STATIC(LogTOLSession, Log, All);

#if !UE_BUILD_SHIPPING
// Test hook: a password for listen servers that were not started from HOST GAME (e.g. multi-player PIE).
static TAutoConsoleVariable<FString> CVarDevPassword(TEXT("tol.Session.DevPassword"), TEXT(""),
	TEXT("Development only: password that a listen server not hosted through the menu requires from joining players."));
#endif

namespace
{
	// Session keys (Steam lobby data). TOLGAME marks our sessions in a shared app id.
	const FName KeyGame(TEXT("TOLGAME"));
	const FName KeyName(TEXT("TOLNAME"));
	const FName KeyLocked(TEXT("TOLLOCK"));
	const FName KeyVisibility(TEXT("TOLVIS"));
	const TCHAR* PasswordOption = TEXT("TOLPw=");
	// Sent from the host to a client with a wrong password (NMT_Failure); the client maps it to a message.
	const TCHAR* WrongPasswordError = TEXT("TOL_WRONG_PASSWORD");
	// Sent from the host to a player it kicks, right before the kick, so the client can say why it is back in the menu.
	const TCHAR* KickedError = TEXT("TOL_KICKED");
	// Seconds without a packet from the host before the client shows the "waiting for the host" banner.
	constexpr double LostBannerDelay = 3.0;
	constexpr int32 MaxPlayersLimit = 8;
	constexpr int32 MaxNameLength = 32;

	// The password travels as a URL option: hex keeps '?', '=', spaces and non-ASCII characters intact.
	FString EncodePassword(const FString& Password)
	{
		const FTCHARToUTF8 Utf8(*Password);
		return BytesToHex(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	}

	FString DecodePassword(const FString& Hex)
	{
		if (Hex.IsEmpty() || Hex.Len() % 2 != 0) return FString();
		TArray<uint8> Bytes;
		Bytes.SetNumZeroed(Hex.Len() / 2);
		HexToBytes(Hex, Bytes.GetData());
		const FUTF8ToTCHAR Wide(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
		return FString::ConstructFromPtrSize(Wide.Get(), Wide.Length());
	}

	// The NULL (LAN) subsystem appends a 32-digit GUID to the computer user name: "Name-5A84...".
	FString StripLanSuffix(FString Name)
	{
		const int32 Dash = Name.Len() - 33;
		if (Dash > 0 && Name[Dash] == TEXT('-')) Name.LeftInline(Dash);
		return Name;
	}

	FText VisibilityText(ETOLSessionVisibility Visibility)
	{
		switch (Visibility)
		{
		case ETOLSessionVisibility::FriendsOnly: return INVTEXT("Friends only");
		case ETOLSessionVisibility::InviteOnly: return INVTEXT("Invite only");
		default: return INVTEXT("Public");
		}
	}

	FString ReadString(const FOnlineSessionSettings& Settings, FName Key)
	{
		FString Value;
		Settings.Get(Key, Value);
		return Value;
	}

	int32 ReadInt(const FOnlineSessionSettings& Settings, FName Key)
	{
		int32 Value = 0;
		Settings.Get(Key, Value);
		return Value;
	}

	// The menus leave UI-only input behind. A hosted or joined map is always gameplay, so switch to game input once
	// the local controller exists (a client gets its controller from the host a moment after the map loads).
	void ApplyGameInputWhenReady(UWorld* World)
	{
		if (!World) return;
		TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
		TSharedRef<int32> Tries = MakeShared<int32>(0);
		TWeakObjectPtr<UWorld> WeakWorld(World);
		World->GetTimerManager().SetTimer(*Handle, FTimerDelegate::CreateLambda([WeakWorld, Handle, Tries]
		{
			UWorld* W = WeakWorld.Get();
			if (!W) return;
			APlayerController* Controller = W->GetGameInstance() ? W->GetGameInstance()->GetFirstLocalPlayerController(W) : nullptr;
			if (Controller && Controller->GetPawn())
			{
				Controller->SetInputMode(FInputModeGameOnly());
				Controller->SetShowMouseCursor(false);
			}
			if ((Controller && Controller->GetPawn()) || ++*Tries > 150) W->GetTimerManager().ClearTimer(*Handle);
		}), 0.1f, true);
	}
}

UTOLSessionSubsystem* UTOLSessionSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UTOLSessionSubsystem>() : nullptr;
}

void UTOLSessionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// L_World_V2 is the game map. GameMap is a saved setting, so players who hosted before still have the
	// old map (/Game/Maps/World) in GameUserSettings.ini: move them over, and fall back if the map is missing.
	{
		static const TCHAR* DefaultGameMap = TEXT("/Game/Maps/L_World_V2");
		if (GameMap.IsEmpty() || GameMap == TEXT("/Game/Maps/World") || !FPackageName::DoesPackageExist(GameMap))
		{
			UE_LOG(LogTOLSession, Log, TEXT("Game map %s -> %s."), *GameMap, DefaultGameMap);
			GameMap = DefaultGameMap;
			SaveConfig();
		}
	}
	PreLoginHandle = FGameModeEvents::GameModePreLoginEvent.AddUObject(this, &UTOLSessionSubsystem::OnPreLogin);
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UTOLSessionSubsystem::OnPostLoadMap);
	if (GEngine)
	{
		TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &UTOLSessionSubsystem::OnTravelFailure);
		NetworkFailureHandle = GEngine->OnNetworkFailure().AddUObject(this, &UTOLSessionSubsystem::OnNetworkFailure);
	}
	// Steam invites (overlay or our Invite button) accepted while the game runs.
	if (IOnlineSessionPtr Ses = Sessions())
		InviteHandle = Ses->AddOnSessionUserInviteAcceptedDelegate_Handle(
			FOnSessionUserInviteAcceptedDelegate::CreateUObject(this, &UTOLSessionSubsystem::OnInviteAccepted));
	ConnectionTicker = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UTOLSessionSubsystem::TickConnection), 0.25f);
}

void UTOLSessionSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(ConnectionTicker);
	HideLostBanner();
	FGameModeEvents::GameModePreLoginEvent.Remove(PreLoginHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	if (GEngine)
	{
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
		GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
	}
	if (IOnlineSessionPtr Ses = Sessions())
	{
		Ses->ClearOnSessionUserInviteAcceptedDelegate_Handle(InviteHandle);
		Ses->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
		Ses->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
		Ses->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
		Ses->ClearOnFindFriendSessionCompleteDelegate_Handle(0, FindFriendHandle);
		Ses->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
	}
	Super::Deinitialize();
}

IOnlineSessionPtr UTOLSessionSubsystem::Sessions() const
{
	const IOnlineSubsystem* Online = Online::GetSubsystem(GetWorld());
	return Online ? Online->GetSessionInterface() : nullptr;
}

FUniqueNetIdPtr UTOLSessionSubsystem::LocalUserId() const
{
	const ULocalPlayer* Player = GetGameInstance() ? GetGameInstance()->GetFirstGamePlayer() : nullptr;
	return Player ? Player->GetPreferredUniqueNetId().GetUniqueNetId() : nullptr;
}

FString UTOLSessionSubsystem::GetPlatformName() const
{
	const IOnlineSubsystem* Online = Online::GetSubsystem(GetWorld());
	return Online ? Online->GetSubsystemName().ToString() : FString();
}

void UTOLSessionSubsystem::SetStatus(const FText& Text, bool bError)
{
	Status = Text;
	bStatusError = bError;
	UE_LOG(LogTOLSession, Log, TEXT("%s%s"), bError ? TEXT("ERROR: ") : TEXT(""), *Text.ToString());
}

bool UTOLSessionSubsystem::TakeUnseenError(FText& OutError, FText* OutTitle)
{
	if (!bUnseenError) return false;
	bUnseenError = false;
	OutError = Status;
	if (OutTitle) *OutTitle = UnseenTitle;
	UnseenTitle = FText::GetEmpty();
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Hosting

FString UTOLSessionSubsystem::GetLocalNickname() const
{
	const IOnlineSubsystem* Online = Online::GetSubsystem(GetWorld());
	const IOnlineIdentityPtr Identity = Online ? Online->GetIdentityInterface() : nullptr;
	return StripLanSuffix(Identity.IsValid() ? Identity->GetPlayerNickname(0) : FString());
}

FString UTOLSessionSubsystem::DefaultServerName() const
{
	const FString Nick = GetLocalNickname();
	return Nick.IsEmpty() ? TEXT("Tree of Legends server") : FString::Printf(TEXT("%s's forest"), *Nick);
}

FTOLHostSettings UTOLSessionSubsystem::GetLastHostSettings() const
{
	FTOLHostSettings Settings;
	Settings.ServerName = LastServerName.IsEmpty() ? DefaultServerName() : LastServerName;
	Settings.MaxPlayers = FMath::Clamp(LastMaxPlayers, 1, MaxPlayersLimit);
	Settings.Visibility = static_cast<ETOLSessionVisibility>(FMath::Min<uint8>(LastVisibility, 2));
	Settings.Password = LastPassword;
	return Settings;
}

void UTOLSessionSubsystem::SetLastHostSettings(const FTOLHostSettings& Settings)
{
	LastServerName = Settings.ServerName;
	LastMaxPlayers = Settings.MaxPlayers;
	LastVisibility = static_cast<uint8>(Settings.Visibility);
	LastPassword = Settings.Password; // not written to disk
	SaveConfig();
}

bool UTOLSessionSubsystem::HostGameWithLastSettings(UObject* WorldContextObject, const FString& MapOverride)
{
	UTOLSessionSubsystem* Self = Get(WorldContextObject);
	return Self && Self->HostGame(Self->GetLastHostSettings(), MapOverride);
}

bool UTOLSessionSubsystem::HostGame(const FTOLHostSettings& In, const FString& MapOverride)
{
	if (bHostPending) return false;
	PendingMap = MapOverride.IsEmpty() ? GameMap : MapOverride;
	FTOLHostSettings Settings = In;
	Settings.ServerName = Settings.ServerName.TrimStartAndEnd().Left(MaxNameLength);
	if (Settings.ServerName.IsEmpty()) Settings.ServerName = DefaultServerName();
	Settings.MaxPlayers = FMath::Clamp(Settings.MaxPlayers, 1, MaxPlayersLimit);
	Settings.Password = Settings.Password.Left(MaxNameLength);
	SetLastHostSettings(Settings);
	PendingHost = Settings;
	bHostPending = true;

	const IOnlineSessionPtr Ses = Sessions();
	if (!Ses.IsValid())
	{
		SetStatus(INVTEXT("Steam is not available: starting without an online session (friends can't join)."), true);
		OpenGameMap();
		return true;
	}
	SetStatus(INVTEXT("Creating the game..."));
	if (Ses->GetNamedSession(NAME_GameSession)) DestroySessionThen([this] { CreateSessionNow(); });
	else CreateSessionNow();
	return true;
}

void UTOLSessionSubsystem::CreateSessionNow()
{
	const IOnlineSessionPtr Ses = Sessions();
	if (!Ses.IsValid()) { OpenGameMap(); return; }

	FOnlineSessionSettings Settings;
	const bool bLan = GetPlatformName() == TEXT("NULL");
	Settings.bIsLANMatch = bLan;
	Settings.NumPublicConnections = PendingHost.MaxPlayers;
	Settings.NumPrivateConnections = 0;
	Settings.bShouldAdvertise = PendingHost.Visibility != ETOLSessionVisibility::InviteOnly;
	Settings.bAllowJoinInProgress = true;
	Settings.bAllowInvites = true;
	Settings.bUsesPresence = true;
	Settings.bUseLobbiesIfAvailable = true;
	Settings.bAllowJoinViaPresence = true;
	Settings.bAllowJoinViaPresenceFriendsOnly = PendingHost.Visibility == ETOLSessionVisibility::FriendsOnly;
	Settings.Set(SETTING_MAPNAME, PendingMap, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(KeyGame, 1, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(KeyName, PendingHost.ServerName, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(KeyLocked, PendingHost.Password.IsEmpty() ? 0 : 1, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(KeyVisibility, int32(PendingHost.Visibility), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);

	CreateHandle = Ses->AddOnCreateSessionCompleteDelegate_Handle(
		FOnCreateSessionCompleteDelegate::CreateUObject(this, &UTOLSessionSubsystem::OnCreateSessionComplete));
	const FUniqueNetIdPtr User = LocalUserId();
	const bool bStarted = User.IsValid() ? Ses->CreateSession(*User, NAME_GameSession, Settings) : Ses->CreateSession(0, NAME_GameSession, Settings);
	if (!bStarted)
	{
		Ses->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
		SetStatus(INVTEXT("Could not create the online session: the game starts without one (friends can't join)."), true);
		OpenGameMap();
	}
}

void UTOLSessionSubsystem::OnCreateSessionComplete(FName SessionName, bool bOk)
{
	if (const IOnlineSessionPtr Ses = Sessions()) Ses->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
	if (bOk) SetStatus(FText::Format(INVTEXT("Hosting \"{0}\"."), FText::FromString(PendingHost.ServerName)));
	else SetStatus(INVTEXT("Could not create the online session: the game starts without one (friends can't join)."), true);
	OpenGameMap();
}

void UTOLSessionSubsystem::OpenGameMap()
{
	bHostPending = false;
	bHosting = true;
	ActiveHost = PendingHost;
	HostPassword = PendingHost.Password;
	InvitedIds.Reset();
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*(PendingMap.IsEmpty() ? GameMap : PendingMap)), true, TEXT("listen"));
}

void UTOLSessionSubsystem::DestroySessionThen(TFunction<void()> Next)
{
	const IOnlineSessionPtr Ses = Sessions();
	if (!Ses.IsValid() || !Ses->GetNamedSession(NAME_GameSession))
	{
		if (Next) Next();
		return;
	}
	if (DestroyHandle.IsValid()) // already destroying: run Next after it
	{
		if (Next)
		{
			TFunction<void()> Previous = MoveTemp(AfterDestroy);
			AfterDestroy = [Previous, Next] { if (Previous) Previous(); Next(); };
		}
		return;
	}
	AfterDestroy = MoveTemp(Next);
	DestroyHandle = Ses->AddOnDestroySessionCompleteDelegate_Handle(
		FOnDestroySessionCompleteDelegate::CreateUObject(this, &UTOLSessionSubsystem::OnDestroySessionComplete));
	if (!Ses->DestroySession(NAME_GameSession)) OnDestroySessionComplete(NAME_GameSession, false);
}

void UTOLSessionSubsystem::OnDestroySessionComplete(FName SessionName, bool bOk)
{
	if (const IOnlineSessionPtr Ses = Sessions()) Ses->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
	DestroyHandle.Reset();
	UE_LOG(LogTOLSession, Log, TEXT("Session %s destroyed (%s)."), *SessionName.ToString(), bOk ? TEXT("ok") : TEXT("failed"));
	TFunction<void()> Next = MoveTemp(AfterDestroy);
	AfterDestroy = nullptr;
	if (Next) Next();
}

// ---------------------------------------------------------------------------------------------------------------
// Server browser

bool UTOLSessionSubsystem::RefreshServers()
{
	if (bSearchingServers) return false;
	const IOnlineSessionPtr Ses = Sessions();
	if (!Ses.IsValid()) { SetStatus(INVTEXT("Steam is not running, so servers can't be listed."), true); return false; }
	Search = MakeShared<FOnlineSessionSearch>();
	Search->MaxSearchResults = 200;
	Search->bIsLanQuery = GetPlatformName() == TEXT("NULL");
	Search->QuerySettings.Set(SEARCH_LOBBIES, true, EOnlineComparisonOp::Equals);
	Search->QuerySettings.Set(KeyGame, 1, EOnlineComparisonOp::Equals);
	FindHandle = Ses->AddOnFindSessionsCompleteDelegate_Handle(
		FOnFindSessionsCompleteDelegate::CreateUObject(this, &UTOLSessionSubsystem::OnFindSessionsComplete));
	bSearchingServers = true;
	SetStatus(INVTEXT("Searching for servers..."));
	const FUniqueNetIdPtr User = LocalUserId();
	const bool bStarted = User.IsValid() ? Ses->FindSessions(*User, Search.ToSharedRef()) : Ses->FindSessions(0, Search.ToSharedRef());
	if (!bStarted)
	{
		Ses->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
		bSearchingServers = false;
		SetStatus(INVTEXT("The server search could not start."), true);
		return false;
	}
	OnServersChanged.Broadcast();
	return true;
}

void UTOLSessionSubsystem::OnFindSessionsComplete(bool bOk)
{
	if (const IOnlineSessionPtr Ses = Sessions()) Ses->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
	bSearchingServers = false;
	Servers.Reset();
	const FUniqueNetIdPtr Me = LocalUserId();
	if (Search.IsValid())
		for (int32 i = 0; i < Search->SearchResults.Num(); ++i)
		{
			const FOnlineSessionSearchResult& Result = Search->SearchResults[i];
			const FOnlineSessionSettings& Settings = Result.Session.SessionSettings;
			if (!Result.IsValid() || ReadInt(Settings, KeyGame) != 1) continue;
			if (Me.IsValid() && Result.Session.OwningUserId.IsValid() && *Result.Session.OwningUserId == *Me) continue; // our own game
			FTOLServerEntry Entry;
			Entry.Host = StripLanSuffix(Result.Session.OwningUserName);
			Entry.Name = ReadString(Settings, KeyName);
			if (Entry.Name.IsEmpty()) Entry.Name = Entry.Host;
			Entry.MaxPlayers = Settings.NumPublicConnections;
			Entry.Players = FMath::Clamp(Settings.NumPublicConnections - Result.Session.NumOpenPublicConnections, 0, Entry.MaxPlayers);
			Entry.PingMs = Result.PingInMs > 0 && Result.PingInMs < 9999 ? Result.PingInMs : -1;
			Entry.bPassword = ReadInt(Settings, KeyLocked) != 0;
			Entry.ResultIndex = i;
			Servers.Add(Entry);
		}
	Servers.Sort([](const FTOLServerEntry& A, const FTOLServerEntry& B)
	{
		if (A.Players != B.Players) return A.Players > B.Players;
		return A.Name < B.Name;
	});
	if (!bOk) SetStatus(INVTEXT("The server search failed. Is Steam running?"), true);
	else if (Servers.Num() == 0) SetStatus(INVTEXT("No public servers found. Friends-only games are in the Friends tab."));
	else SetStatus(FText::Format(INVTEXT("Found {0} {0}|plural(one=server,other=servers)."), Servers.Num()));
	OnServersChanged.Broadcast();
}

bool UTOLSessionSubsystem::JoinServer(int32 ResultIndex, const FString& Password)
{
	if (!Search.IsValid() || !Search->SearchResults.IsValidIndex(ResultIndex) || bJoining) return false;
	JoinResult(Search->SearchResults[ResultIndex], Password);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Friends

bool UTOLSessionSubsystem::RefreshFriends()
{
	if (bReadingFriends) return false;
	const IOnlineSubsystem* Online = Online::GetSubsystem(GetWorld());
	const IOnlineFriendsPtr FriendsApi = Online ? Online->GetFriendsInterface() : nullptr;
	if (!FriendsApi.IsValid()) { SetStatus(INVTEXT("Steam is not running, so friends can't be listed."), true); return false; }
	bReadingFriends = true;
	OnFriendsChanged.Broadcast();
	if (!FriendsApi->ReadFriendsList(0, EFriendsLists::ToString(EFriendsLists::Default),
		FOnReadFriendsListComplete::CreateUObject(this, &UTOLSessionSubsystem::OnReadFriendsComplete)))
	{
		bReadingFriends = false;
		SetStatus(INVTEXT("Could not read the friends list."), true);
		OnFriendsChanged.Broadcast();
		return false;
	}
	return true;
}

void UTOLSessionSubsystem::OnReadFriendsComplete(int32 LocalUserNum, bool bOk, const FString& ListName, const FString& Error)
{
	bReadingFriends = false;
	Friends.Reset();
	const IOnlineSubsystem* Online = Online::GetSubsystem(GetWorld());
	const IOnlineFriendsPtr FriendsApi = Online ? Online->GetFriendsInterface() : nullptr;
	TArray<TSharedRef<FOnlineFriend>> List;
	if (bOk && FriendsApi.IsValid()) FriendsApi->GetFriendsList(LocalUserNum, ListName, List);

	TSet<FString> InGame; // players of our current game
	for (const FTOLPlayerEntry& Player : GetPlayers())
		if (const APlayerState* PS = Player.PlayerState.Get())
			if (PS->GetUniqueId().IsValid()) InGame.Add(PS->GetUniqueId()->ToString());

	for (const TSharedRef<FOnlineFriend>& Friend : List)
	{
		const FOnlineUserPresence& Presence = Friend->GetPresence();
		FTOLFriendEntry Entry;
		Entry.Name = Friend->GetDisplayName();
		Entry.Id = Friend->GetUserId();
		Entry.bOnline = Presence.bIsOnline;
		Entry.bPlayingThisGame = Presence.bIsOnline && Presence.bIsPlayingThisGame;
		Entry.bJoinable = Entry.bPlayingThisGame && Presence.bIsJoinable;
		Entry.bInMyGame = InGame.Contains(Entry.Id->ToString());
		if (Entry.bInMyGame) Entry.Status = TEXT("In your game");
		else if (Entry.bPlayingThisGame) Entry.Status = Entry.bJoinable ? TEXT("Playing Tree of Legends") : TEXT("Playing Tree of Legends (not joinable)");
		else if (!Entry.bOnline) Entry.Status = TEXT("Offline");
		else if (Presence.bIsPlaying) Entry.Status = TEXT("In another game");
		else if (Presence.Status.State == EOnlinePresenceState::Away || Presence.Status.State == EOnlinePresenceState::ExtendedAway) Entry.Status = TEXT("Away");
		else Entry.Status = TEXT("Online");
		Friends.Add(Entry);
	}
	Friends.Sort([](const FTOLFriendEntry& A, const FTOLFriendEntry& B)
	{
		const int32 RankA = A.bPlayingThisGame ? 0 : A.bOnline ? 1 : 2;
		const int32 RankB = B.bPlayingThisGame ? 0 : B.bOnline ? 1 : 2;
		if (RankA != RankB) return RankA < RankB;
		return A.Name < B.Name;
	});
	if (!bOk) SetStatus(FText::Format(INVTEXT("Could not read the friends list: {0}"), FText::FromString(Error)), true);
	OnFriendsChanged.Broadcast();
}

bool UTOLSessionSubsystem::JoinFriend(const FTOLFriendEntry& Friend)
{
	const IOnlineSessionPtr Ses = Sessions();
	if (!Ses.IsValid() || !Friend.Id.IsValid() || bJoining) return false;
	Ses->ClearOnFindFriendSessionCompleteDelegate_Handle(0, FindFriendHandle);
	FindFriendHandle = Ses->AddOnFindFriendSessionCompleteDelegate_Handle(0,
		FOnFindFriendSessionCompleteDelegate::CreateUObject(this, &UTOLSessionSubsystem::OnFindFriendSessionComplete));
	SetStatus(FText::Format(INVTEXT("Looking for {0}'s game..."), FText::FromString(Friend.Name)));
	if (!Ses->FindFriendSession(0, *Friend.Id))
	{
		Ses->ClearOnFindFriendSessionCompleteDelegate_Handle(0, FindFriendHandle);
		SetStatus(INVTEXT("Could not look up your friend's game."), true);
		return false;
	}
	return true;
}

void UTOLSessionSubsystem::OnFindFriendSessionComplete(int32 LocalUserNum, bool bOk, const TArray<FOnlineSessionSearchResult>& Results)
{
	if (const IOnlineSessionPtr Ses = Sessions()) Ses->ClearOnFindFriendSessionCompleteDelegate_Handle(LocalUserNum, FindFriendHandle);
	const FOnlineSessionSearchResult* Found = Results.FindByPredicate([](const FOnlineSessionSearchResult& R) { return R.IsValid(); });
	if (!bOk || !Found)
	{
		SetStatus(INVTEXT("Couldn't find your friend's game. It may be invite only, full, or already closed."), true);
		return;
	}
	JoinResult(*Found, FString());
}

bool UTOLSessionSubsystem::InviteFriend(const FTOLFriendEntry& Friend)
{
	const IOnlineSessionPtr Ses = Sessions();
	if (!Ses.IsValid() || !Friend.Id.IsValid() || !Ses->GetNamedSession(NAME_GameSession))
	{
		SetStatus(INVTEXT("You need to be in an online game to invite friends."), true);
		return false;
	}
	const FUniqueNetIdPtr User = LocalUserId();
	const bool bSent = User.IsValid() ? Ses->SendSessionInviteToFriend(*User, NAME_GameSession, *Friend.Id)
		: Ses->SendSessionInviteToFriend(0, NAME_GameSession, *Friend.Id);
	if (!bSent) { SetStatus(FText::Format(INVTEXT("Could not invite {0}."), FText::FromString(Friend.Name)), true); return false; }
	if (IsHosting()) InvitedIds.Add(Friend.Id->ToString()); // invited players don't need the password
	SetStatus(FText::Format(INVTEXT("Invite sent to {0}."), FText::FromString(Friend.Name)));
	return true;
}

bool UTOLSessionSubsystem::ShowInviteOverlay()
{
	const IOnlineSubsystem* Online = Online::GetSubsystem(GetWorld());
	const IOnlineExternalUIPtr Ui = Online ? Online->GetExternalUIInterface() : nullptr;
	if (!Ui.IsValid() || !Ui->ShowInviteUI(0, NAME_GameSession))
	{
		SetStatus(INVTEXT("The Steam overlay is not available. Use the Invite buttons below."), true);
		return false;
	}
	if (!HostPassword.IsEmpty()) SetStatus(INVTEXT("Friends invited through the Steam overlay still need the password."));
	return true;
}

void UTOLSessionSubsystem::OnInviteAccepted(const bool bOk, const int32 ControllerId, FUniqueNetIdPtr UserId, const FOnlineSessionSearchResult& Result)
{
	if (!bOk || !Result.IsValid()) { SetStatus(INVTEXT("Could not accept the invite."), true); UnseenTitle = FText::GetEmpty(); bUnseenError = true; return; }
	SetStatus(INVTEXT("Joining your friend's game..."));
	// Try without a password first: the host lets in players it invited. A wrong-password reply brings the prompt.
	TSharedPtr<FOnlineSessionSearchResult> Copy = MakeShared<FOnlineSessionSearchResult>(Result);
	DestroySessionThen([this, Copy] { JoinResultNow(*Copy, FString()); });
}

// ---------------------------------------------------------------------------------------------------------------
// Joining

FString UTOLSessionSubsystem::GetPendingServerName() const
{
	if (!PendingResult.IsValid()) return FString();
	const FString Name = ReadString(PendingResult->Session.SessionSettings, KeyName);
	return Name.IsEmpty() ? PendingResult->Session.OwningUserName : Name;
}

void UTOLSessionSubsystem::SubmitPassword(const FString& Password)
{
	if (!PendingResult.IsValid()) return;
	const FOnlineSessionSearchResult Result = *PendingResult;
	PendingResult.Reset();
	JoinResult(Result, Password.IsEmpty() ? FString(TEXT(" ")) : Password); // non-empty: don't prompt again
}

void UTOLSessionSubsystem::CancelPendingJoin()
{
	PendingResult.Reset();
	ClearStatus();
}

void UTOLSessionSubsystem::JoinResult(const FOnlineSessionSearchResult& Result, const FString& Password)
{
	if (bJoining) return;
	if (ReadInt(Result.Session.SessionSettings, KeyLocked) != 0 && Password.IsEmpty())
	{
		PendingResult = MakeShared<FOnlineSessionSearchResult>(Result);
		SetStatus(INVTEXT("This game is password protected."));
		return;
	}
	// Leaving the game we are in (hosted or joined) first: one game session at a time.
	TSharedPtr<FOnlineSessionSearchResult> Copy = MakeShared<FOnlineSessionSearchResult>(Result);
	DestroySessionThen([this, Copy, Password] { JoinResultNow(*Copy, Password); });
}

void UTOLSessionSubsystem::JoinResultNow(const FOnlineSessionSearchResult& Result, const FString& Password)
{
	const IOnlineSessionPtr Ses = Sessions();
	if (!Ses.IsValid()) { SetStatus(INVTEXT("Steam is not running."), true); return; }
	bJoining = true;
	JoinStartTime = FPlatformTime::Seconds();
	PendingPassword = Password;
	LastJoinResult = MakeShared<FOnlineSessionSearchResult>(Result);
	const FString Name = ReadString(Result.Session.SessionSettings, KeyName);
	SetStatus(FText::Format(INVTEXT("Joining {0}..."), FText::FromString(Name.IsEmpty() ? Result.Session.OwningUserName : Name)));
	JoinHandle = Ses->AddOnJoinSessionCompleteDelegate_Handle(
		FOnJoinSessionCompleteDelegate::CreateUObject(this, &UTOLSessionSubsystem::OnJoinSessionComplete));
	const FUniqueNetIdPtr User = LocalUserId();
	const bool bStarted = User.IsValid() ? Ses->JoinSession(*User, NAME_GameSession, Result) : Ses->JoinSession(0, NAME_GameSession, Result);
	if (!bStarted)
	{
		Ses->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
		bJoining = false;
		SetStatus(INVTEXT("Could not join the game."), true);
	}
}

void UTOLSessionSubsystem::OnJoinSessionComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result)
{
	const IOnlineSessionPtr Ses = Sessions();
	if (Ses.IsValid()) Ses->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
	FString Url;
	if ((Result == EOnJoinSessionCompleteResult::Success || Result == EOnJoinSessionCompleteResult::AlreadyInSession)
		&& Ses.IsValid() && Ses->GetResolvedConnectString(SessionName, Url))
	{
		if (!PendingPassword.TrimStartAndEnd().IsEmpty()) Url += FString(TEXT("?")) + PasswordOption + EncodePassword(PendingPassword);
		APlayerController* Controller = GetGameInstance()->GetFirstLocalPlayerController(GetWorld());
		if (Controller)
		{
			SetStatus(INVTEXT("Connecting..."));
			Controller->ClientTravel(Url, TRAVEL_Absolute);
			return;
		}
	}
	bJoining = false;
	switch (Result)
	{
	case EOnJoinSessionCompleteResult::SessionIsFull: SetStatus(INVTEXT("That game is full."), true); break;
	case EOnJoinSessionCompleteResult::SessionDoesNotExist: SetStatus(INVTEXT("That game no longer exists. Refresh the list."), true); break;
	case EOnJoinSessionCompleteResult::CouldNotRetrieveAddress: SetStatus(INVTEXT("Could not reach the host."), true); break;
	default: SetStatus(INVTEXT("Could not join the game."), true); break;
	}
	DestroySessionThen(nullptr);
}

// ---------------------------------------------------------------------------------------------------------------
// Current game

bool UTOLSessionSubsystem::IsInOnlineGame() const
{
	const UWorld* World = GetWorld();
	return World && (World->GetNetMode() == NM_ListenServer || World->GetNetMode() == NM_Client);
}

bool UTOLSessionSubsystem::IsHosting() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() == NM_ListenServer;
}

TArray<FTOLPlayerEntry> UTOLSessionSubsystem::GetPlayers() const
{
	TArray<FTOLPlayerEntry> Out;
	UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState) return Out;
	const APlayerController* LocalController = GetGameInstance()->GetFirstLocalPlayerController(World);
	FUniqueNetIdPtr HostId;
	if (const IOnlineSessionPtr Ses = Sessions())
		if (const FNamedOnlineSession* Session = Ses->GetNamedSession(NAME_GameSession)) HostId = Session->OwningUserId;
	for (APlayerState* PS : GameState->PlayerArray)
	{
		if (!PS || PS->IsInactive()) continue;
		FTOLPlayerEntry Entry;
		Entry.Name = PS->GetPlayerName();
		Entry.PlayerState = PS;
		Entry.bLocal = LocalController && LocalController->PlayerState == PS;
		if (HostId.IsValid() && PS->GetUniqueId().IsValid()) Entry.bHost = *PS->GetUniqueId() == *HostId;
		else Entry.bHost = World->GetNetMode() != NM_Client && Entry.bLocal;
		Entry.PingMs = Entry.bHost && World->GetNetMode() != NM_Client ? 0 : FMath::RoundToInt(PS->GetPingInMilliseconds());
		Out.Add(Entry);
	}
	Out.Sort([](const FTOLPlayerEntry& A, const FTOLPlayerEntry& B) { return A.bHost != B.bHost ? A.bHost : A.Name < B.Name; });
	return Out;
}

bool UTOLSessionSubsystem::KickPlayer(const FTOLPlayerEntry& Player)
{
	APlayerState* PS = Player.PlayerState.Get();
	UWorld* World = GetWorld();
	AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
	APlayerController* Controller = PS ? Cast<APlayerController>(PS->GetOwningController()) : nullptr;
	if (!IsHosting() || !GameMode || !GameMode->GameSession || !Controller || Controller->IsLocalController()) return false;
	if (PS->GetUniqueId().IsValid()) InvitedIds.Remove(PS->GetUniqueId()->ToString());
	if (UTOLChatSubsystem* Chat = UTOLChatSubsystem::Get(this)) Chat->NotifyKicked(PS);
	// Tell the client why before its controller goes away (like the engine's "Host closed the connection").
	if (UNetConnection* Connection = Cast<UNetConnection>(Controller->Player))
	{
		FString Reason = KickedError;
		FNetControlMessage<NMT_Failure>::Send(Connection, Reason);
		Connection->FlushNet(true);
	}
	const bool bKicked = GameMode->GameSession->KickPlayer(Controller, INVTEXT("Removed by the host."));
	SetStatus(bKicked ? FText::Format(INVTEXT("{0} was removed from the game."), FText::FromString(Player.Name))
		: FText::Format(INVTEXT("Could not remove {0}."), FText::FromString(Player.Name)), !bKicked);
	return bKicked;
}

FText UTOLSessionSubsystem::GetCurrentGameSummary() const
{
	if (!IsInOnlineGame()) return FText::GetEmpty();
	const int32 Count = GetPlayers().Num();
	FFormatNamedArguments Args;
	Args.Add(TEXT("Count"), Count);
	if (IsHosting())
	{
		Args.Add(TEXT("Name"), FText::FromString(ActiveHost.ServerName.IsEmpty() ? DefaultServerName() : ActiveHost.ServerName));
		Args.Add(TEXT("Max"), ActiveHost.MaxPlayers);
		Args.Add(TEXT("Vis"), VisibilityText(ActiveHost.Visibility));
		Args.Add(TEXT("Lock"), HostPassword.IsEmpty() ? INVTEXT("no password") : INVTEXT("password protected"));
		return FText::Format(INVTEXT("{Name}   ·   {Count} / {Max} players   ·   {Vis}, {Lock}"), Args);
	}
	FString Name;
	int32 Max = 0;
	if (const IOnlineSessionPtr Ses = Sessions())
		if (const FNamedOnlineSession* Session = Ses->GetNamedSession(NAME_GameSession))
		{
			Name = ReadString(Session->SessionSettings, KeyName);
			if (Name.IsEmpty()) Name = Session->OwningUserName;
			Max = Session->SessionSettings.NumPublicConnections;
		}
	Args.Add(TEXT("Name"), FText::FromString(Name.IsEmpty() ? TEXT("Online game") : Name));
	Args.Add(TEXT("Max"), Max > 0 ? FText::AsNumber(Max) : INVTEXT("?"));
	return FText::Format(INVTEXT("{Name}   ·   {Count} / {Max} players"), Args);
}

// ---------------------------------------------------------------------------------------------------------------
// Engine hooks

void UTOLSessionSubsystem::OnPreLogin(AGameModeBase* GameMode, const FUniqueNetIdRepl& NewPlayer, FString& ErrorMessage)
{
	UWorld* World = GameMode ? GameMode->GetWorld() : nullptr;
	FString Required = HostPassword;
#if !UE_BUILD_SHIPPING
	if (Required.IsEmpty()) Required = CVarDevPassword.GetValueOnGameThread();
#endif
	if (!ErrorMessage.IsEmpty() || !World || World->GetGameInstance() != GetGameInstance() || Required.IsEmpty()) return;
	if (NewPlayer.IsValid() && InvitedIds.Contains(NewPlayer->ToString())) return;

	// The connection that is logging in carries the client's travel URL (with our password option).
	UNetConnection* Connection = nullptr;
	if (const UNetDriver* Driver = World->GetNetDriver())
	{
		for (UNetConnection* Candidate : Driver->ClientConnections)
			if (Candidate && !Candidate->PlayerController && NewPlayer.IsValid() && Candidate->PlayerId == NewPlayer) Connection = Candidate;
		if (!Connection) // no unique ids (e.g. LAN): the newest connection without a player yet
			for (UNetConnection* Candidate : Driver->ClientConnections)
				if (Candidate && !Candidate->PlayerController) Connection = Candidate;
	}
	FString Given;
	if (Connection)
	{
		const FURL Url(nullptr, *Connection->RequestURL, TRAVEL_Absolute);
		Given = DecodePassword(Url.GetOption(PasswordOption, TEXT("")));
	}
	if (Given != Required)
	{
		ErrorMessage = WrongPasswordError;
		UE_LOG(LogTOLSession, Log, TEXT("Rejected %s: wrong password."), NewPlayer.IsValid() ? *NewPlayer->ToDebugString() : TEXT("player"));
	}
}

void UTOLSessionSubsystem::OnPostLoadMap(UWorld* World)
{
	if (!World || World->GetGameInstance() != GetGameInstance()) return;
	switch (World->GetNetMode())
	{
	case NM_Standalone:
		// Main menu (or a solo map): close whatever game session we had, so we don't stay listed or in a lobby.
		bHosting = false;
		HostPassword.Empty();
		InvitedIds.Reset();
		bJoining = false;
		PendingPassword.Empty();
		DestroySessionThen(nullptr);
		break;
	case NM_ListenServer:
		ApplyGameInputWhenReady(World);
		if (bHosting)
			if (AGameModeBase* GameMode = World->GetAuthGameMode())
				if (GameMode->GameSession) GameMode->GameSession->MaxPlayers = FMath::Max(1, ActiveHost.MaxPlayers);
		break;
	case NM_Client:
		ApplyGameInputWhenReady(World);
		bHosting = false;
		HostPassword.Empty();
		if (bJoining) ClearStatus();
		bJoining = false;
		PendingPassword.Empty();
		break;
	default:
		break;
	}
}

void UTOLSessionSubsystem::OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error)
{
	if (World && World->GetGameInstance() != GetGameInstance()) return;
	if (bHosting && !bJoining)
	{
		// Our own game did not open (e.g. its map is missing from the packaged build): nobody lost a connection.
		UE_LOG(LogTOLSession, Error, TEXT("Could not open the game map %s (%s): %s"),
			*(PendingMap.IsEmpty() ? GameMap : PendingMap), ETravelFailure::ToString(Type), *Error);
		bHosting = false;
		HideLostBanner();
		UnseenTitle = INVTEXT("Could not start the game");
		SetStatus(INVTEXT("The game map could not be opened. It may be missing from this version of the game."), true);
		bUnseenError = true;
		DestroySessionThen(nullptr);
		return;
	}
	HandleConnectionError(Error, true);
}

void UTOLSessionSubsystem::OnNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Error)
{
	// A failed connection attempt (e.g. wrong password) is broadcast without a world, only with the pending driver.
	const UGameInstance* Owner = World ? World->GetGameInstance() : nullptr;
	if (!World && Driver && GEngine)
		if (const FWorldContext* Context = GEngine->GetWorldContextFromPendingNetGameNetDriver(Driver)) Owner = Context->OwningGameInstance;
	if (!Owner || Owner != GetGameInstance()) return;
	const bool bClientSide = !World || World->GetNetMode() == NM_Client;
	if (!bClientSide && !bJoining) return; // the host's per-client errors are not ours to show
	// The host's message (left / kicked) arrives first; the closed socket then also reports "connection lost".
	if (Driver && ReportedDriver.Get() == Driver) return;
	ReportedDriver = Driver;
	HandleConnectionError(Error, Type != ENetworkFailure::FailureReceived);
}

void UTOLSessionSubsystem::HandleConnectionError(const FString& Error, bool bLostConnection)
{
	const bool bWasJoining = bJoining;
	bJoining = false;
	HideLostBanner();
	UnseenTitle = FText::GetEmpty();
	if (Error.Contains(WrongPasswordError))
	{
		SetStatus(PendingPassword.TrimStartAndEnd().IsEmpty() ? INVTEXT("This game needs a password.") : INVTEXT("Wrong password."), true);
		if (LastJoinResult.IsValid()) PendingResult = LastJoinResult; // ask again in the menu
	}
	else if (Error.Contains(KickedError))
	{
		UnseenTitle = INVTEXT("Removed from the game");
		SetStatus(INVTEXT("The host removed you from the game."), true);
	}
	else if (Error.Contains(TEXT("full"), ESearchCase::IgnoreCase))
		SetStatus(INVTEXT("That game is full."), true);
	else if (bWasJoining)
		SetStatus(INVTEXT("Could not connect to the game."), true);
	else if (bLostConnection)
	{
		// No goodbye from the host: it crashed, was killed or lost its internet (or ours dropped).
		UnseenTitle = INVTEXT("Connection lost");
		SetStatus(INVTEXT("Lost connection to the host. Their game may have closed unexpectedly, or the internet connection dropped."), true);
	}
	else
	{
		// The host's engine says goodbye when it leaves to the menu or quits the game.
		UnseenTitle = INVTEXT("The host has left the game");
		SetStatus(INVTEXT("The game was closed by the host."), true);
	}
	UE_LOG(LogTOLSession, Log, TEXT("Connection error (%s): %s"), bLostConnection ? TEXT("lost") : TEXT("message"), *Error);
	bUnseenError = true;
	PendingPassword.Empty();
	DestroySessionThen(nullptr);
}

// ---------------------------------------------------------------------------------------------------------------
// Client: the host stops answering

bool UTOLSessionSubsystem::TickConnection(float DeltaTime)
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const UNetDriver* Driver = World && World->GetNetMode() == NM_Client ? World->GetNetDriver() : nullptr;
	const UNetConnection* Server = Driver ? Driver->ServerConnection.Get() : nullptr;
	const double Silence = Server && Server->GetConnectionState() == USOCK_Open ? FPlatformTime::Seconds() - Server->LastReceiveRealtime : 0.0;
	if (Silence >= LostBannerDelay)
	{
		// The engine gives up after ConnectionTimeout; then HandleConnectionError takes us back to the menu.
		// PIE (and -NoTimeouts) never time out: no countdown then (-1).
		bool bNoTimeouts = false;
#if !UE_BUILD_SHIPPING
		bNoTimeouts = Driver->bNoTimeouts;
#endif
		LostRemaining = bNoTimeouts ? -1.f : FMath::Max(0.f, Driver->ConnectionTimeout - static_cast<float>(Silence));
		ShowLostBanner(World);
	}
	else HideLostBanner();
	return true;
}

void UTOLSessionSubsystem::ShowLostBanner(UWorld* World)
{
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport) return;
	if (LostBanner.IsValid() && LostBannerViewport.Get() == Viewport) return;
	HideLostBanner();

	static const FSlateRoundedBoxBrush Panel(FLinearColor(0.035f, 0.03f, 0.025f, 0.9f), 10.f, FLinearColor(1.f, 0.55f, 0.2f, 0.75f), 1.5f);
	const FFontOutlineSettings Outline(1, FLinearColor(0.f, 0.f, 0.f, 0.6f));
	TWeakObjectPtr<UTOLSessionSubsystem> WeakThis(this);
	LostBanner = SNew(SBox)
		.HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(16.f, 96.f, 16.f, 0.f))
		.Visibility(EVisibility::HitTestInvisible)
		[
			SNew(SBorder).BorderImage(&Panel).Padding(FMargin(26.f, 14.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(STextBlock).Text(INVTEXT("Connection to the host lost"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18, Outline)).ColorAndOpacity(FLinearColor(1.f, 0.62f, 0.25f))
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 6.f, 0.f, 0.f)
				[
					SNew(STextBlock)
						.Text_Lambda([WeakThis]
						{
							const float Remaining = WeakThis.IsValid() ? WeakThis->LostRemaining : 0.f;
							if (Remaining < 0.f) return INVTEXT("Waiting for the host...");
							const int32 Seconds = FMath::CeilToInt(Remaining);
							return FText::Format(INVTEXT("Waiting for the host... back to the main menu in {0} s."), Seconds);
						})
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 14, Outline)).ColorAndOpacity(FLinearColor(0.95f, 0.92f, 0.86f))
				]
			]
		];
	Viewport->AddViewportWidgetContent(LostBanner.ToSharedRef(), 1000);
	LostBannerViewport = Viewport;
	UE_LOG(LogTOLSession, Log, TEXT("No packets from the host for %.0f s: waiting (timeout in %.0f s)."), LostBannerDelay, LostRemaining);
}

void UTOLSessionSubsystem::HideLostBanner()
{
	if (!LostBanner.IsValid()) return;
	// A map change already cleared the viewport; removing again is harmless.
	if (UGameViewportClient* Viewport = LostBannerViewport.Get()) Viewport->RemoveViewportWidgetContent(LostBanner.ToSharedRef());
	LostBanner.Reset();
	LostBannerViewport.Reset();
}
