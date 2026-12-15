#include "TOLChat.h"

#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformTime.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "TOLNetLibrary.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Text/TextLayout.h"
#include "Rendering/SlateRenderer.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr int32 MaxShownLines = 50;
	// Chat box layout (Slate units). Message text wraps at an explicit width computed from these, not AutoWrapText:
	// auto-wrap inside the scroll box measured a wider width than it got, so the end of long lines was clipped.
	constexpr float ChatWidth = 520.f;
	constexpr float PanelPadding = 10.f;
	constexpr float ScrollBarReserve = 16.f;
	constexpr float MinTextWidth = 120.f;
	const FLinearColor SystemColor(1.f, .82f, .35f);
	const FLinearColor TextColor(.97f, .97f, .97f);
	const FLinearColor ShadowColor(0.f, 0.f, 0.f, .85f);
	const FLinearColor AccentColor(1.f, .82f, .35f, .65f);

	/** Default Roboto with a thin dark outline, so the lines stay readable on bright sky and foliage. */
	FSlateFontInfo ChatFont(const FName Typeface, const float Size)
	{
		return FCoreStyle::GetDefaultFontStyle(Typeface, Size, FFontOutlineSettings(1, FLinearColor(0.f, 0.f, 0.f, .6f)));
	}

	FLinearColor NameColor(const FString& Name)
	{
		static const FLinearColor Palette[] = {
			FLinearColor(.45f, .8f, 1.f), FLinearColor(.55f, 1.f, .55f), FLinearColor(1.f, .6f, .45f),
			FLinearColor(.85f, .6f, 1.f), FLinearColor(1.f, .9f, .45f), FLinearColor(.5f, 1.f, .9f) };
		return Palette[GetTypeHash(Name) % UE_ARRAY_COUNT(Palette)];
	}
}

/** Chat overlay: message list (bottom left) and, while open, the input line. */
class STOLChatBox : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STOLChatBox) {}
	SLATE_END_ARGS()

	TFunction<void(const FString&)> OnSubmit;
	TFunction<void()> OnCancel;
	float VisibleSeconds = 8.f;
	float FadeSeconds = 2.f;
	/** The game viewport this box lives in; keyboard focus that lands there while the chat is open comes back. */
	TWeakPtr<SWidget> GameViewportWidget;

	void Construct(const FArguments&)
	{
		// Open: the whole screen belongs to the chat, so a mouse click lands here (and refocuses the input) instead of
		// on the game viewport, which ignores every key in UI-only mode. Closed: clicks go through to the game.
		SetVisibility(TAttribute<EVisibility>::CreateLambda([this]
			{ return bOpen ? EVisibility::Visible : EVisibility::SelfHitTestInvisible; }));
		PanelBrush = FSlateRoundedBoxBrush(FLinearColor(0.f, 0.f, 0.f, .5f), 8.f, FLinearColor(1.f, 1.f, 1.f, .08f), 1.f);
		const FSlateBrush InputBrush = FSlateRoundedBoxBrush(FLinearColor(0.f, 0.f, 0.f, .62f), 6.f, FLinearColor(1.f, 1.f, 1.f, .12f), 1.f);
		const FSlateBrush InputFocusBrush = FSlateRoundedBoxBrush(FLinearColor(0.f, 0.f, 0.f, .62f), 6.f, AccentColor, 1.f);
		InputStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		InputStyle
			.SetBackgroundImageNormal(InputBrush)
			.SetBackgroundImageHovered(InputBrush)
			.SetBackgroundImageFocused(InputFocusBrush)
			.SetBackgroundImageReadOnly(InputBrush)
			.SetPadding(FMargin(10.f, 6.f))
			.SetFont(ChatFont("Medium", 14))
			.SetForegroundColor(FSlateColor(TextColor))
			.SetFocusedForegroundColor(FSlateColor(FLinearColor::White))
			.SetBackgroundColor(FSlateColor(FLinearColor::White));
		// No scroll shadows: the default style draws a dark gradient bar at the top (content above) and bottom
		// (scrolled up) edge. It ignores the line fade, so a long chat left a black bar on screen after closing.
		ScrollStyle = FCoreStyle::Get().GetWidgetStyle<FScrollBoxStyle>("ScrollBox");
		ScrollStyle
			.SetTopShadowBrush(FSlateNoResource())
			.SetBottomShadowBrush(FSlateNoResource())
			.SetLeftShadowBrush(FSlateNoResource())
			.SetRightShadowBrush(FSlateNoResource());
		ChildSlot
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(24.f, 0.f, 0.f, 150.f))
		[
			SNew(SBox)
			.WidthOverride(ChatWidth)
			.Visibility_Lambda([this] { return bOpen ? EVisibility::Visible : EVisibility::HitTestInvisible; })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBorder)
					.BorderImage_Lambda([this] { return bOpen ? &PanelBrush : FCoreStyle::Get().GetBrush("NoBorder"); })
					.Padding(FMargin(PanelPadding, 8.f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 4.f)
						[
							SNew(STextBlock)
							.Visibility_Lambda([this] { return bOpen ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
							.Font(ChatFont("Bold", 11))
							.Text(INVTEXT("CHAT"))
							.ColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, .55f))
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SBox)
							.MaxDesiredHeight(280.f)
							[
								SAssignNew(Scroll, SScrollBox)
								.Style(&ScrollStyle)
								.ScrollBarVisibility(EVisibility::Collapsed)
								+ SScrollBox::Slot()
								[
									SAssignNew(LinesBox, SVerticalBox)
								]
							]
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
				[
					// Multi-line so a long message wraps while typing instead of scrolling out of sight.
					// Enter still sends (HandleInputKeyDown), it never inserts a new line.
					SAssignNew(Input, SMultiLineEditableTextBox)
					.Visibility_Lambda([this] { return bOpen ? EVisibility::Visible : EVisibility::Collapsed; })
					.Style(&InputStyle)
					.WrapTextAt(ChatWidth - 2.f * InputStyle.Padding.Left - 4.f)
					.WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
					.ModiferKeyForNewLine(EModifierKey::Shift)
					.HintText(INVTEXT("Type a message - Enter to send, Esc to close"))
					.OnKeyDownHandler(this, &STOLChatBox::HandleInputKeyDown)
					.OnTextChanged(this, &STOLChatBox::HandleTextChanged)
				]
			]
		];
	}

	TSharedPtr<SMultiLineEditableTextBox> GetInput() const { return Input; }

	void SetOpen(bool bInOpen)
	{
		bOpen = bInOpen;
		PendingKey = FKey();
		if (!bOpen) Input->SetText(FText::GetEmpty());
		Scroll->SetScrollBarVisibility(bOpen ? EVisibility::Visible : EVisibility::Collapsed);
		Scroll->ScrollToEnd();
		ScrollToEndFrames = 3;
		FocusFrames = bOpen ? 10 : 0;
	}

	void AddLine(const FTOLChatLine& Line, double Time)
	{
		// Medium = slightly bolder than Regular; names in Bold.
		const FSlateFontInfo Font = ChatFont("Medium", 14);
		const FSlateFontInfo NameFont = ChatFont("Bold", 14);
		const FString NameText = Line.Sender + TEXT(": ");
		float NameWidth = 0.f;
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		if (!Line.bSystem)
		{
			if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
				NameWidth = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(NameText, NameFont).X;
			Row->AddSlot().AutoWidth().VAlign(VAlign_Top)
			[
				SNew(STextBlock).Font(NameFont).Text(FText::FromString(NameText))
				.ColorAndOpacity(NameColor(Line.Sender)).ShadowOffset(FVector2D(1.f, 1.f))
				.ShadowColorAndOpacity(ShadowColor)
			];
		}
		// Room left for the message in the panel (scroll bar space kept free so opening the chat does not re-wrap).
		const float TextWidth = FMath::Max(MinTextWidth, ChatWidth - 2.f * PanelPadding - ScrollBarReserve - NameWidth);
		Row->AddSlot().FillWidth(1.f)
		[
			// Per-character wrapping as a fallback, so a long word without spaces is broken instead of cut off.
			SNew(STextBlock).Font(Font).WrapTextAt(TextWidth)
			.WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
			.Text(FText::FromString(Line.bSystem ? TEXT("• ") + Line.Text : Line.Text))
			.ColorAndOpacity(Line.bSystem ? SystemColor : TextColor).ShadowOffset(FVector2D(1.f, 1.f))
			.ShadowColorAndOpacity(ShadowColor)
		];
		LinesBox->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
			.Padding(0.f)
			.ColorAndOpacity_Lambda([this, Time] { return FLinearColor(1.f, 1.f, 1.f, Alpha(Time)); })
			[
				Row
			]
		];
		while (LinesBox->NumSlots() > MaxShownLines) LinesBox->RemoveSlot(LinesBox->GetSlot(0).GetWidget());
		Scroll->ScrollToEnd();
		ScrollToEndFrames = 3;
	}

	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override
	{
		SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
		// The input line is collapsed until the chat opens, so focusing it in the same frame (OpenChat) can miss:
		// the game is already in UI-only mode and every key (Enter, Esc, movement) would go nowhere.
		// Keep giving it keyboard focus for the first frames after opening, until it has it.
		// Later, while open: if focus went back to the game viewport (a mouse click) or to nothing, take it back too.
		// Focus in other windows (editor panels in PIE) is left alone.
		if (bOpen && !Input->HasKeyboardFocus())
		{
			FSlateApplication& Slate = FSlateApplication::Get();
			const TSharedPtr<SWidget> Focused = Slate.GetKeyboardFocusedWidget();
			const TSharedPtr<SWidget> Game = GameViewportWidget.Pin();
			const bool bFocusInGame = Game.IsValid() && (Game->HasKeyboardFocus() || Game->HasFocusedDescendants());
			if (FocusFrames > 0 || !Focused.IsValid() || bFocusInGame)
				Slate.SetKeyboardFocus(Input, EFocusCause::SetDirectly);
		}
		if (FocusFrames > 0) --FocusFrames;
		// A new line's final height is known only after layout, so keep the newest line in view for a few frames.
		// While closed (no scroll bar, player can't scroll) always stay at the bottom.
		if (!bOpen || ScrollToEndFrames > 0)
		{
			Scroll->ScrollToEnd();
			if (ScrollToEndFrames > 0) --ScrollToEndFrames;
		}
	}

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!bOpen) return FReply::Unhandled();
		return FReply::Handled().SetUserFocus(Input.ToSharedRef(), EFocusCause::Mouse);
	}

	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		return bOpen ? FReply::Handled() : FReply::Unhandled();
	}

	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		return OnMouseButtonDown(Geometry, Event);
	}

	virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override
	{
		// Acting on release: when the game gets its input back the key is no longer down, so Enter/Esc
		// cannot reach gameplay or the pause menu.
		if (!PendingKey.IsValid() || Event.GetKey() != PendingKey) return SCompoundWidget::OnKeyUp(Geometry, Event);
		const FKey Key = PendingKey;
		PendingKey = FKey();
		if (Key == EKeys::Enter)
		{
			const FString Text = Input->GetText().ToString();
			Input->SetText(FText::GetEmpty());
			if (OnSubmit) OnSubmit(Text);
		}
		else if (OnCancel) OnCancel();
		return FReply::Handled();
	}

private:
	float Alpha(double Time) const
	{
		if (bOpen) return 1.f;
		const double Age = FPlatformTime::Seconds() - Time;
		if (Age <= VisibleSeconds) return 1.f;
		return FMath::Clamp(1.f - float(Age - VisibleSeconds) / FMath::Max(FadeSeconds, .01f), 0.f, 1.f);
	}

	FReply HandleInputKeyDown(const FGeometry&, const FKeyEvent& Event)
	{
		const FKey Key = Event.GetKey();
		if (Key != EKeys::Enter && Key != EKeys::Escape) return FReply::Unhandled();
		if (!Event.IsRepeat()) PendingKey = Key;
		return FReply::Handled(); // the text box must not commit or clear on its own
	}

	void HandleTextChanged(const FText& Text)
	{
		// One-line messages: new lines (Shift+Enter, paste) become spaces; length limited as before.
		const FString String = Text.ToString();
		FString Clean = String.Replace(TEXT("\r\n"), TEXT(" ")).Replace(TEXT("\r"), TEXT(" ")).Replace(TEXT("\n"), TEXT(" "));
		if (Clean.Len() > UTOLChatSubsystem::MaxMessageLength) Clean.LeftInline(UTOLChatSubsystem::MaxMessageLength);
		if (Clean != String) Input->SetText(FText::FromString(Clean));
	}

	TSharedPtr<SScrollBox> Scroll;
	TSharedPtr<SVerticalBox> LinesBox;
	TSharedPtr<SMultiLineEditableTextBox> Input;
	int32 ScrollToEndFrames = 0;
	int32 FocusFrames = 0;
	FSlateBrush PanelBrush;
	FEditableTextBoxStyle InputStyle;
	FScrollBoxStyle ScrollStyle;
	FKey PendingKey;
	bool bOpen = false;
};

// ---------------------------------------------------------------------------------------------------------------
// Subsystem (server)

UTOLChatSubsystem* UTOLChatSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UTOLChatSubsystem>() : nullptr;
}

bool UTOLChatSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UTOLChatSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoginHandle = FGameModeEvents::GameModePostLoginEvent.AddUObject(this, &UTOLChatSubsystem::OnPostLogin);
	LogoutHandle = FGameModeEvents::GameModeLogoutEvent.AddUObject(this, &UTOLChatSubsystem::OnLogout);
}

void UTOLChatSubsystem::Deinitialize()
{
	FGameModeEvents::GameModePostLoginEvent.Remove(PostLoginHandle);
	FGameModeEvents::GameModeLogoutEvent.Remove(LogoutHandle);
	History.Reset();
	Kicked.Reset();
	Super::Deinitialize();
}

void UTOLChatSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!IsChatWorld()) return;
	for (FConstPlayerControllerIterator It = InWorld.GetPlayerControllerIterator(); It; ++It) AddChatComponent(It->Get());
}

bool UTOLChatSubsystem::IsChatWorld() const
{
	const UWorld* World = GetWorld();
	const ENetMode Mode = World ? World->GetNetMode() : NM_Standalone;
	return Mode == NM_ListenServer || Mode == NM_DedicatedServer;
}

FString UTOLChatSubsystem::DisplayName(const APlayerState* PlayerState)
{
	const FString Name = PlayerState ? UTOLNetLibrary::CleanPlayerName(PlayerState->GetPlayerName()) : FString();
	return Name.IsEmpty() ? TEXT("Player") : Name;
}

void UTOLChatSubsystem::OnPostLogin(AGameModeBase* GameMode, APlayerController* Controller)
{
	// The event is global (PIE runs several worlds in one process): only this world's logins.
	if (!GameMode || !Controller || GameMode->GetWorld() != GetWorld() || !IsChatWorld()) return;
	AddChatComponent(Controller);
	if (!Controller->IsLocalController())
		BroadcastSystem(FString::Printf(TEXT("%s joined the game."), *DisplayName(Controller->PlayerState)));
}

void UTOLChatSubsystem::OnLogout(AGameModeBase* GameMode, AController* Exiting)
{
	UWorld* World = GetWorld();
	if (!GameMode || !Exiting || GameMode->GetWorld() != World || World->bIsTearingDown || !IsChatWorld()) return;
	const APlayerController* Controller = Cast<APlayerController>(Exiting);
	if (!Controller || Controller->IsLocalController()) return;
	APlayerState* PlayerState = Controller->PlayerState;
	const bool bKicked = Kicked.Remove(PlayerState) > 0;
	const FString Name = DisplayName(PlayerState);
	BroadcastSystem(bKicked ? FString::Printf(TEXT("%s was removed by the host."), *Name) : FString::Printf(TEXT("%s left the game."), *Name));
}

void UTOLChatSubsystem::NotifyKicked(APlayerState* PlayerState)
{
	if (PlayerState) Kicked.Add(PlayerState);
}

void UTOLChatSubsystem::AddChatComponent(APlayerController* Controller)
{
	if (!Controller || Controller->FindComponentByClass<UTOLChatComponent>()) return;
	UTOLChatComponent* Chat = NewObject<UTOLChatComponent>(Controller, TEXT("TOLChat"));
	Chat->SetIsReplicated(true);
	Controller->AddInstanceComponent(Chat);
	Chat->RegisterComponent();
}

void UTOLChatSubsystem::Broadcast(const FTOLChatLine& Line)
{
	History.Add(Line);
	if (History.Num() > HistoryLength) History.RemoveAt(0, History.Num() - HistoryLength);
	UWorld* World = GetWorld();
	if (!World) return;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		UTOLChatComponent* Chat = It->Get() ? It->Get()->FindComponentByClass<UTOLChatComponent>() : nullptr;
		// Players whose copy is not there yet get the line with the history once it is.
		if (Chat && Chat->IsReadyForLines()) Chat->Deliver(Line);
	}
	UE_LOG(LogTemp, Log, TEXT("Chat: %s%s"), Line.bSystem ? TEXT("* ") : *(Line.Sender + TEXT(": ")), *Line.Text);
}

void UTOLChatSubsystem::BroadcastSystem(const FString& Text)
{
	FTOLChatLine Line;
	Line.Text = Text;
	Line.bSystem = true;
	Broadcast(Line);
}

// ---------------------------------------------------------------------------------------------------------------
// Component

UTOLChatComponent::UTOLChatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = .1f;
	SetIsReplicatedByDefault(true);
	OpenKey = EKeys::T;
}

APlayerController* UTOLChatComponent::GetController() const
{
	return Cast<APlayerController>(GetOwner());
}

bool UTOLChatComponent::IsLocalOwner() const
{
	const APlayerController* Controller = GetController();
	return Controller && Controller->IsLocalController();
}

void UTOLChatComponent::BeginPlay()
{
	Super::BeginPlay();
	// The client copy announces itself; lines sent before it existed there would be lost.
	if (GetOwnerRole() != ROLE_Authority) ServerReady();
	else if (IsLocalOwner()) bReady = true;
}

void UTOLChatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	TeardownLocalUI();
	Super::EndPlay(Reason);
}

void UTOLChatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	// The local player and viewport may arrive after BeginPlay on a joining client.
	if (!Box && IsLocalOwner()) SetupLocalUI();
}

void UTOLChatComponent::SetupLocalUI()
{
	APlayerController* Controller = GetController();
	ULocalPlayer* LocalPlayer = Controller ? Controller->GetLocalPlayer() : nullptr;
	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!LocalPlayer || !Viewport) return;

	Box = SNew(STOLChatBox);
	Box->VisibleSeconds = VisibleSeconds;
	Box->FadeSeconds = FadeSeconds;
	Box->GameViewportWidget = Viewport->GetGameViewportWidget();
	TWeakObjectPtr<UTOLChatComponent> WeakThis(this);
	Box->OnSubmit = [WeakThis](const FString& Text) { if (WeakThis.IsValid()) WeakThis->HandleBoxSubmit(Text); };
	Box->OnCancel = [WeakThis] { if (WeakThis.IsValid()) WeakThis->CloseChat(); };
	Viewport->AddViewportWidgetForPlayer(LocalPlayer, Box.ToSharedRef(), 40);
	for (const FShownLine& Shown : Lines) Box->AddLine(Shown.Line, Shown.Time);

	ChatInput = NewObject<UInputComponent>(Controller, TEXT("TOLChatInput"));
	ChatInput->BindKey(OpenKey, IE_Pressed, this, &UTOLChatComponent::HandleOpenPressed);
	ChatInput->BindKey(OpenKey, IE_Released, this, &UTOLChatComponent::HandleOpenReleased);
	Controller->PushInputComponent(ChatInput);
}

void UTOLChatComponent::TeardownLocalUI()
{
	APlayerController* Controller = GetController();
	if (bOpen) CloseChat();
	if (Controller && ChatInput) Controller->PopInputComponent(ChatInput);
	ChatInput = nullptr;
	if (Box)
	{
		UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
		ULocalPlayer* LocalPlayer = Controller ? Controller->GetLocalPlayer() : nullptr;
		if (Viewport && LocalPlayer) Viewport->RemoveViewportWidgetForPlayer(LocalPlayer, Box.ToSharedRef());
		Box.Reset();
	}
}

void UTOLChatComponent::HandleOpenPressed()
{
	bOpenArmed = !bOpen;
}

void UTOLChatComponent::HandleOpenReleased()
{
	const bool bArmed = bOpenArmed;
	bOpenArmed = false;
	if (bArmed) OpenChat();
}

void UTOLChatComponent::OpenChat()
{
	APlayerController* Controller = GetController();
	if (bOpen || !Box || !Controller || !IsLocalOwner()) return;
	// Another menu (pause, shop, settings) owns the screen: it shows the cursor.
	if (Controller->bShowMouseCursor) return;
	bOpen = true;
	Box->SetOpen(true);
	Controller->FlushPressedKeys(); // no running on while typing
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Box->GetInput());
	Controller->SetInputMode(Mode);
	// Mouse pointer visible while typing (clicks anywhere keep the focus in the input line; see STOLChatBox).
	Controller->SetShowMouseCursor(true);
	FSlateApplication::Get().SetKeyboardFocus(Box->GetInput(), EFocusCause::SetDirectly);
}

void UTOLChatComponent::CloseChat()
{
	if (!bOpen) return;
	bOpen = false;
	if (Box) Box->SetOpen(false);
	if (APlayerController* Controller = GetController())
	{
		Controller->SetShowMouseCursor(false);
		Controller->SetInputMode(FInputModeGameOnly());
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UTOLChatComponent::HandleBoxSubmit(const FString& Text)
{
	Say(Text);
	CloseChat();
}

void UTOLChatComponent::Say(const FString& Text)
{
	const FString Clean = CleanMessage(Text);
	if (!Clean.IsEmpty()) ServerSay(Clean);
}

FString UTOLChatComponent::CleanMessage(const FString& Text)
{
	FString Out;
	Out.Reserve(Text.Len());
	for (const TCHAR C : Text) Out.AppendChar(FChar::IsControl(C) ? TEXT(' ') : C);
	Out.TrimStartAndEndInline();
	return Out.Left(UTOLChatSubsystem::MaxMessageLength);
}

void UTOLChatComponent::ServerSay_Implementation(const FString& Text)
{
	const FString Clean = CleanMessage(Text);
	UTOLChatSubsystem* Chat = UTOLChatSubsystem::Get(this);
	const APlayerController* Controller = GetController();
	if (Clean.IsEmpty() || !Chat || !Controller) return;

	const double Now = FPlatformTime::Seconds();
	SentTimes.RemoveAll([this, Now](double Time) { return Now - Time > BurstSeconds; });
	if (SentTimes.Num() >= BurstCount || (!SentTimes.IsEmpty() && Now - SentTimes.Last() < MinInterval))
	{
		FTOLChatLine Notice;
		Notice.Text = TEXT("Too many messages - wait a moment.");
		Notice.bSystem = true;
		Deliver(Notice); // only to the sender
		return;
	}
	SentTimes.Add(Now);

	FTOLChatLine Line;
	Line.Sender = UTOLChatSubsystem::DisplayName(Controller->PlayerState); // never trust a name from the client
	Line.Text = Clean;
	Chat->Broadcast(Line);
}

void UTOLChatComponent::ServerReady_Implementation()
{
	if (bReady) return;
	bReady = true;
	if (const UTOLChatSubsystem* Chat = UTOLChatSubsystem::Get(this)) ClientHistory(Chat->GetHistory());
}

void UTOLChatComponent::Deliver(const FTOLChatLine& Line)
{
	if (IsLocalOwner()) Receive(Line);
	else ClientReceive(Line);
}

void UTOLChatComponent::ClientReceive_Implementation(const FTOLChatLine& Line)
{
	Receive(Line);
}

void UTOLChatComponent::ClientHistory_Implementation(const TArray<FTOLChatLine>& HistoryLines)
{
	for (const FTOLChatLine& Line : HistoryLines) Receive(Line);
}

void UTOLChatComponent::Receive(const FTOLChatLine& Line)
{
	FShownLine& Shown = Lines.AddDefaulted_GetRef();
	Shown.Line = Line;
	Shown.Time = FPlatformTime::Seconds();
	if (Lines.Num() > MaxShownLines) Lines.RemoveAt(0, Lines.Num() - MaxShownLines);
	if (Box) Box->AddLine(Shown.Line, Shown.Time);
}

TArray<FTOLChatLine> UTOLChatComponent::GetLines() const
{
	TArray<FTOLChatLine> Out;
	for (const FShownLine& Shown : Lines) Out.Add(Shown.Line);
	return Out;
}

void UTOLChatComponent::RefreshBox()
{
	if (!Box) return;
	Box->SetOpen(bOpen);
}
