#include "TOLMultiplayerMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Button.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "TOLMainMenuWidget.h"
#include "TOLMenuBackdropSlate.h"
#include "TOLSessionSubsystem.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace TOLMpStyle
{
	// Same palette as the settings and save menus.
	const FLinearColor Gold(1.f, 0.7f, 0.26f, 1.f);
	const FLinearColor Cream(0.97f, 0.93f, 0.84f, 1.f);
	const FLinearColor Muted(0.74f, 0.71f, 0.64f, 1.f);
	const FLinearColor Faint(0.45f, 0.43f, 0.39f, 1.f);
	const FLinearColor Ink(0.07f, 0.05f, 0.02f, 1.f);
	const FLinearColor Shadow(0.f, 0.f, 0.f, 0.6f);
	const FLinearColor Danger(0.95f, 0.42f, 0.32f, 1.f);
	const FLinearColor Online(0.48f, 0.86f, 0.42f, 1.f);

	FSlateFontInfo Font(const FName Typeface, const int32 Size, const int32 Spacing = 0)
	{
		FSlateFontInfo Info = FCoreStyle::GetDefaultFontStyle(Typeface, Size);
		Info.LetterSpacing = Spacing;
		return Info;
	}

	FSlateRoundedBoxBrush Rounded(const FLinearColor& Fill, float Radius, const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f)
	{
		return FSlateRoundedBoxBrush(Fill, Radius, Outline, OutlineWidth);
	}

	FButtonStyle MakeButtonStyle(const FSlateBrush& Normal, const FSlateBrush& Hovered, const FSlateBrush& Pressed, const FSlateBrush& Disabled)
	{
		return FButtonStyle().SetNormal(Normal).SetHovered(Hovered).SetPressed(Pressed).SetDisabled(Disabled)
			.SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f));
	}

	struct FStyles
	{
		FSlateColorBrush White = FSlateColorBrush(FLinearColor::White);
		FSlateRoundedBoxBrush DialogPanel = Rounded(FLinearColor(0.03f, 0.035f, 0.028f, 0.98f), 12.f, FLinearColor(1.f, 0.7f, 0.26f, 0.55f), 1.5f);
		FSlateRoundedBoxBrush Row = Rounded(FLinearColor(0.f, 0.f, 0.f, 0.36f), 10.f, FLinearColor(1.f, 1.f, 1.f, 0.1f), 1.f);
		FSlateRoundedBoxBrush Panel = Rounded(FLinearColor(0.f, 0.f, 0.f, 0.3f), 12.f, FLinearColor(1.f, 1.f, 1.f, 0.08f), 1.f);
		FSlateRoundedBoxBrush Dot = Rounded(FLinearColor::White, 5.f);
		FSlateRoundedBoxBrush Tag = Rounded(FLinearColor(1.f, 0.7f, 0.26f, 0.16f), 4.f, FLinearColor(1.f, 0.7f, 0.26f, 0.6f), 1.f);
		FButtonStyle Secondary;
		FButtonStyle Primary;
		FButtonStyle Tab;
		FEditableTextBoxStyle Input;

		FStyles()
		{
			Secondary = MakeButtonStyle(
				Rounded(FLinearColor(1.f, 1.f, 1.f, 0.05f), 6.f, FLinearColor(1.f, 1.f, 1.f, 0.24f), 1.f),
				Rounded(FLinearColor(1.f, 0.7f, 0.26f, 0.14f), 6.f, FLinearColor(1.f, 0.7f, 0.26f, 0.85f), 1.f),
				Rounded(FLinearColor(1.f, 0.7f, 0.26f, 0.26f), 6.f, FLinearColor(1.f, 0.7f, 0.26f, 1.f), 1.f),
				Rounded(FLinearColor(1.f, 1.f, 1.f, 0.02f), 6.f, FLinearColor(1.f, 1.f, 1.f, 0.08f), 1.f));
			Primary = MakeButtonStyle(
				Rounded(FLinearColor(0.93f, 0.63f, 0.22f, 1.f), 6.f),
				Rounded(FLinearColor(1.f, 0.76f, 0.36f, 1.f), 6.f),
				Rounded(FLinearColor(0.8f, 0.53f, 0.17f, 1.f), 6.f),
				Rounded(FLinearColor(1.f, 1.f, 1.f, 0.05f), 6.f, FLinearColor(1.f, 1.f, 1.f, 0.08f), 1.f));
			Tab = MakeButtonStyle(
				Rounded(FLinearColor(0.f, 0.f, 0.f, 0.f), 6.f),
				Rounded(FLinearColor(1.f, 0.7f, 0.26f, 0.08f), 6.f),
				Rounded(FLinearColor(1.f, 0.7f, 0.26f, 0.16f), 6.f),
				Rounded(FLinearColor(0.f, 0.f, 0.f, 0.f), 6.f));
			Input = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			Input.SetBackgroundImageNormal(Rounded(FLinearColor(0.f, 0.f, 0.f, 0.45f), 6.f, FLinearColor(1.f, 1.f, 1.f, 0.22f), 1.f))
				.SetBackgroundImageHovered(Rounded(FLinearColor(0.f, 0.f, 0.f, 0.5f), 6.f, FLinearColor(1.f, 0.7f, 0.26f, 0.6f), 1.f))
				.SetBackgroundImageFocused(Rounded(FLinearColor(0.f, 0.f, 0.f, 0.55f), 6.f, FLinearColor(1.f, 0.7f, 0.26f, 1.f), 1.5f))
				.SetBackgroundImageReadOnly(Rounded(FLinearColor(0.f, 0.f, 0.f, 0.3f), 6.f))
				.SetFont(Font("Regular", 18))
				.SetForegroundColor(FSlateColor(Cream))
				.SetFocusedForegroundColor(FSlateColor(Cream))
				.SetBackgroundColor(FSlateColor(FLinearColor::White))
				.SetPadding(FMargin(14.f, 10.f));
		}
	};

	const FStyles& Get()
	{
		static FStyles Styles;
		return Styles;
	}

	FText TabLabel(ETOLMultiplayerTab Tab)
	{
		switch (Tab)
		{
		case ETOLMultiplayerTab::Friends: return INVTEXT("FRIENDS");
		case ETOLMultiplayerTab::Host: return INVTEXT("HOST GAME");
		case ETOLMultiplayerTab::Players: return INVTEXT("PLAYERS");
		default: return INVTEXT("SERVERS");
		}
	}

	FText VisibilityLabel(ETOLSessionVisibility Visibility)
	{
		switch (Visibility)
		{
		case ETOLSessionVisibility::FriendsOnly: return INVTEXT("FRIENDS");
		case ETOLSessionVisibility::InviteOnly: return INVTEXT("INVITE ONLY");
		default: return INVTEXT("PUBLIC");
		}
	}

	FText VisibilityHelp(ETOLSessionVisibility Visibility)
	{
		switch (Visibility)
		{
		case ETOLSessionVisibility::FriendsOnly: return INVTEXT("Not in the server list. Your Steam friends see the game in their Friends tab and can join.");
		case ETOLSessionVisibility::InviteOnly: return INVTEXT("Hidden. Only players you invite (Friends tab or Steam overlay) can join.");
		default: return INVTEXT("Listed in the server list for everyone. Friends can also join from the Friends tab.");
		}
	}
}

using namespace TOLMpStyle;

class STOLMultiplayerMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STOLMultiplayerMenu) {}
		SLATE_ARGUMENT(ETOLMultiplayerTab, Tab)
		SLATE_ARGUMENT(TWeakObjectPtr<UObject>, WorldContext)
		SLATE_EVENT(FSimpleDelegate, OnClosed)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	void RequestClose();

private:
	struct FDialogButton
	{
		FText Label;
		TFunction<void()> Action;
		bool bPrimary = false;
	};

	UTOLSessionSubsystem* Session() const { return UTOLSessionSubsystem::Get(WorldContext.Get()); }
	bool IsBusy() const { const UTOLSessionSubsystem* S = Session(); return !S || S->IsJoining(); }

	void SetTab(ETOLMultiplayerTab NewTab);
	TSharedRef<SWidget> BuildTabRow();
	TSharedRef<SWidget> BuildTab();
	TSharedRef<SWidget> BuildList(TSharedRef<SWidget> Toolbar, TSharedPtr<SWidget> Header);
	TSharedRef<SWidget> BuildHostForm();
	void RefreshList();
	void AddServerRows(UTOLSessionSubsystem& S);
	void AddFriendRows(UTOLSessionSubsystem& S);
	void AddPlayerRows(UTOLSessionSubsystem& S);
	void AddEmptyRow(const FText& Text);
	FString PlayersSignature() const;

	TSharedRef<SWidget> TextButton(const FText& Label, TFunction<void()> OnClick, bool bPrimary = false, float MinWidth = 160.f,
		TAttribute<bool> Enabled = true);
	TSharedRef<SWidget> TagText(const FText& Text);
	TSharedRef<SWidget> FieldLabel(const FText& Text);
	TSharedRef<SWidget> ColumnText(const FText& Text, float Width, bool bRight = false);

	void ShowDialog(const FText& Title, const FText& Body, TArray<FDialogButton> Buttons, TSharedPtr<SWidget> Extra = nullptr);
	void ShowPasswordDialog();
	void CloseDialog();
	void StartHost();
	EActiveTimerReturnType Poll(double, float);
	void OnListChanged() { if (Tab == ETOLMultiplayerTab::Servers || Tab == ETOLMultiplayerTab::Friends) RefreshList(); }

	TWeakObjectPtr<UObject> WorldContext;
	FSimpleDelegate OnClosed;
	ETOLMultiplayerTab Tab = ETOLMultiplayerTab::Servers;
	TArray<ETOLMultiplayerTab> Tabs;
	bool bInGame = false;
	bool bSearchedServers = false;
	bool bReadFriends = false;
	bool bTabShown = false;

	TSharedPtr<SBox> TabRowBox;
	TSharedPtr<SBox> ContentBox;
	TSharedPtr<SVerticalBox> ListBox;
	TSharedPtr<SBox> DialogBox;
	bool bDialogOpen = false;
	bool bPasswordDialog = false;
	bool bClosed = false;
	FText UnseenError;
	FText UnseenTitle;
	FString LastPlayers;

	// HOST GAME form
	FString HostName;
	FString HostPassword;
	int32 HostMax = 4;
	ETOLSessionVisibility HostVisibility = ETOLSessionVisibility::Public;
	bool bShowPassword = false;

	FString DialogPassword;
	TSharedPtr<SEditableTextBox> PasswordBox;
};

void STOLMultiplayerMenu::Construct(const FArguments& InArgs)
{
	WorldContext = InArgs._WorldContext;
	OnClosed = InArgs._OnClosed;
	const FStyles& Style = TOLMpStyle::Get();
	UTOLSessionSubsystem* S = Session();

	bInGame = InArgs._Tab == ETOLMultiplayerTab::Players || (S && S->IsInOnlineGame());
	Tabs = bInGame ? TArray<ETOLMultiplayerTab>{ETOLMultiplayerTab::Players, ETOLMultiplayerTab::Friends}
		: TArray<ETOLMultiplayerTab>{ETOLMultiplayerTab::Servers, ETOLMultiplayerTab::Friends, ETOLMultiplayerTab::Host};
	Tab = Tabs.Contains(InArgs._Tab) ? InArgs._Tab : Tabs[0];

	if (S)
	{
		const FTOLHostSettings Last = S->GetLastHostSettings();
		HostName = Last.ServerName;
		HostPassword = Last.Password;
		HostMax = Last.MaxPlayers;
		HostVisibility = Last.Visibility;
		if (S->TakeUnseenError(UnseenError, &UnseenTitle)) bSearchedServers = true; // keep the error on screen: no automatic search over it
		else if (!S->IsJoining()) S->ClearStatus();
		S->OnServersChanged.AddSP(this, &STOLMultiplayerMenu::OnListChanged);
		S->OnFriendsChanged.AddSP(this, &STOLMultiplayerMenu::OnListChanged);
	}

	TSharedRef<STOLMenuBackdrop> Backdrop = SNew(STOLMenuBackdrop);
	FTOLBackdropSettings Leaves;
	Leaves.ShadeColor = FLinearColor::Transparent;
	Leaves.ShadeWidth = 0.f;
	Leaves.VignetteStrength = 0.65f;
	Leaves.LeafCount = 14;
	Leaves.FallSpeed = 40.f;
	Leaves.LeafColors = {
		FLinearColor(0.86f, 0.42f, 0.10f, 0.55f), FLinearColor(0.95f, 0.66f, 0.18f, 0.5f),
		FLinearColor(0.62f, 0.20f, 0.06f, 0.55f), FLinearColor(0.50f, 0.58f, 0.16f, 0.45f)};
	Backdrop->SetSettings(Leaves);

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[ SNew(SImage).Image(&Style.White).ColorAndOpacity(FLinearColor(0.008f, 0.011f, 0.008f, 0.86f)) ]
		+ SOverlay::Slot()[ Backdrop ]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Fill).Padding(40.f, 46.f, 40.f, 40.f)
		[
			SNew(SBox).WidthOverride(1080.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(INVTEXT("TREE OF LEGENDS")).Font(Font("Bold", 15, 600)).ColorAndOpacity(Gold)
					.ShadowOffset(FVector2D(1.0, 2.0)).ShadowColorAndOpacity(Shadow)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)
				[
					SNew(STextBlock).Text(bInGame ? INVTEXT("PLAYERS") : INVTEXT("MULTIPLAYER")).Font(Font("Bold", 50, 120))
					.ColorAndOpacity(Cream).ShadowOffset(FVector2D(2.0, 4.0)).ShadowColorAndOpacity(Shadow)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f).HAlign(HAlign_Left)
				[
					SNew(SBox).WidthOverride(120.f).HeightOverride(4.f)[ SNew(SImage).Image(&Style.White).ColorAndOpacity(Gold) ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
				[
					SNew(STextBlock).Font(Font("Italic", 16)).ColorAndOpacity(Muted).AutoWrapText(true)
					.Text_Lambda([this]
					{
						const UTOLSessionSubsystem* Ses = Session();
						if (!Ses) return FText::GetEmpty();
						if (bInGame)
						{
							const FText Summary = Ses->GetCurrentGameSummary();
							return Summary.IsEmpty() ? INVTEXT("Single player game. Host from the main menu to play with friends.") : Summary;
						}
						const FString Platform = Ses->GetPlatformName();
						const FString Nick = Ses->GetLocalNickname();
						if (Platform == TEXT("STEAM"))
							return Nick.IsEmpty() ? INVTEXT("Online through Steam.") : FText::Format(INVTEXT("Signed in to Steam as {0}."), FText::FromString(Nick));
						if (Platform == TEXT("NULL"))
							return INVTEXT("Steam is not running: only games on your local network are shown. Start Steam and restart the game to play online.");
						return INVTEXT("Online play is not available.");
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)[ SAssignNew(TabRowBox, SBox) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 16.f)
				[
					SNew(SBox).HeightOverride(1.f)[ SNew(SImage).Image(&Style.White).ColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, 0.12f)) ]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)[ SAssignNew(ContentBox, SBox) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 12.f, 6.f, 0.f)
				[
					SNew(SBox).MinDesiredHeight(26.f)
					[
						SNew(STextBlock).Font(Font("Italic", 16)).AutoWrapText(true)
						.Text_Lambda([this] { const UTOLSessionSubsystem* Ses = Session(); return Ses ? Ses->GetStatus() : FText::GetEmpty(); })
						.ColorAndOpacity_Lambda([this]
						{
							const UTOLSessionSubsystem* Ses = Session();
							return FSlateColor(Ses && Ses->IsStatusError() ? Danger : Gold);
						})
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f).HAlign(HAlign_Left)
				[
					TextButton(INVTEXT("BACK"), [this] { RequestClose(); })
				]
			]
		]
		+ SOverlay::Slot()
		[
			SNew(SBox).Visibility_Lambda([this] { return bDialogOpen ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[ SNew(SImage).Image(&Style.White).ColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.55f)) ]
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(640.f)
					[
						SNew(SBorder).BorderImage(&Style.DialogPanel).Padding(FMargin(34.f, 28.f))[ SAssignNew(DialogBox, SBox) ]
					]
				]
			]
		]
	];
	SetTab(Tab);
	// Back from a game we lost (host left, kicked, connection lost): say what happened, with OK.
	if (!UnseenTitle.IsEmpty()) ShowDialog(UnseenTitle, UnseenError, {{INVTEXT("OK"), nullptr, true}});
	RegisterActiveTimer(0.25f, FWidgetActiveTimerDelegate::CreateSP(this, &STOLMultiplayerMenu::Poll));
}

EActiveTimerReturnType STOLMultiplayerMenu::Poll(double, float)
{
	UTOLSessionSubsystem* S = Session();
	if (!S || bClosed) return EActiveTimerReturnType::Continue;
	if (S->IsPasswordRequired() && !bDialogOpen) ShowPasswordDialog();
	if (Tab == ETOLMultiplayerTab::Players)
	{
		const FString Now = PlayersSignature();
		if (Now != LastPlayers) RefreshList();
	}
	return EActiveTimerReturnType::Continue;
}

void STOLMultiplayerMenu::SetTab(ETOLMultiplayerTab NewTab)
{
	Tab = NewTab;
	TabRowBox->SetContent(BuildTabRow());
	ContentBox->SetContent(BuildTab());
	UTOLSessionSubsystem* S = Session();
	if (!S) return;
	if (bTabShown && !S->IsJoining() && !S->IsStatusError()) S->ClearStatus(); // "Found 3 servers" doesn't belong on HOST GAME
	bTabShown = true;
	// First visit of a tab fetches its list; later visits keep the last result until REFRESH.
	if (Tab == ETOLMultiplayerTab::Servers && !bSearchedServers) { bSearchedServers = true; S->RefreshServers(); }
	if (Tab == ETOLMultiplayerTab::Friends && !bReadFriends) { bReadFriends = true; S->RefreshFriends(); }
}

TSharedRef<SWidget> STOLMultiplayerMenu::BuildTabRow()
{
	const FStyles& Style = TOLMpStyle::Get();
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const ETOLMultiplayerTab Each : Tabs)
	{
		const bool bSelected = Each == Tab;
		TSharedPtr<SButton> Button;
		SAssignNew(Button, SButton).ButtonStyle(&Style.Tab).ContentPadding(FMargin(20.f, 10.f, 20.f, 0.f))
			.OnClicked_Lambda([this, Each] { if (Each != Tab && !bDialogOpen) SetTab(Each); return FReply::Handled(); });
		TWeakPtr<SButton> Weak = Button;
		Button->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(STextBlock).Text(TabLabel(Each)).Font(Font("Bold", 18, 160))
				.ColorAndOpacity_Lambda([Weak, bSelected]
				{
					const TSharedPtr<SButton> Pinned = Weak.Pin();
					if (bSelected) return FSlateColor(Gold);
					return FSlateColor(Pinned && Pinned->IsHovered() ? Cream : Muted);
				})
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
			[
				SNew(SBox).HeightOverride(3.f)
				[
					SNew(SImage).Image(&Style.White).ColorAndOpacity(bSelected ? Gold : FLinearColor::Transparent)
				]
			]);
		Row->AddSlot().AutoWidth().Padding(0.f, 0.f, 6.f, 0.f)[ Button.ToSharedRef() ];
	}
	return Row;
}

TSharedRef<SWidget> STOLMultiplayerMenu::BuildTab()
{
	ListBox.Reset();
	switch (Tab)
	{
	case ETOLMultiplayerTab::Host:
		return BuildHostForm();

	case ETOLMultiplayerTab::Friends:
	{
		TSharedRef<SHorizontalBox> Toolbar = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Font(Font("Regular", 16)).ColorAndOpacity(Muted).AutoWrapText(true)
				.Text(bInGame ? INVTEXT("Invite Steam friends into this game. Invited friends don't need the password.")
					: INVTEXT("Friends who play Tree of Legends right now can be joined directly."))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
			[
				TextButton(INVTEXT("REFRESH"), [this] { if (UTOLSessionSubsystem* S = Session()) S->RefreshFriends(); }, false, 150.f,
					TAttribute<bool>::CreateLambda([this] { const UTOLSessionSubsystem* S = Session(); return S && !S->IsReadingFriends(); }))
			];
		if (bInGame)
			Toolbar->AddSlot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
			[
				TextButton(INVTEXT("STEAM OVERLAY"), [this] { if (UTOLSessionSubsystem* S = Session()) S->ShowInviteOverlay(); }, false, 190.f)
			];
		TSharedRef<SWidget> List = BuildList(Toolbar, nullptr);
		RefreshList();
		return List;
	}

	case ETOLMultiplayerTab::Players:
	{
		TSharedRef<SWidget> Toolbar = SNew(STextBlock).Font(Font("Regular", 16)).ColorAndOpacity(Muted).AutoWrapText(true)
			.Text_Lambda([this]
			{
				const UTOLSessionSubsystem* S = Session();
				return S && S->IsHosting() ? INVTEXT("You are the host. Invite friends from the Friends tab, or remove a player.")
					: INVTEXT("Players in this game.");
			});
		TSharedRef<SHorizontalBox> Header = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)[ ColumnText(INVTEXT("PLAYER"), 0.f) ]
			+ SHorizontalBox::Slot().AutoWidth()[ ColumnText(INVTEXT("PING"), 110.f, true) ]
			+ SHorizontalBox::Slot().AutoWidth()[ SNew(SBox).WidthOverride(150.f) ];
		TSharedRef<SWidget> List = BuildList(Toolbar, Header);
		RefreshList();
		return List;
	}

	default:
	{
		TSharedRef<SHorizontalBox> Toolbar = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Font(Font("Regular", 16)).ColorAndOpacity(Muted).AutoWrapText(true)
				.Text(INVTEXT("Public games of other players. Games marked PASSWORD ask for it when you join."))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
			[
				TextButton(INVTEXT("REFRESH"), [this] { if (UTOLSessionSubsystem* S = Session()) S->RefreshServers(); }, false, 150.f,
					TAttribute<bool>::CreateLambda([this] { const UTOLSessionSubsystem* S = Session(); return S && !S->IsSearchingServers(); }))
			];
		TSharedRef<SHorizontalBox> Header = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)[ ColumnText(INVTEXT("SERVER"), 0.f) ]
			+ SHorizontalBox::Slot().AutoWidth()[ ColumnText(INVTEXT("PLAYERS"), 120.f, true) ]
			+ SHorizontalBox::Slot().AutoWidth()[ ColumnText(INVTEXT("PING"), 100.f, true) ]
			+ SHorizontalBox::Slot().AutoWidth()[ SNew(SBox).WidthOverride(150.f) ];
		TSharedRef<SWidget> List = BuildList(Toolbar, Header);
		RefreshList();
		return List;
	}
	}
}

TSharedRef<SWidget> STOLMultiplayerMenu::BuildList(TSharedRef<SWidget> Toolbar, TSharedPtr<SWidget> Header)
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)[ Toolbar ];
	if (Header.IsValid())
		Box->AddSlot().AutoHeight().Padding(22.f, 0.f, 22.f, 8.f)[ Header.ToSharedRef() ];
	Box->AddSlot().FillHeight(1.f)
	[
		SNew(SScrollBox) + SScrollBox::Slot()[ SAssignNew(ListBox, SVerticalBox) ]
	];
	return Box;
}

void STOLMultiplayerMenu::RefreshList()
{
	if (!ListBox.IsValid()) return;
	ListBox->ClearChildren();
	UTOLSessionSubsystem* S = Session();
	if (!S) { AddEmptyRow(INVTEXT("Online play is not available.")); return; }
	switch (Tab)
	{
	case ETOLMultiplayerTab::Servers: AddServerRows(*S); break;
	case ETOLMultiplayerTab::Friends: AddFriendRows(*S); break;
	case ETOLMultiplayerTab::Players: AddPlayerRows(*S); break;
	default: break;
	}
}

void STOLMultiplayerMenu::AddEmptyRow(const FText& Text)
{
	ListBox->AddSlot().AutoHeight().Padding(22.f, 26.f)
	[
		SNew(STextBlock).Text(Text).Font(Font("Italic", 18)).ColorAndOpacity(Faint).AutoWrapText(true).Justification(ETextJustify::Center)
	];
}

void STOLMultiplayerMenu::AddServerRows(UTOLSessionSubsystem& S)
{
	const FStyles& Style = TOLMpStyle::Get();
	if (S.IsSearchingServers()) { AddEmptyRow(INVTEXT("Searching for servers...")); return; }
	if (S.GetServers().Num() == 0) { AddEmptyRow(INVTEXT("No servers found. Press REFRESH, or join a friend from the Friends tab.")); return; }
	for (const FTOLServerEntry& Server : S.GetServers())
	{
		const int32 Index = Server.ResultIndex;
		const bool bFull = Server.MaxPlayers > 0 && Server.Players >= Server.MaxPlayers;
		TSharedRef<SHorizontalBox> NameLine = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(Server.Name)).Font(Font("Bold", 19)).ColorAndOpacity(Cream)
			];
		if (Server.bPassword) NameLine->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(12.f, 0.f, 0.f, 0.f)[ TagText(INVTEXT("PASSWORD")) ];
		ListBox->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)
		[
			SNew(SBorder).BorderImage(&Style.Row).Padding(FMargin(22.f, 14.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ NameLine ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)
					[
						SNew(STextBlock).Font(Font("Regular", 15)).ColorAndOpacity(Muted)
						.Text(FText::Format(INVTEXT("Host: {0}"), FText::FromString(Server.Host)))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					ColumnText(FText::Format(INVTEXT("{0} / {1}"), Server.Players, Server.MaxPlayers), 120.f, true)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					ColumnText(Server.PingMs >= 0 ? FText::Format(INVTEXT("{0} ms"), Server.PingMs) : INVTEXT("-"), 100.f, true)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(20.f, 0.f, 0.f, 0.f)
				[
					TextButton(bFull ? INVTEXT("FULL") : INVTEXT("JOIN"), [this, Index] { if (UTOLSessionSubsystem* Ses = Session()) Ses->JoinServer(Index); },
						!bFull, 130.f, TAttribute<bool>::CreateLambda([this, bFull] { return !bFull && !IsBusy(); }))
				]
			]
		];
	}
}

void STOLMultiplayerMenu::AddFriendRows(UTOLSessionSubsystem& S)
{
	const FStyles& Style = TOLMpStyle::Get();
	if (S.IsReadingFriends() && S.GetFriends().Num() == 0) { AddEmptyRow(INVTEXT("Reading your Steam friends...")); return; }
	if (S.GetFriends().Num() == 0) { AddEmptyRow(INVTEXT("No Steam friends to show.")); return; }
	const bool bCanInvite = bInGame && S.IsInOnlineGame();
	for (const FTOLFriendEntry& Friend : S.GetFriends())
	{
		const FLinearColor DotColor = Friend.bPlayingThisGame ? Gold : Friend.bOnline ? Online : Faint;
		TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
		if (!bInGame && Friend.bJoinable)
		{
			const FTOLFriendEntry Copy = Friend;
			Buttons->AddSlot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
			[
				TextButton(INVTEXT("JOIN"), [this, Copy] { if (UTOLSessionSubsystem* Ses = Session()) Ses->JoinFriend(Copy); }, true, 130.f,
					TAttribute<bool>::CreateLambda([this] { return !IsBusy(); }))
			];
		}
		if (bCanInvite && Friend.bOnline && !Friend.bInMyGame)
		{
			const FTOLFriendEntry Copy = Friend;
			Buttons->AddSlot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
			[
				TextButton(INVTEXT("INVITE"), [this, Copy] { if (UTOLSessionSubsystem* Ses = Session()) Ses->InviteFriend(Copy); }, false, 130.f)
			];
		}
		ListBox->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
		[
			SNew(SBorder).BorderImage(&Style.Row).Padding(FMargin(22.f, 12.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 16.f, 0.f)
				[
					SNew(SBox).WidthOverride(10.f).HeightOverride(10.f)[ SNew(SImage).Image(&Style.Dot).ColorAndOpacity(DotColor) ]
				]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Text(FText::FromString(Friend.Name)).Font(Font("Bold", 18))
						.ColorAndOpacity(Friend.bOnline ? Cream : Muted)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 3.f, 0.f, 0.f)
					[
						SNew(STextBlock).Text(FText::FromString(Friend.Status)).Font(Font("Regular", 14))
						.ColorAndOpacity(Friend.bPlayingThisGame ? Gold : Muted)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Buttons ]
			]
		];
	}
}

FString STOLMultiplayerMenu::PlayersSignature() const
{
	const UTOLSessionSubsystem* S = Session();
	FString Out;
	if (S)
		for (const FTOLPlayerEntry& Player : S->GetPlayers())
			Out += FString::Printf(TEXT("%s|%d|%d;"), *Player.Name, Player.bHost ? 1 : 0, Player.PingMs / 10);
	return Out;
}

void STOLMultiplayerMenu::AddPlayerRows(UTOLSessionSubsystem& S)
{
	const FStyles& Style = TOLMpStyle::Get();
	LastPlayers = PlayersSignature();
	const TArray<FTOLPlayerEntry> Players = S.GetPlayers();
	if (Players.Num() == 0) { AddEmptyRow(INVTEXT("No players.")); return; }
	const bool bHosting = S.IsHosting();
	for (const FTOLPlayerEntry& Player : Players)
	{
		TSharedRef<SHorizontalBox> NameLine = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(Player.Name)).Font(Font("Bold", 19)).ColorAndOpacity(Cream)
			];
		if (Player.bHost) NameLine->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(12.f, 0.f, 0.f, 0.f)[ TagText(INVTEXT("HOST")) ];
		if (Player.bLocal) NameLine->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 0.f, 0.f)[ TagText(INVTEXT("YOU")) ];

		TSharedRef<SWidget> Action = SNew(SBox).WidthOverride(130.f);
		if (bHosting && !Player.bLocal && !Player.bHost)
		{
			const FTOLPlayerEntry Copy = Player;
			Action = TextButton(INVTEXT("KICK"), [this, Copy]
			{
				ShowDialog(FText::Format(INVTEXT("Remove {0}?"), FText::FromString(Copy.Name)),
					INVTEXT("They are sent back to the main menu. They can join again unless the game has a password."),
					{{INVTEXT("CANCEL"), nullptr}, {INVTEXT("REMOVE"), [this, Copy]
					{
						if (UTOLSessionSubsystem* Ses = Session()) Ses->KickPlayer(Copy);
						RefreshList();
					}, true}});
			}, false, 130.f);
		}
		ListBox->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
		[
			SNew(SBorder).BorderImage(&Style.Row).Padding(FMargin(22.f, 14.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ NameLine ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					ColumnText(Player.bHost && bHosting ? INVTEXT("-") : FText::Format(INVTEXT("{0} ms"), Player.PingMs), 110.f, true)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(20.f, 0.f, 0.f, 0.f)[ Action ]
			]
		];
	}
}

TSharedRef<SWidget> STOLMultiplayerMenu::BuildHostForm()
{
	const FStyles& Style = TOLMpStyle::Get();

	TSharedRef<SHorizontalBox> VisibilityRow = SNew(SHorizontalBox);
	for (const ETOLSessionVisibility Each : {ETOLSessionVisibility::Public, ETOLSessionVisibility::FriendsOnly, ETOLSessionVisibility::InviteOnly})
		VisibilityRow->AddSlot().AutoWidth().Padding(0.f, 0.f, 10.f, 0.f)
		[
			TextButton(VisibilityLabel(Each), [this, Each] { HostVisibility = Each; ContentBox->SetContent(BuildHostForm()); },
				Each == HostVisibility, 150.f)
		];

	return SNew(SBorder).BorderImage(&Style.Panel).Padding(FMargin(34.f, 26.f))
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ FieldLabel(INVTEXT("SERVER NAME")) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(SBox).WidthOverride(560.f).HAlign(HAlign_Left)
			[
				SNew(SBox).WidthOverride(560.f)
				[
					SNew(SEditableTextBox).Style(&Style.Input).Text(FText::FromString(HostName))
					.HintText(INVTEXT("Name shown in the server list"))
					.OnTextChanged_Lambda([this](const FText& Text) { HostName = Text.ToString().Left(32); })
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)[ FieldLabel(INVTEXT("MAX PLAYERS")) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				TextButton(INVTEXT("-"), [this] { HostMax = FMath::Max(1, HostMax - 1); }, false, 60.f,
					TAttribute<bool>::CreateLambda([this] { return HostMax > 1; }))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(90.f).HAlign(HAlign_Center)
				[
					SNew(STextBlock).Font(Font("Bold", 24)).ColorAndOpacity(Cream).Text_Lambda([this] { return FText::AsNumber(HostMax); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				TextButton(INVTEXT("+"), [this] { HostMax = FMath::Min(8, HostMax + 1); }, false, 60.f,
					TAttribute<bool>::CreateLambda([this] { return HostMax < 8; }))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(18.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock).Font(Font("Regular", 15)).ColorAndOpacity(Muted).Text(INVTEXT("including you"))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)[ FieldLabel(INVTEXT("VISIBILITY")) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)[ VisibilityRow ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(STextBlock).Font(Font("Regular", 15)).ColorAndOpacity(Muted).AutoWrapText(true).Text(VisibilityHelp(HostVisibility))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)[ FieldLabel(INVTEXT("PASSWORD")) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(400.f)
				[
					SNew(SEditableTextBox).Style(&Style.Input).Text(FText::FromString(HostPassword))
					.HintText(INVTEXT("Empty = anyone can join"))
					.IsPassword_Lambda([this] { return !bShowPassword; })
					.OnTextChanged_Lambda([this](const FText& Text) { HostPassword = Text.ToString().Left(32); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
			[
				TextButton(INVTEXT("SHOW"), [this] { bShowPassword = !bShowPassword; }, false, 110.f)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(STextBlock).Font(Font("Regular", 15)).ColorAndOpacity(Muted).AutoWrapText(true)
			.Text(INVTEXT("Friends you invite don't need the password. It is not saved when the game closes."))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 28.f, 0.f, 0.f).HAlign(HAlign_Right)
		[
			TextButton(INVTEXT("START GAME"), [this] { StartHost(); }, true, 220.f,
				TAttribute<bool>::CreateLambda([this] { return !IsBusy(); }))
		]
	];
}

void STOLMultiplayerMenu::StartHost()
{
	UTOLSessionSubsystem* S = Session();
	if (!S || IsBusy()) return;
	FTOLHostSettings Settings;
	Settings.ServerName = HostName;
	Settings.MaxPlayers = HostMax;
	Settings.Visibility = HostVisibility;
	Settings.Password = HostPassword;
	S->HostGame(Settings);
}

TSharedRef<SWidget> STOLMultiplayerMenu::TextButton(const FText& Label, TFunction<void()> OnClick, bool bPrimary, float MinWidth, TAttribute<bool> Enabled)
{
	const FStyles& Style = TOLMpStyle::Get();
	TSharedPtr<SButton> Button;
	SAssignNew(Button, SButton).ButtonStyle(bPrimary ? &Style.Primary : &Style.Secondary)
		.HAlign(HAlign_Center).VAlign(VAlign_Center).ContentPadding(FMargin(22.f, 11.f)).IsEnabled(Enabled)
		.OnClicked_Lambda([OnClick] { if (OnClick) OnClick(); return FReply::Handled(); });
	TWeakPtr<SButton> Weak = Button;
	Button->SetContent(
		SNew(SBox).MinDesiredWidth(FMath::Max(MinWidth - 44.f, 0.f)).HAlign(HAlign_Center)
		[
			SNew(STextBlock).Text(Label).Font(Font("Bold", 16, 140)).Justification(ETextJustify::Center)
			.ColorAndOpacity_Lambda([Weak, bPrimary]
			{
				const TSharedPtr<SButton> Pinned = Weak.Pin();
				if (!Pinned || !Pinned->IsEnabled()) return FSlateColor(Faint);
				if (bPrimary) return FSlateColor(Ink);
				return FSlateColor(Pinned->IsHovered() ? Gold : Cream);
			})
		]);
	return Button.ToSharedRef();
}

TSharedRef<SWidget> STOLMultiplayerMenu::TagText(const FText& Text)
{
	return SNew(SBorder).BorderImage(&TOLMpStyle::Get().Tag).Padding(FMargin(8.f, 2.f))
	[
		SNew(STextBlock).Text(Text).Font(Font("Bold", 11, 300)).ColorAndOpacity(Gold)
	];
}

TSharedRef<SWidget> STOLMultiplayerMenu::FieldLabel(const FText& Text)
{
	return SNew(STextBlock).Text(Text).Font(Font("Bold", 14, 400)).ColorAndOpacity(Gold);
}

TSharedRef<SWidget> STOLMultiplayerMenu::ColumnText(const FText& Text, float Width, bool bRight)
{
	TSharedRef<STextBlock> Block = SNew(STextBlock).Text(Text).Font(Font("Bold", 14, 300)).ColorAndOpacity(Muted)
		.Justification(bRight ? ETextJustify::Right : ETextJustify::Left);
	if (Width <= 0.f) return Block;
	return SNew(SBox).WidthOverride(Width)[ Block ];
}

void STOLMultiplayerMenu::ShowDialog(const FText& Title, const FText& Body, TArray<FDialogButton> Buttons, TSharedPtr<SWidget> Extra)
{
	TSharedRef<SHorizontalBox> ButtonRow = SNew(SHorizontalBox);
	for (const FDialogButton& Button : Buttons)
	{
		TFunction<void()> Action = Button.Action;
		ButtonRow->AddSlot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
		[
			TextButton(Button.Label, [this, Action]
			{
				const TFunction<void()> Run = Action;
				CloseDialog();
				if (Run) Run();
			}, Button.bPrimary, 140.f)
		];
	}
	TSharedRef<SVerticalBox> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ SNew(STextBlock).Text(Title).Font(Font("Bold", 24, 100)).ColorAndOpacity(Gold) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
		[
			SNew(STextBlock).Text(Body).Font(Font("Regular", 18)).ColorAndOpacity(Cream).AutoWrapText(true)
		];
	if (Extra.IsValid()) Content->AddSlot().AutoHeight().Padding(0.f, 18.f, 0.f, 0.f)[ Extra.ToSharedRef() ];
	Content->AddSlot().AutoHeight().Padding(0.f, 28.f, 0.f, 0.f).HAlign(HAlign_Right)[ ButtonRow ];
	DialogBox->SetContent(Content);
	bDialogOpen = true;
	bPasswordDialog = false;
}

void STOLMultiplayerMenu::ShowPasswordDialog()
{
	UTOLSessionSubsystem* S = Session();
	if (!S) return;
	const FStyles& Style = TOLMpStyle::Get();
	DialogPassword.Reset();
	const FText Error = S->IsStatusError() ? S->GetStatus() : FText::GetEmpty();

	TSharedRef<SVerticalBox> Extra = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SAssignNew(PasswordBox, SEditableTextBox).Style(&Style.Input).IsPassword(true).HintText(INVTEXT("Password"))
			.OnTextChanged_Lambda([this](const FText& Text) { DialogPassword = Text.ToString(); })
			.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type Commit)
			{
				if (Commit != ETextCommit::OnEnter || !bPasswordDialog) return;
				DialogPassword = Text.ToString();
				CloseDialog();
				if (UTOLSessionSubsystem* Ses = Session()) Ses->SubmitPassword(DialogPassword);
			})
		];
	if (!Error.IsEmpty())
		Extra->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)[ SNew(STextBlock).Text(Error).Font(Font("Italic", 16)).ColorAndOpacity(Danger) ];

	ShowDialog(INVTEXT("Password required"),
		FText::Format(INVTEXT("\"{0}\" is protected. Ask the host for the password."), FText::FromString(S->GetPendingServerName())),
		{{INVTEXT("CANCEL"), [this] { if (UTOLSessionSubsystem* Ses = Session()) Ses->CancelPendingJoin(); }},
		 {INVTEXT("JOIN"), [this] { if (UTOLSessionSubsystem* Ses = Session()) Ses->SubmitPassword(DialogPassword); }, true}},
		Extra);
	bPasswordDialog = true;
	if (FSlateApplication::IsInitialized() && PasswordBox.IsValid())
		FSlateApplication::Get().SetAllUserFocus(PasswordBox, EFocusCause::SetDirectly);
}

void STOLMultiplayerMenu::CloseDialog()
{
	const bool bWasOpen = bDialogOpen;
	bDialogOpen = false;
	bPasswordDialog = false;
	PasswordBox.Reset();
	if (bWasOpen && FSlateApplication::IsInitialized())
		FSlateApplication::Get().SetAllUserFocus(SharedThis(this), EFocusCause::SetDirectly);
}

FReply STOLMultiplayerMenu::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right)
	{
		if (bDialogOpen)
		{
			const bool bWasPassword = bPasswordDialog;
			CloseDialog();
			if (bWasPassword)
				if (UTOLSessionSubsystem* S = Session()) S->CancelPendingJoin();
		}
		else RequestClose();
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(Geometry, Event);
}

void STOLMultiplayerMenu::RequestClose()
{
	if (bClosed) return;
	bClosed = true;
	if (UTOLSessionSubsystem* S = Session())
		if (S->IsPasswordRequired()) S->CancelPendingJoin();
	OnClosed.ExecuteIfBound();
}

// ---------------------------------------------------------------------------------------------------------------
// UMG wrapper

TSharedRef<SWidget> UTOLMultiplayerMenuWidget::RebuildWidget()
{
	Menu = SNew(STOLMultiplayerMenu).Tab(Tab).WorldContext(TWeakObjectPtr<UObject>(this))
		.OnClosed(FSimpleDelegate::CreateUObject(this, &UTOLMultiplayerMenuWidget::HandleMenuClosed));
	return Menu.ToSharedRef();
}

void UTOLMultiplayerMenuWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Menu.Reset();
}

void UTOLMultiplayerMenuWidget::RequestClose()
{
	if (Menu.IsValid()) Menu->RequestClose();
	else HandleMenuClosed();
}

void UTOLMultiplayerMenuWidget::HandleMenuClosed()
{
	RemoveFromParent();
	RestoreOwnerItems();
	if (UUserWidget* Owner = OwnerMenu.Get()) Owner->SetKeyboardFocus();
	OnClosed.Broadcast();
}

void UTOLMultiplayerMenuWidget::HideOwnerItems()
{
	const UTOLMainMenuWidget* Owner = Cast<UTOLMainMenuWidget>(OwnerMenu.Get());
	if (!Owner || !Owner->WidgetTree) return;
	TArray<FName> Names = Owner->HeaderNames;
	Names.Append(Owner->FooterNames);
	Names.Add(Owner->ButtonPanelName);
	for (const FName& Name : Names)
		if (UWidget* Widget = Owner->WidgetTree->FindWidget(Name))
			if (!HiddenItems.Contains(Widget))
			{
				HiddenItems.Add(Widget, Widget->GetVisibility());
				Widget->SetVisibility(ESlateVisibility::Hidden);
			}
}

void UTOLMultiplayerMenuWidget::RestoreOwnerItems()
{
	for (const TPair<TWeakObjectPtr<UWidget>, ESlateVisibility>& Entry : HiddenItems)
		if (UWidget* Widget = Entry.Key.Get()) Widget->SetVisibility(Entry.Value);
	HiddenItems.Reset();
}

UTOLMultiplayerMenuWidget* UTOLMultiplayerMenuWidget::OpenMultiplayerMenu(UObject* WorldContextObject, ETOLMultiplayerTab InTab, UUserWidget* HideWhileOpen, int32 ZOrder)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World) return nullptr;
	UTOLMultiplayerMenuWidget* Widget = nullptr;
	if (APlayerController* Controller = World->GetFirstPlayerController())
		Widget = CreateWidget<UTOLMultiplayerMenuWidget>(Controller, StaticClass());
	else
		Widget = CreateWidget<UTOLMultiplayerMenuWidget>(World, StaticClass());
	if (!Widget) return nullptr;
	Widget->Tab = InTab;
	Widget->OwnerMenu = HideWhileOpen;
	Widget->AddToViewport(ZOrder);
	Widget->HideOwnerItems();
	if (Widget->Menu.IsValid() && FSlateApplication::IsInitialized())
		FSlateApplication::Get().SetAllUserFocus(Widget->Menu, EFocusCause::SetDirectly);
	return Widget;
}

// ---------------------------------------------------------------------------------------------------------------
// Menu buttons

const FName UTOLMultiplayerMenuButtons::HostButtonName(TEXT("B_Host"));
const FName UTOLMultiplayerMenuButtons::JoinButtonName(TEXT("B_Join"));
const FName UTOLMultiplayerMenuButtons::PlayersButtonName(TEXT("B_Players"));

void UTOLMultiplayerMenuButtons::BindTo(UUserWidget* Menu)
{
	if (!Menu || Menu->IsDesignTime() || !Menu->WidgetTree) return;
	UButton* Host = Cast<UButton>(Menu->WidgetTree->FindWidget(HostButtonName));
	UButton* Join = Cast<UButton>(Menu->WidgetTree->FindWidget(JoinButtonName));
	UButton* Players = Cast<UButton>(Menu->WidgetTree->FindWidget(PlayersButtonName));
	if (!Host && !Join && !Players) return;

	UTOLMultiplayerMenuButtons& Handler = Menu->GetOrAddExtension<UTOLMultiplayerMenuButtons>();
	// Clear: the Blueprint's old Host/Join click events (create session / join the first result) would run too.
	if (Host) { Host->OnClicked.Clear(); Host->OnClicked.AddUniqueDynamic(&Handler, &UTOLMultiplayerMenuButtons::HandleHost); }
	if (Join) { Join->OnClicked.Clear(); Join->OnClicked.AddUniqueDynamic(&Handler, &UTOLMultiplayerMenuButtons::HandleJoin); }
	if (Players) { Players->OnClicked.Clear(); Players->OnClicked.AddUniqueDynamic(&Handler, &UTOLMultiplayerMenuButtons::HandlePlayers); }

	// Back on the main menu after a failed join / kick / lost host: show what happened (and the password prompt).
	const UTOLSessionSubsystem* Session = UTOLSessionSubsystem::Get(Menu);
	UWorld* World = Menu->GetWorld();
	if (Host && Join && Session && World && (Session->HasUnseenError() || Session->IsPasswordRequired()))
	{
		TWeakObjectPtr<UUserWidget> WeakMenu(Menu);
		World->GetTimerManager().SetTimerForNextTick([WeakMenu]
		{
			if (UUserWidget* M = WeakMenu.Get())
				if (M->IsInViewport()) UTOLMultiplayerMenuWidget::OpenMultiplayerMenu(M, ETOLMultiplayerTab::Servers, M);
		});
	}
}

void UTOLMultiplayerMenuButtons::HandleHost()
{
	if (UUserWidget* Menu = GetUserWidget()) UTOLMultiplayerMenuWidget::OpenMultiplayerMenu(Menu, ETOLMultiplayerTab::Host, Menu);
}

void UTOLMultiplayerMenuButtons::HandleJoin()
{
	// Main menu (has B_Host): server browser. Pause menu: the players of this game + inviting friends.
	UUserWidget* Menu = GetUserWidget();
	if (!Menu) return;
	const bool bMainMenu = Menu->WidgetTree && Menu->WidgetTree->FindWidget(HostButtonName);
	UTOLMultiplayerMenuWidget::OpenMultiplayerMenu(Menu, bMainMenu ? ETOLMultiplayerTab::Servers : ETOLMultiplayerTab::Players, Menu);
}

void UTOLMultiplayerMenuButtons::HandlePlayers()
{
	if (UUserWidget* Menu = GetUserWidget()) UTOLMultiplayerMenuWidget::OpenMultiplayerMenu(Menu, ETOLMultiplayerTab::Players, Menu);
}
