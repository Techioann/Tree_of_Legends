#include "TOLScoreboard.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/InputComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Net/UnrealNetwork.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "TOLChat.h"
#include "TOLCutValuation.h"
#include "TOLSessionSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FName MoneyStatName(TEXT("Money Current"));
	const FLinearColor Gold(1.f, .82f, .35f);
	const FLinearColor TextColor(.97f, .97f, .97f);
	const FLinearColor DimColor(1.f, 1.f, 1.f, .55f);
	const FLinearColor GoodColor(.55f, 1.f, .55f);
	const FLinearColor BadColor(1.f, .5f, .45f);
	const FLinearColor ShadowColor(0.f, 0.f, 0.f, .85f);

	FSlateFontInfo BoardFont(const FName Typeface, const float Size)
	{
		return FCoreStyle::GetDefaultFontStyle(Typeface, Size, FFontOutlineSettings(1, FLinearColor(0.f, 0.f, 0.f, .6f)));
	}

	/** Same colours as the names in the chat. */
	FLinearColor NameColor(const FString& Name)
	{
		static const FLinearColor Palette[] = {
			FLinearColor(.45f, .8f, 1.f), FLinearColor(.55f, 1.f, .55f), FLinearColor(1.f, .6f, .45f),
			FLinearColor(.85f, .6f, 1.f), FLinearColor(1.f, .9f, .45f), FLinearColor(.5f, 1.f, .9f) };
		return Palette[GetTypeHash(Name) % UE_ARRAY_COUNT(Palette)];
	}

	/** BPC_PlayerStats is a Blueprint component; its "Money Current" (coins) is read and written by name. */
	UObject* FindPlayerStats(const APawn* Pawn)
	{
		if (!Pawn) return nullptr;
		for (UActorComponent* Component : Pawn->GetComponents())
			if (Component && CastField<FNumericProperty>(Component->GetClass()->FindPropertyByName(MoneyStatName))) return Component;
		return nullptr;
	}

	UTOLPlayerInfoComponent* InfoOf(const APlayerState* PlayerState)
	{
		return PlayerState ? PlayerState->FindComponentByClass<UTOLPlayerInfoComponent>() : nullptr;
	}

	void SendChatNotice(APlayerController* Controller, const FString& Text)
	{
		UTOLChatComponent* Chat = Controller ? Controller->FindComponentByClass<UTOLChatComponent>() : nullptr;
		if (!Chat) return;
		FTOLChatLine Line;
		Line.Text = Text;
		Line.bSystem = true;
		Chat->Deliver(Line);
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Slate overlay

/** Player list in the top centre; in focus mode also Send / Kick buttons and the transfer panel. */
class STOLScoreboard : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STOLScoreboard) {}
	SLATE_END_ARGS()

	TWeakObjectPtr<UTOLScoreboardComponent> Owner;
	TFunction<void()> OnClose;

	void Construct(const FArguments&)
	{
		PanelBrush = FSlateRoundedBoxBrush(FLinearColor(0.f, 0.f, 0.f, .62f), 10.f, FLinearColor(1.f, 1.f, 1.f, .1f), 1.f);
		RowBrush = FSlateRoundedBoxBrush(FLinearColor(1.f, 1.f, 1.f, .05f), 6.f);
		LocalRowBrush = FSlateRoundedBoxBrush(FLinearColor(1.f, .82f, .35f, .12f), 6.f, FLinearColor(1.f, .82f, .35f, .35f), 1.f);
		InnerBrush = FSlateRoundedBoxBrush(FLinearColor(0.f, 0.f, 0.f, .35f), 8.f, FLinearColor(1.f, 1.f, 1.f, .08f), 1.f);

		ButtonStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
		ButtonStyle
			.SetNormal(FSlateRoundedBoxBrush(FLinearColor(1.f, 1.f, 1.f, .1f), 5.f, FLinearColor(1.f, 1.f, 1.f, .15f), 1.f))
			.SetHovered(FSlateRoundedBoxBrush(FLinearColor(1.f, .82f, .35f, .3f), 5.f, FLinearColor(1.f, .82f, .35f, .7f), 1.f))
			.SetPressed(FSlateRoundedBoxBrush(FLinearColor(1.f, .82f, .35f, .5f), 5.f, FLinearColor(1.f, .82f, .35f, .9f), 1.f))
			.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(1.f, 1.f, 1.f, .04f), 5.f))
			.SetNormalPadding(FMargin(10.f, 4.f))
			.SetPressedPadding(FMargin(10.f, 5.f, 10.f, 3.f));

		const FSlateBrush InputBrush = FSlateRoundedBoxBrush(FLinearColor(0.f, 0.f, 0.f, .6f), 6.f, FLinearColor(1.f, 1.f, 1.f, .15f), 1.f);
		const FSlateBrush InputFocusBrush = FSlateRoundedBoxBrush(FLinearColor(0.f, 0.f, 0.f, .6f), 6.f, FLinearColor(1.f, .82f, .35f, .7f), 1.f);
		InputStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		InputStyle
			.SetBackgroundImageNormal(InputBrush)
			.SetBackgroundImageHovered(InputBrush)
			.SetBackgroundImageFocused(InputFocusBrush)
			.SetBackgroundImageReadOnly(InputBrush)
			.SetPadding(FMargin(10.f, 6.f))
			.SetFont(BoardFont("Medium", 14))
			.SetForegroundColor(FSlateColor(TextColor))
			.SetFocusedForegroundColor(FSlateColor(FLinearColor::White))
			.SetBackgroundColor(FSlateColor(FLinearColor::White));

		SetVisibility(TAttribute<EVisibility>::CreateLambda([this]
		{
			if (!bShown) return EVisibility::Collapsed;
			return bFocused ? EVisibility::Visible : EVisibility::HitTestInvisible;
		}));

		ChildSlot
		[
			// Full screen while focused, so a click anywhere (right mouse = close) reaches this widget.
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
			.Padding(FMargin(16.f, 90.f, 16.f, 16.f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Top)
			[
				SNew(SBox)
				// 660 px, narrower in small windows (16 px margin each side).
				.WidthOverride_Lambda([this] { return FOptionalSize(FMath::Clamp(GetCachedGeometry().GetLocalSize().X - 32.f, 320.f, 660.f)); })
				[
					SNew(SBorder)
					.BorderImage(&PanelBrush)
					.Padding(FMargin(16.f, 12.f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
							[
								Label(INVTEXT("PLAYERS"), BoardFont("Bold", 18), Gold)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								SNew(STextBlock).Font(BoardFont("Medium", 12)).ColorAndOpacity(DimColor)
								.Text_Lambda([this] { return FText::Format(INVTEXT("{0} in game"), FText::AsNumber(RowPlayers.Num())); })
							]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(10.f, 0.f, 10.f, 4.f)
						[
							Columns(Label(INVTEXT("NAME"), BoardFont("Bold", 11), DimColor),
								Label(INVTEXT("PING"), BoardFont("Bold", 11), DimColor),
								Label(INVTEXT("WALLET"), BoardFont("Bold", 11), DimColor),
								SNullWidget::NullWidget)
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(RowsBox, SVerticalBox)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
						[
							BuildTransferPanel()
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(2.f, 8.f, 2.f, 0.f)
						[
							SNew(STextBlock).Font(BoardFont("Medium", 13)).AutoWrapText(true)
							.Visibility_Lambda([this] { return GetResult().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
							.Text_Lambda([this] { return FText::FromString(GetResult()); })
							.ColorAndOpacity_Lambda([this] { return FSlateColor(Owner.IsValid() && Owner->WasLastResultSuccess() ? GoodColor : BadColor); })
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(2.f, 8.f, 2.f, 0.f)
						[
							SNew(STextBlock).Font(BoardFont("Medium", 12)).ColorAndOpacity(DimColor)
							.Text_Lambda([this]
							{
								return bFocused ? INVTEXT("Tab / Esc / right mouse button - close")
									: INVTEXT("Right mouse button - use the list (send money)");
							})
						]
					]
				]
			]
		];
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	void SetShown(bool bInShown)
	{
		bShown = bInShown;
		if (!bShown) SetFocused(false);
		Refresh(true);
	}

	void SetFocused(bool bInFocused)
	{
		bFocused = bInFocused;
		PendingKey = FKey();
		if (!bFocused) CancelTransfer();
	}

	/** Rebuilds the rows when players joined or left (texts inside the rows update by themselves). */
	void Refresh(bool bForce = false)
	{
		const APlayerController* Controller = Owner.IsValid() ? Cast<APlayerController>(Owner->GetOwner()) : nullptr;
		const UWorld* World = Controller ? Controller->GetWorld() : nullptr;
		const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
		TArray<TWeakObjectPtr<APlayerState>> Players;
		if (GameState)
			for (APlayerState* PS : GameState->PlayerArray)
				if (PS && !PS->IsInactive()) Players.Add(PS);
		Players.Sort([](const TWeakObjectPtr<APlayerState>& A, const TWeakObjectPtr<APlayerState>& B)
		{
			const bool bHostA = InfoOf(A.Get()) && InfoOf(A.Get())->bIsHost;
			const bool bHostB = InfoOf(B.Get()) && InfoOf(B.Get())->bIsHost;
			return bHostA != bHostB ? bHostA : UTOLChatSubsystem::DisplayName(A.Get()) < UTOLChatSubsystem::DisplayName(B.Get());
		});
		if (!bForce && Players == RowPlayers) return;
		RowPlayers = Players;
		LocalPlayerState = Controller ? Controller->PlayerState : nullptr;
		if (SelectedTarget.IsValid() && !RowPlayers.Contains(SelectedTarget)) CancelTransfer();
		RowsBox->ClearChildren();
		for (const TWeakObjectPtr<APlayerState>& Player : RowPlayers) RowsBox->AddSlot().AutoHeight().Padding(0.f, 2.f)[BuildRow(Player)];
	}

	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
	{
		const FKey Key = Event.GetKey();
		if (Key == EKeys::Tab || Key == EKeys::Escape)
		{
			if (bFocused && !Event.IsRepeat()) PendingKey = Key;
			return FReply::Handled(); // no Slate focus navigation, no pause menu, no PIE stop
		}
		return SCompoundWidget::OnKeyDown(Geometry, Event);
	}

	virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override
	{
		// Acting on release, so the key is up when the game gets its input back.
		if (!PendingKey.IsValid() || Event.GetKey() != PendingKey) return SCompoundWidget::OnKeyUp(Geometry, Event);
		const FKey Key = PendingKey;
		PendingKey = FKey();
		if (Key == EKeys::Escape && SelectedTarget.IsValid()) CancelTransfer();
		else if (OnClose) OnClose();
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!bFocused) return FReply::Unhandled();
		if (Event.GetEffectingButton() == EKeys::RightMouseButton) PendingKey = EKeys::RightMouseButton;
		// A click on the panel (not on a button or the amount box) takes keyboard focus back, so Esc / Tab work.
		return FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Mouse);
	}

	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (PendingKey == EKeys::RightMouseButton && Event.GetEffectingButton() == EKeys::RightMouseButton)
		{
			PendingKey = FKey();
			if (OnClose) OnClose();
			return FReply::Handled();
		}
		return bFocused ? FReply::Handled() : FReply::Unhandled();
	}

private:
	static TSharedRef<SWidget> Label(const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Color)
	{
		return SNew(STextBlock).Font(Font).Text(Text).ColorAndOpacity(Color)
			.ShadowOffset(FVector2D(1.f, 1.f)).ShadowColorAndOpacity(ShadowColor);
	}

	static TSharedRef<SWidget> Columns(const TSharedRef<SWidget>& Name, const TSharedRef<SWidget>& Ping,
		const TSharedRef<SWidget>& Wallet, const TSharedRef<SWidget>& Actions)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[Name]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(70.f)[Ping]]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(120.f)[Wallet]]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(150.f).HAlign(HAlign_Right)[Actions]];
	}

	TSharedRef<SWidget> Button(const FText& Text, TFunction<void()> OnClick, TFunction<bool()> IsVisible)
	{
		return SNew(SButton)
			.ButtonStyle(&ButtonStyle)
			.Visibility_Lambda([IsVisible] { return IsVisible() ? EVisibility::Visible : EVisibility::Collapsed; })
			.OnClicked_Lambda([OnClick] { OnClick(); return FReply::Handled(); })
			[
				SNew(STextBlock).Font(BoardFont("Bold", 12)).Text(Text).ColorAndOpacity(TextColor)
			];
	}

	TSharedRef<SWidget> BuildRow(const TWeakObjectPtr<APlayerState> Player)
	{
		const bool bLocal = Player == LocalPlayerState;
		const FString Name = UTOLChatSubsystem::DisplayName(Player.Get());
		const bool bHost = InfoOf(Player.Get()) && InfoOf(Player.Get())->bIsHost;

		TSharedRef<SHorizontalBox> NameBox = SNew(SHorizontalBox);
		if (bHost)
		{
			NameBox->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(SBorder).BorderImage(&LocalRowBrush).Padding(FMargin(6.f, 1.f))
				[
					Label(INVTEXT("HOST"), BoardFont("Bold", 10), Gold)
				]
			];
		}
		NameBox->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			Label(FText::FromString(bLocal ? Name + TEXT("  (you)") : Name), BoardFont("Bold", 15), NameColor(Name))
		];

		TSharedRef<SWidget> Ping = SNew(STextBlock).Font(BoardFont("Medium", 14)).ColorAndOpacity(TextColor)
			.ShadowOffset(FVector2D(1.f, 1.f)).ShadowColorAndOpacity(ShadowColor)
			.Text_Lambda([Player, bHost]
			{
				const APlayerState* PS = Player.Get();
				if (!PS || bHost) return INVTEXT("-");
				return FText::Format(INVTEXT("{0} ms"), FText::AsNumber(FMath::RoundToInt(PS->GetPingInMilliseconds())));
			});

		TSharedRef<SWidget> Wallet = SNew(STextBlock).Font(BoardFont("Bold", 15)).ColorAndOpacity(GoodColor)
			.ShadowOffset(FVector2D(1.f, 1.f)).ShadowColorAndOpacity(ShadowColor)
			.Text_Lambda([Player]
			{
				const UTOLPlayerInfoComponent* Info = InfoOf(Player.Get());
				return Info && Info->WalletMinor >= 0 ? FText::FromString(UTOLScoreboardSubsystem::FormatMoney(Info->WalletMinor)) : INVTEXT("-");
			});

		TSharedRef<SHorizontalBox> Actions = SNew(SHorizontalBox);
		if (!bLocal)
		{
			Actions->AddSlot().AutoWidth().Padding(4.f, 0.f, 0.f, 0.f)
			[
				Button(INVTEXT("Send $"), [this, Player] { BeginTransfer(Player); }, [this] { return bFocused; })
			];
			Actions->AddSlot().AutoWidth().Padding(4.f, 0.f, 0.f, 0.f)
			[
				Button(INVTEXT("Kick"), [this, Player, Name]
				{
					UTOLSessionSubsystem* Session = UTOLSessionSubsystem::Get(Owner.Get());
					if (!Session || !Player.IsValid()) return;
					FTOLPlayerEntry Entry;
					Entry.Name = Name;
					Entry.PlayerState = Player;
					Session->KickPlayer(Entry);
				}, [this]
				{
					const UTOLSessionSubsystem* Session = bFocused ? UTOLSessionSubsystem::Get(Owner.Get()) : nullptr;
					return Session && Session->IsHosting();
				})
			];
		}

		return SNew(SBorder)
			.BorderImage(bLocal ? &LocalRowBrush : &RowBrush)
			.Padding(FMargin(10.f, 6.f))
			[
				Columns(NameBox, Ping, Wallet, Actions)
			];
	}

	TSharedRef<SWidget> BuildTransferPanel()
	{
		auto AddAmount = [this](int64 Minor)
		{
			int64 Current = 0;
			UTOLScoreboardSubsystem::ParseMoney(AmountBox->GetText().ToString(), Current);
			const int64 Total = FMath::Max<int64>(Current, 0) + Minor;
			AmountBox->SetText(FText::FromString(UTOLScoreboardSubsystem::FormatMoney(Total).RightChop(1)));
		};
		return SNew(SBorder)
			.Visibility_Lambda([this] { return bFocused && SelectedTarget.IsValid() ? EVisibility::Visible : EVisibility::Collapsed; })
			.BorderImage(&InnerBrush)
			.Padding(FMargin(12.f, 10.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
				[
					SNew(STextBlock).Font(BoardFont("Bold", 14)).ColorAndOpacity(Gold)
					.Text_Lambda([this]
					{
						return FText::Format(INVTEXT("Send money to {0}"), FText::FromString(UTOLChatSubsystem::DisplayName(SelectedTarget.Get())));
					})
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
					[
						SAssignNew(AmountBox, SEditableTextBox)
						.Style(&InputStyle)
						.HintText(INVTEXT("Amount, e.g. 5 or 2.50"))
						.OnKeyDownHandler(this, &STOLScoreboard::HandleAmountKeyDown)
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)
					[
						Button(INVTEXT("+1"), [AddAmount] { AddAmount(100); }, [] { return true; })
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)
					[
						Button(INVTEXT("+10"), [AddAmount] { AddAmount(1000); }, [] { return true; })
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 12.f, 0.f)
					[
						Button(INVTEXT("+100"), [AddAmount] { AddAmount(10000); }, [] { return true; })
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)
					[
						Button(INVTEXT("Send"), [this] { SubmitTransfer(); }, [] { return true; })
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						Button(INVTEXT("Cancel"), [this] { CancelTransfer(); }, [] { return true; })
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
				[
					SNew(STextBlock).Font(BoardFont("Medium", 12)).ColorAndOpacity(BadColor)
					.Visibility_Lambda([this] { return LocalError.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
					.Text_Lambda([this] { return FText::FromString(LocalError); })
				]
			];
	}

	void BeginTransfer(const TWeakObjectPtr<APlayerState>& Player)
	{
		SelectedTarget = Player;
		LocalError.Reset();
		AmountBox->SetText(FText::GetEmpty());
		FSlateApplication::Get().SetKeyboardFocus(AmountBox, EFocusCause::SetDirectly);
	}

	void CancelTransfer()
	{
		SelectedTarget.Reset();
		LocalError.Reset();
		if (AmountBox) AmountBox->SetText(FText::GetEmpty());
		if (bFocused) FSlateApplication::Get().SetKeyboardFocus(SharedThis(this), EFocusCause::SetDirectly);
	}

	void SubmitTransfer()
	{
		APlayerState* Target = SelectedTarget.Get();
		if (!Owner.IsValid() || !Target) { CancelTransfer(); return; }
		int64 Minor = 0;
		if (!UTOLScoreboardSubsystem::ParseMoney(AmountBox->GetText().ToString(), Minor))
		{
			LocalError = TEXT("Enter an amount like 5 or 2.50.");
			return;
		}
		const UTOLPlayerInfoComponent* Mine = InfoOf(LocalPlayerState.Get());
		if (Mine && Mine->WalletMinor >= 0 && Minor > Mine->WalletMinor)
		{
			LocalError = FString::Printf(TEXT("Not enough money - you have %s."), *UTOLScoreboardSubsystem::FormatMoney(Mine->WalletMinor));
			return;
		}
		Owner->RequestTransfer(Target, Minor); // the server checks everything again
		CancelTransfer();
	}

	FReply HandleAmountKeyDown(const FGeometry&, const FKeyEvent& Event)
	{
		const FKey Key = Event.GetKey();
		if (Key == EKeys::Enter)
		{
			if (!Event.IsRepeat()) SubmitTransfer();
			return FReply::Handled();
		}
		if (Key == EKeys::Escape)
		{
			if (!Event.IsRepeat()) PendingKey = Key; // released -> closes the panel (OnKeyUp)
			return FReply::Handled();
		}
		if (Key == EKeys::Tab) return FReply::Handled();
		return FReply::Unhandled();
	}

	FString GetResult() const
	{
		return Owner.IsValid() ? Owner->GetLastResult() : FString();
	}

	FSlateBrush PanelBrush;
	FSlateBrush RowBrush;
	FSlateBrush LocalRowBrush;
	FSlateBrush InnerBrush;
	FButtonStyle ButtonStyle;
	FEditableTextBoxStyle InputStyle;
	TSharedPtr<SVerticalBox> RowsBox;
	TSharedPtr<SEditableTextBox> AmountBox;
	TArray<TWeakObjectPtr<APlayerState>> RowPlayers;
	TWeakObjectPtr<APlayerState> LocalPlayerState;
	TWeakObjectPtr<APlayerState> SelectedTarget;
	FString LocalError;
	FKey PendingKey;
	bool bShown = false;
	bool bFocused = false;
};

// ---------------------------------------------------------------------------------------------------------------
// Subsystem (server)

bool UTOLScoreboardSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UTOLScoreboardSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoginHandle = FGameModeEvents::GameModePostLoginEvent.AddUObject(this, &UTOLScoreboardSubsystem::OnPostLogin);
}

void UTOLScoreboardSubsystem::Deinitialize()
{
	FGameModeEvents::GameModePostLoginEvent.Remove(PostLoginHandle);
	Super::Deinitialize();
}

void UTOLScoreboardSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client) return;
	for (FConstPlayerControllerIterator It = InWorld.GetPlayerControllerIterator(); It; ++It) AddComponents(It->Get());
}

void UTOLScoreboardSubsystem::OnPostLogin(AGameModeBase* GameMode, APlayerController* Controller)
{
	// The event is global (PIE runs several worlds in one process): only this world's logins.
	if (!GameMode || !Controller || GameMode->GetWorld() != GetWorld()) return;
	AddComponents(Controller);
}

void UTOLScoreboardSubsystem::AddComponents(APlayerController* Controller)
{
	if (!Controller) return;
	if (!Controller->FindComponentByClass<UTOLScoreboardComponent>())
	{
		UTOLScoreboardComponent* Board = NewObject<UTOLScoreboardComponent>(Controller, TEXT("TOLScoreboard"));
		Board->SetIsReplicated(true);
		Controller->AddInstanceComponent(Board);
		Board->RegisterComponent();
	}
	APlayerState* PlayerState = Controller->PlayerState;
	if (PlayerState && !InfoOf(PlayerState))
	{
		UTOLPlayerInfoComponent* Info = NewObject<UTOLPlayerInfoComponent>(PlayerState, TEXT("TOLPlayerInfo"));
		Info->bIsHost = Controller->IsLocalController();
		Info->SetIsReplicated(true);
		PlayerState->AddInstanceComponent(Info);
		Info->RegisterComponent();
		Info->RefreshWallet();
	}
}

bool UTOLScoreboardSubsystem::ReadWalletMinor(const APlayerState* PlayerState, int64& OutMinor)
{
	const UObject* Stats = FindPlayerStats(PlayerState ? PlayerState->GetPawn() : nullptr);
	const FNumericProperty* Property = Stats ? CastField<FNumericProperty>(Stats->GetClass()->FindPropertyByName(MoneyStatName)) : nullptr;
	if (!Property) return false;
	const void* Value = Property->ContainerPtrToValuePtr<void>(Stats);
	const double Coins = Property->IsFloatingPoint() ? Property->GetFloatingPointPropertyValue(Value) : double(Property->GetSignedIntPropertyValue(Value));
	if (!FMath::IsFinite(Coins)) return false;
	const double Minor = FMath::RoundToDouble(Coins * 100.0);
	if (FMath::Abs(Minor) > double(TOLCutValuation::MaxMoney)) return false;
	OutMinor = static_cast<int64>(Minor);
	return true;
}

bool UTOLScoreboardSubsystem::WriteWalletMinor(APlayerState* PlayerState, int64 Minor)
{
	APawn* Pawn = PlayerState ? PlayerState->GetPawn() : nullptr;
	UObject* Stats = FindPlayerStats(Pawn);
	const FNumericProperty* Property = Stats ? CastField<FNumericProperty>(Stats->GetClass()->FindPropertyByName(MoneyStatName)) : nullptr;
	if (!Property) return false;
	void* Target = Property->ContainerPtrToValuePtr<void>(Stats);
	if (Property->IsFloatingPoint()) Property->SetFloatingPointPropertyValue(Target, double(Minor) / 100.0);
	else Property->SetIntPropertyValue(Target, Minor / 100); // an Integer stat holds whole coins
	Pawn->ForceNetUpdate();
	return true;
}

FString UTOLScoreboardSubsystem::FormatMoney(int64 Minor)
{
	const int64 Abs = Minor < 0 ? -Minor : Minor;
	return FString::Printf(TEXT("%s$%lld.%02lld"), Minor < 0 ? TEXT("-") : TEXT(""), Abs / 100, Abs % 100);
}

bool UTOLScoreboardSubsystem::ParseMoney(const FString& Text, int64& OutMinor)
{
	FString S = Text.Replace(TEXT(" "), TEXT(""));
	S.RemoveFromStart(TEXT("$"));
	S.RemoveFromEnd(TEXT("$"));
	S.ReplaceCharInline(TEXT(','), TEXT('.'));
	int64 Whole = 0, Fraction = 0;
	int32 WholeDigits = 0, FractionDigits = 0;
	bool bDot = false;
	for (const TCHAR C : S)
	{
		if (C == TEXT('.'))
		{
			if (bDot) return false;
			bDot = true;
			continue;
		}
		if (!FChar::IsDigit(C)) return false;
		const int32 Digit = C - TEXT('0');
		if (bDot)
		{
			if (++FractionDigits > 2) return false;
			Fraction = Fraction * 10 + Digit;
		}
		else
		{
			if (++WholeDigits > 13) return false;
			Whole = Whole * 10 + Digit;
		}
	}
	if (WholeDigits + FractionDigits == 0) return false;
	if (FractionDigits == 1) Fraction *= 10;
	OutMinor = Whole * 100 + Fraction;
	return OutMinor > 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Player info (PlayerState)

UTOLPlayerInfoComponent::UTOLPlayerInfoComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = .25f;
	SetIsReplicatedByDefault(true);
}

void UTOLPlayerInfoComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UTOLPlayerInfoComponent, WalletMinor);
	DOREPLIFETIME(UTOLPlayerInfoComponent, bIsHost);
}

void UTOLPlayerInfoComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (GetOwnerRole() == ROLE_Authority) RefreshWallet();
	else SetComponentTickEnabled(false);
}

void UTOLPlayerInfoComponent::RefreshWallet()
{
	int64 Minor = 0;
	WalletMinor = UTOLScoreboardSubsystem::ReadWalletMinor(Cast<APlayerState>(GetOwner()), Minor) ? Minor : -1;
}

// ---------------------------------------------------------------------------------------------------------------
// Scoreboard (player controller)

UTOLScoreboardComponent::UTOLScoreboardComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = .1f;
	SetIsReplicatedByDefault(true);
	ShowKey = EKeys::Tab;
	FocusKey = EKeys::RightMouseButton;
}

APlayerController* UTOLScoreboardComponent::GetController() const
{
	return Cast<APlayerController>(GetOwner());
}

bool UTOLScoreboardComponent::IsLocalOwner() const
{
	const APlayerController* Controller = GetController();
	return Controller && Controller->IsLocalController();
}

void UTOLScoreboardComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	TeardownLocalUI();
	Super::EndPlay(Reason);
}

void UTOLScoreboardComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	// The local player and viewport may arrive after BeginPlay on a joining client.
	if (!Board && IsLocalOwner()) SetupLocalUI();
	if (!Board || !bShown) return;

	const APlayerController* Controller = GetController();
	const UTOLChatComponent* Chat = Controller ? Controller->FindComponentByClass<UTOLChatComponent>() : nullptr;
	// Another screen took over (pause, shop, settings show the cursor; the chat box): get out of its way.
	if ((!bFocused && Controller && Controller->bShowMouseCursor) || (Chat && Chat->IsChatOpen()))
	{
		Hide();
		return;
	}
	Board->Refresh();
}

void UTOLScoreboardComponent::SetupLocalUI()
{
	APlayerController* Controller = GetController();
	ULocalPlayer* LocalPlayer = Controller ? Controller->GetLocalPlayer() : nullptr;
	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!LocalPlayer || !Viewport) return;

	Board = SNew(STOLScoreboard);
	Board->Owner = this;
	TWeakObjectPtr<UTOLScoreboardComponent> WeakThis(this);
	Board->OnClose = [WeakThis] { if (WeakThis.IsValid()) WeakThis->Hide(); };
	Viewport->AddViewportWidgetForPlayer(LocalPlayer, Board.ToSharedRef(), 45);

	BoardInput = NewObject<UInputComponent>(Controller, TEXT("TOLScoreboardInput"));
	BoardInput->BindKey(ShowKey, IE_Pressed, this, &UTOLScoreboardComponent::HandleShowPressed);
	BoardInput->BindKey(ShowKey, IE_Released, this, &UTOLScoreboardComponent::HandleShowReleased);
	Controller->PushInputComponent(BoardInput);

	// The focus key (right mouse) is IA_Grabbing in the game. While the list is open a higher-priority mapping
	// takes it, so pressing it opens focus mode instead of grabbing a log.
	FocusAction = NewObject<UInputAction>(this, TEXT("TOLScoreboardFocusAction"));
	FocusContext = NewObject<UInputMappingContext>(this, TEXT("TOLScoreboardFocusContext"));
	FocusContext->MapKey(FocusAction, FocusKey);
	FocusInput = NewObject<UEnhancedInputComponent>(Controller, TEXT("TOLScoreboardFocusInput"));
	FocusInput->BindAction(FocusAction, ETriggerEvent::Started, this, &UTOLScoreboardComponent::HandleFocusAction);
	Controller->PushInputComponent(FocusInput);
}

void UTOLScoreboardComponent::TeardownLocalUI()
{
	APlayerController* Controller = GetController();
	if (bShown) Hide();
	if (Controller && BoardInput) Controller->PopInputComponent(BoardInput);
	if (Controller && FocusInput) Controller->PopInputComponent(FocusInput);
	BoardInput = nullptr;
	FocusInput = nullptr;
	if (Board)
	{
		UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
		ULocalPlayer* LocalPlayer = Controller ? Controller->GetLocalPlayer() : nullptr;
		if (Viewport && LocalPlayer) Viewport->RemoveViewportWidgetForPlayer(LocalPlayer, Board.ToSharedRef());
		Board.Reset();
	}
}

void UTOLScoreboardComponent::SetFocusKeyBlocked(bool bBlocked)
{
	if (bBlocked == bFocusKeyBlocked || !FocusContext) return;
	const APlayerController* Controller = GetController();
	ULocalPlayer* LocalPlayer = Controller ? Controller->GetLocalPlayer() : nullptr;
	UEnhancedInputLocalPlayerSubsystem* Input = LocalPlayer ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer) : nullptr;
	if (!Input) return;
	if (bBlocked) Input->AddMappingContext(FocusContext, 10000);
	else Input->RemoveMappingContext(FocusContext);
	bFocusKeyBlocked = bBlocked;
}

void UTOLScoreboardComponent::HandleShowPressed()
{
	if (!bFocused) Show();
}

void UTOLScoreboardComponent::HandleShowReleased()
{
	if (!bFocused) Hide();
}

void UTOLScoreboardComponent::HandleFocusAction()
{
	if (bShown && !bFocused) EnterFocus();
}

void UTOLScoreboardComponent::Show()
{
	APlayerController* Controller = GetController();
	if (bShown || !Board || !Controller || !IsLocalOwner()) return;
	const UTOLChatComponent* Chat = Controller->FindComponentByClass<UTOLChatComponent>();
	// Another menu (pause, shop, settings) owns the screen: it shows the cursor.
	if (Controller->bShowMouseCursor || (Chat && Chat->IsChatOpen())) return;
	bShown = true;
	LastResult.Reset();
	Board->SetShown(true);
	SetFocusKeyBlocked(true);
}

void UTOLScoreboardComponent::Hide()
{
	if (!bShown) return;
	if (bFocused) ExitFocus();
	bShown = false;
	if (Board) Board->SetShown(false);
	SetFocusKeyBlocked(false);
}

void UTOLScoreboardComponent::EnterFocus()
{
	APlayerController* Controller = GetController();
	if (!bShown) Show();
	if (!bShown || bFocused || !Board || !Controller) return;
	bFocused = true; // before the flush: its Tab release must not close the list
	Board->SetFocused(true);
	Controller->FlushPressedKeys(); // no running on, no mouse look
	Controller->bShowMouseCursor = true;
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Board);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	Controller->SetInputMode(Mode);
	FSlateApplication::Get().SetKeyboardFocus(Board, EFocusCause::SetDirectly);
}

void UTOLScoreboardComponent::ExitFocus()
{
	if (!bFocused) return;
	bFocused = false;
	if (Board) Board->SetFocused(false);
	if (APlayerController* Controller = GetController())
	{
		Controller->bShowMouseCursor = false;
		Controller->SetInputMode(FInputModeGameOnly());
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UTOLScoreboardComponent::RequestTransfer(APlayerState* Target, int64 AmountMinor)
{
	if (!Target || AmountMinor <= 0) return;
	LastResult = TEXT("Sending...");
	bLastResultSuccess = true;
	ServerTransfer(Target, AmountMinor);
}

void UTOLScoreboardComponent::ServerTransfer_Implementation(APlayerState* Target, int64 AmountMinor)
{
	UWorld* World = GetWorld();
	APlayerController* Controller = GetController();
	APlayerState* Sender = Controller ? Controller->PlayerState : nullptr;
	auto Reject = [this, Sender](const FString& Reason)
	{
		UE_LOG(LogTemp, Display, TEXT("Transfer rejected: %s (from %s)."), *Reason, *UTOLChatSubsystem::DisplayName(Sender));
		ClientTransferResult(false, Reason);
	};
	if (!World || !Sender) return;

	const double Now = World->GetTimeSeconds();
	if (Now - LastTransferTime < TransferCooldown) { Reject(TEXT("Wait a moment before the next transfer.")); return; }
	if (World->bIsTearingDown || World->IsInSeamlessTravel()) { Reject(TEXT("No transfers during a map change.")); return; }
	if (AmountMinor <= 0) { Reject(TEXT("The amount must be more than $0.00.")); return; }
	if (AmountMinor > TOLCutValuation::MaxMoney) { Reject(TEXT("The amount is too large.")); return; }
	if (!Target || Target == Sender) { Reject(TEXT("You can't send money to yourself.")); return; }
	APlayerController* TargetController = Cast<APlayerController>(Target->GetOwningController());
	if (Target->GetWorld() != World || Target->IsInactive() || !TargetController)
	{
		Reject(TEXT("That player is no longer in the game."));
		return;
	}

	const FString SenderName = UTOLChatSubsystem::DisplayName(Sender);
	const FString TargetName = UTOLChatSubsystem::DisplayName(Target);
	int64 SenderMinor = 0, TargetMinor = 0;
	if (!UTOLScoreboardSubsystem::ReadWalletMinor(Sender, SenderMinor)) { Reject(TEXT("Your wallet is not available right now.")); return; }
	if (!UTOLScoreboardSubsystem::ReadWalletMinor(Target, TargetMinor))
	{
		Reject(FString::Printf(TEXT("%s can't receive money right now."), *TargetName));
		return;
	}
	if (SenderMinor < AmountMinor)
	{
		Reject(FString::Printf(TEXT("Not enough money - you have %s."), *UTOLScoreboardSubsystem::FormatMoney(SenderMinor)));
		return;
	}
	if (TargetMinor > TOLCutValuation::MaxMoney - AmountMinor) { Reject(TEXT("The amount is too large.")); return; }

	if (!UTOLScoreboardSubsystem::WriteWalletMinor(Sender, SenderMinor - AmountMinor)) { Reject(TEXT("Your wallet is not available right now.")); return; }
	if (!UTOLScoreboardSubsystem::WriteWalletMinor(Target, TargetMinor + AmountMinor))
	{
		UTOLScoreboardSubsystem::WriteWalletMinor(Sender, SenderMinor); // put it back, nothing may get lost
		Reject(FString::Printf(TEXT("%s can't receive money right now."), *TargetName));
		return;
	}
	LastTransferTime = Now;
	if (UTOLPlayerInfoComponent* Info = InfoOf(Sender)) Info->RefreshWallet();
	if (UTOLPlayerInfoComponent* Info = InfoOf(Target)) Info->RefreshWallet();

	const FString Amount = UTOLScoreboardSubsystem::FormatMoney(AmountMinor);
	UE_LOG(LogTemp, Display, TEXT("Transfer: %s sent %s to %s (%s %s -> %s, %s %s -> %s)."), *SenderName, *Amount, *TargetName,
		*SenderName, *UTOLScoreboardSubsystem::FormatMoney(SenderMinor), *UTOLScoreboardSubsystem::FormatMoney(SenderMinor - AmountMinor),
		*TargetName, *UTOLScoreboardSubsystem::FormatMoney(TargetMinor), *UTOLScoreboardSubsystem::FormatMoney(TargetMinor + AmountMinor));

	const FString SentText = FString::Printf(TEXT("You sent %s to %s."), *Amount, *TargetName);
	const FString ReceivedText = FString::Printf(TEXT("%s sent you %s."), *SenderName, *Amount);
	ClientTransferResult(true, SentText);
	if (UTOLScoreboardComponent* TargetBoard = TargetController->FindComponentByClass<UTOLScoreboardComponent>())
		TargetBoard->ClientTransferResult(true, ReceivedText);
	SendChatNotice(Controller, SentText);
	SendChatNotice(TargetController, ReceivedText);
}

void UTOLScoreboardComponent::ClientTransferResult_Implementation(bool bSuccess, const FString& Message)
{
	TransferResult(bSuccess, Message);
}

void UTOLScoreboardComponent::TransferResult(bool bSuccess, const FString& Message)
{
	LastResult = Message;
	bLastResultSuccess = bSuccess;
}
