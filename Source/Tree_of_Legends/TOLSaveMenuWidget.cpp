#include "TOLSaveMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Widget.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "TOLMainMenuWidget.h"
#include "TOLMenuBackdropSlate.h"
#include "TOLSaveSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Text/STextBlock.h"

namespace TOLSaveStyle
{
	// Same palette as the settings menu.
	const FLinearColor Gold(1.f, 0.7f, 0.26f, 1.f);
	const FLinearColor Cream(0.97f, 0.93f, 0.84f, 1.f);
	const FLinearColor Muted(0.74f, 0.71f, 0.64f, 1.f);
	const FLinearColor Faint(0.45f, 0.43f, 0.39f, 1.f);
	const FLinearColor Ink(0.07f, 0.05f, 0.02f, 1.f);
	const FLinearColor Shadow(0.f, 0.f, 0.f, 0.6f);
	const FLinearColor Danger(0.95f, 0.42f, 0.32f, 1.f);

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
		FSlateNoResource None;
		FSlateRoundedBoxBrush DialogPanel = Rounded(FLinearColor(0.03f, 0.035f, 0.028f, 0.98f), 12.f, FLinearColor(1.f, 0.7f, 0.26f, 0.55f), 1.5f);
		FButtonStyle Card;
		FButtonStyle Secondary;
		FButtonStyle Primary;

		FStyles()
		{
			Card = MakeButtonStyle(
				Rounded(FLinearColor(0.f, 0.f, 0.f, 0.36f), 10.f, FLinearColor(1.f, 1.f, 1.f, 0.1f), 1.f),
				Rounded(FLinearColor(1.f, 0.7f, 0.26f, 0.1f), 10.f, FLinearColor(1.f, 0.7f, 0.26f, 0.85f), 1.5f),
				Rounded(FLinearColor(1.f, 0.7f, 0.26f, 0.2f), 10.f, FLinearColor(1.f, 0.7f, 0.26f, 1.f), 1.5f),
				Rounded(FLinearColor(0.f, 0.f, 0.f, 0.22f), 10.f, FLinearColor(1.f, 1.f, 1.f, 0.05f), 1.f));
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
		}
	};

	const FStyles& Get()
	{
		static FStyles Styles;
		return Styles;
	}

	FText PlayTime(double Seconds)
	{
		const int64 Minutes = FMath::Max<int64>(0, int64(Seconds / 60.0));
		return FText::Format(INVTEXT("{0} h {1} min"), FText::AsNumber(Minutes / 60), FText::AsNumber(Minutes % 60));
	}

	FText SlotTitle(int32 Slot) { return FText::Format(INVTEXT("SLOT {0}"), FText::AsNumber(Slot + 1)); }
}

using namespace TOLSaveStyle;

class STOLSaveMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STOLSaveMenu) {}
		SLATE_ARGUMENT(ETOLSaveMenuMode, Mode)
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

	UTOLSaveSubsystem* Saves() const { return UTOLSaveSubsystem::Get(WorldContext.Get()); }
	bool IsBusy() const { const UTOLSaveSubsystem* S = Saves(); return !S || S->IsLoading(); }
	void RefreshSlots();
	TSharedRef<SWidget> BuildSlot(int32 Slot, const FTOLSaveSlotInfo& Info, bool bLatest);
	TSharedRef<SWidget> TextButton(const FText& Label, TFunction<void()> OnClick, bool bPrimary = false, float MinWidth = 160.f);
	void OnSlotClicked(int32 Slot);
	void SaveNow(int32 Slot);
	void LoadNow(int32 Slot);
	void AskDelete(int32 Slot);
	void ShowDialog(const FText& Title, const FText& Body, TArray<FDialogButton> Buttons);
	void CloseDialog();

	ETOLSaveMenuMode Mode = ETOLSaveMenuMode::Load;
	TWeakObjectPtr<UObject> WorldContext;
	FSimpleDelegate OnClosed;
	TSharedPtr<SVerticalBox> SlotList;
	TSharedPtr<SBox> DialogBox;
	bool bDialogOpen = false;
	FText Status;
	bool bStatusError = false;
	bool bClosed = false;
};

void STOLSaveMenu::Construct(const FArguments& InArgs)
{
	Mode = InArgs._Mode;
	WorldContext = InArgs._WorldContext;
	OnClosed = InArgs._OnClosed;
	const FStyles& Style = TOLSaveStyle::Get();
	const bool bSave = Mode == ETOLSaveMenuMode::Save;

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

	// Explains up front why saving is off (main menu, client of another player's game).
	if (bSave)
		if (const UTOLSaveSubsystem* S = Saves())
		{
			FText Reason;
			if (!S->CanSaveNow(Reason)) { Status = Reason; bStatusError = true; }
		}

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[ SNew(SImage).Image(&Style.White).ColorAndOpacity(FLinearColor(0.008f, 0.011f, 0.008f, 0.86f)) ]
		+ SOverlay::Slot()[ Backdrop ]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Fill).Padding(40.f, 46.f, 40.f, 40.f)
		[
			SNew(SBox).WidthOverride(980.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(INVTEXT("TREE OF LEGENDS")).Font(Font("Bold", 15, 600)).ColorAndOpacity(Gold)
					.ShadowOffset(FVector2D(1.0, 2.0)).ShadowColorAndOpacity(Shadow)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)
				[
					SNew(STextBlock).Text(bSave ? INVTEXT("SAVE GAME") : INVTEXT("LOAD GAME")).Font(Font("Bold", 50, 120))
					.ColorAndOpacity(Cream).ShadowOffset(FVector2D(2.0, 4.0)).ShadowColorAndOpacity(Shadow)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f).HAlign(HAlign_Left)
				[
					SNew(SBox).WidthOverride(120.f).HeightOverride(4.f)[ SNew(SImage).Image(&Style.White).ColorAndOpacity(Gold) ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
				[
					SNew(STextBlock).Font(Font("Italic", 16)).ColorAndOpacity(Muted).AutoWrapText(true)
					.Text(bSave
						? INVTEXT("Pick a slot to save your position, coins, health, stamina and axe. Cut trees are not saved.")
						: INVTEXT("Pick a save to continue from. The forest starts fresh; your player, coins and axe come back."))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 26.f, 0.f, 0.f)[ SAssignNew(SlotList, SVerticalBox) ]
				+ SVerticalBox::Slot().FillHeight(1.f)[ SNew(SSpacer) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 12.f, 6.f, 0.f)
				[
					SNew(SBox).MinDesiredHeight(26.f)
					[
						SNew(STextBlock).Font(Font("Italic", 16)).AutoWrapText(true)
						.Text_Lambda([this] { return Status; })
						.ColorAndOpacity_Lambda([this] { return FSlateColor(bStatusError ? Danger : Gold); })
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
						SNew(SBorder).BorderImage(&Style.DialogPanel).Padding(FMargin(34.f, 28.f))
						[
							SAssignNew(DialogBox, SBox)
						]
					]
				]
			]
		]
	];
	RefreshSlots();
}

void STOLSaveMenu::RefreshSlots()
{
	SlotList->ClearChildren();
	const UTOLSaveSubsystem* S = Saves();
	const int32 Latest = S ? S->GetLatestSlot() : -1;
	for (int32 Slot = 0; Slot < UTOLSaveSubsystem::NumSlots; ++Slot)
	{
		const FTOLSaveSlotInfo Info = S ? S->GetSlotInfo(Slot) : FTOLSaveSlotInfo();
		SlotList->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)[ BuildSlot(Slot, Info, Slot == Latest) ];
	}
}

TSharedRef<SWidget> STOLSaveMenu::BuildSlot(int32 Slot, const FTOLSaveSlotInfo& Info, bool bLatest)
{
	const FStyles& Style = TOLSaveStyle::Get();
	const bool bSave = Mode == ETOLSaveMenuMode::Save;
	const bool bUsable = Info.bExists && !Info.bUnreadable;

	FText Line1, Line2;
	if (!Info.bExists)
	{
		Line1 = INVTEXT("Empty slot");
		Line2 = bSave ? INVTEXT("Click to save here") : FText::GetEmpty();
	}
	else if (Info.bUnreadable)
	{
		Line1 = INVTEXT("Damaged save");
		Line2 = INVTEXT("Made by a newer version, or the file is corrupt.");
	}
	else
	{
		Line1 = FText::AsDateTime(Info.SavedAt, EDateTimeStyle::Medium, EDateTimeStyle::Short);
		FFormatNamedArguments Args;
		Args.Add(TEXT("Coins"), FText::AsNumber(FMath::FloorToInt64(Info.Money)));
		Args.Add(TEXT("Axe"), Info.AxeName.IsEmpty() ? INVTEXT("No axe") : FText::FromString(Info.AxeName));
		Args.Add(TEXT("Time"), PlayTime(Info.PlayTimeSeconds));
		Line2 = FText::Format(INVTEXT("$ {Coins}   ·   {Axe}   ·   played {Time}"), Args);
	}

	const bool bClickable = bSave || bUsable;
	TSharedPtr<SButton> Card;
	SAssignNew(Card, SButton).ButtonStyle(&Style.Card).ContentPadding(FMargin(26.f, 18.f)).VAlign(VAlign_Center)
		.IsEnabled_Lambda([this, bClickable, bSave]
		{
			if (!bClickable || IsBusy()) return false;
			if (!bSave) return true;
			FText Reason;
			const UTOLSaveSubsystem* S = Saves();
			return S && S->CanSaveNow(Reason);
		})
		.OnClicked_Lambda([this, Slot] { OnSlotClicked(Slot); return FReply::Handled(); });
	TWeakPtr<SButton> Weak = Card;
	auto TitleColor = [Weak]
	{
		const TSharedPtr<SButton> Pinned = Weak.Pin();
		if (!Pinned || !Pinned->IsEnabled()) return FSlateColor(Faint);
		return FSlateColor(Pinned->IsHovered() ? Gold : Cream);
	};
	Card->SetContent(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(170.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(SlotTitle(Slot)).Font(Font("Bold", 24, 160)).ColorAndOpacity_Lambda(TitleColor)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)
				[
					SNew(STextBlock).Text(INVTEXT("LATEST")).Font(Font("Bold", 12, 400)).ColorAndOpacity(Gold)
					.Visibility(bLatest ? EVisibility::Visible : EVisibility::Hidden)
				]
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(Line1).Font(Font("Bold", 20)).ColorAndOpacity(bUsable ? Cream : Muted)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
			[
				SNew(STextBlock).Text(Line2).Font(Font("Regular", 16)).ColorAndOpacity(Info.bUnreadable ? Danger : Muted)
				.Visibility(Line2.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
			]
		]);

	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f)[ SNew(SBox).MinDesiredHeight(96.f)[ Card.ToSharedRef() ] ];
	if (Info.bExists)
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(14.f, 0.f, 0.f, 0.f)
		[
			TextButton(INVTEXT("DELETE"), [this, Slot] { AskDelete(Slot); }, false, 120.f)
		];
	return Row;
}

TSharedRef<SWidget> STOLSaveMenu::TextButton(const FText& Label, TFunction<void()> OnClick, bool bPrimary, float MinWidth)
{
	const FStyles& Style = TOLSaveStyle::Get();
	TSharedPtr<SButton> Button;
	SAssignNew(Button, SButton).ButtonStyle(bPrimary ? &Style.Primary : &Style.Secondary)
		.HAlign(HAlign_Center).VAlign(VAlign_Center).ContentPadding(FMargin(22.f, 11.f))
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

void STOLSaveMenu::OnSlotClicked(int32 Slot)
{
	UTOLSaveSubsystem* S = Saves();
	if (!S || IsBusy()) return;
	const FTOLSaveSlotInfo Info = S->GetSlotInfo(Slot);
	if (Mode == ETOLSaveMenuMode::Save)
	{
		if (!Info.bExists) { SaveNow(Slot); return; }
		ShowDialog(FText::Format(INVTEXT("Overwrite slot {0}?"), FText::AsNumber(Slot + 1)),
			INVTEXT("The save that is there now will be replaced with the current game."),
			{{INVTEXT("CANCEL"), nullptr}, {INVTEXT("OVERWRITE"), [this, Slot] { SaveNow(Slot); }, true}});
		return;
	}
	if (!S->IsInGame()) { LoadNow(Slot); return; }
	ShowDialog(FText::Format(INVTEXT("Load slot {0}?"), FText::AsNumber(Slot + 1)),
		INVTEXT("Progress since your last save will be lost."),
		{{INVTEXT("CANCEL"), nullptr}, {INVTEXT("LOAD"), [this, Slot] { LoadNow(Slot); }, true}});
}

void STOLSaveMenu::SaveNow(int32 Slot)
{
	UTOLSaveSubsystem* S = Saves();
	FText Error;
	bStatusError = !S || !S->SaveToSlot(Slot, Error);
	Status = bStatusError ? Error : FText::Format(INVTEXT("Game saved to slot {0}."), FText::AsNumber(Slot + 1));
	RefreshSlots();
}

void STOLSaveMenu::LoadNow(int32 Slot)
{
	UTOLSaveSubsystem* S = Saves();
	FText Error;
	bStatusError = !S || !S->LoadFromSlot(Slot, Error);
	Status = bStatusError ? Error : FText::Format(INVTEXT("Loading slot {0}..."), FText::AsNumber(Slot + 1));
}

void STOLSaveMenu::AskDelete(int32 Slot)
{
	if (IsBusy()) return;
	ShowDialog(FText::Format(INVTEXT("Delete slot {0}?"), FText::AsNumber(Slot + 1)), INVTEXT("This save can't be restored afterwards."),
		{{INVTEXT("CANCEL"), nullptr}, {INVTEXT("DELETE"), [this, Slot]
		{
			UTOLSaveSubsystem* S = Saves();
			bStatusError = !S || !S->DeleteSlot(Slot);
			Status = bStatusError ? INVTEXT("Could not delete the save file.")
				: FText::Format(INVTEXT("Slot {0} deleted."), FText::AsNumber(Slot + 1));
			RefreshSlots();
		}, true}});
}

void STOLSaveMenu::ShowDialog(const FText& Title, const FText& Body, TArray<FDialogButton> Buttons)
{
	TSharedRef<SHorizontalBox> ButtonRow = SNew(SHorizontalBox);
	for (const FDialogButton& Button : Buttons)
	{
		TFunction<void()> Action = Button.Action;
		ButtonRow->AddSlot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
		[
			TextButton(Button.Label, [this, Action]
			{
				const TFunction<void()> Run = Action; // CloseDialog rebuilds nothing, but keep a copy anyway
				CloseDialog();
				if (Run) Run();
			}, Button.bPrimary, 140.f)
		];
	}
	DialogBox->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ SNew(STextBlock).Text(Title).Font(Font("Bold", 24, 100)).ColorAndOpacity(Gold) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
		[
			SNew(STextBlock).Text(Body).Font(Font("Regular", 18)).ColorAndOpacity(Cream).AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 28.f, 0.f, 0.f).HAlign(HAlign_Right)[ ButtonRow ]);
	bDialogOpen = true;
}

void STOLSaveMenu::CloseDialog()
{
	const bool bWasOpen = bDialogOpen;
	bDialogOpen = false;
	if (bWasOpen && FSlateApplication::IsInitialized())
		FSlateApplication::Get().SetAllUserFocus(SharedThis(this), EFocusCause::SetDirectly);
}

FReply STOLSaveMenu::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right)
	{
		if (bDialogOpen) CloseDialog();
		else RequestClose();
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(Geometry, Event);
}

void STOLSaveMenu::RequestClose()
{
	if (bClosed) return;
	bClosed = true;
	OnClosed.ExecuteIfBound();
}

// ---------------------------------------------------------------------------------------------------------------
// UMG wrapper

TSharedRef<SWidget> UTOLSaveMenuWidget::RebuildWidget()
{
	Menu = SNew(STOLSaveMenu).Mode(Mode).WorldContext(TWeakObjectPtr<UObject>(this))
		.OnClosed(FSimpleDelegate::CreateUObject(this, &UTOLSaveMenuWidget::HandleMenuClosed));
	return Menu.ToSharedRef();
}

void UTOLSaveMenuWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Menu.Reset();
}

void UTOLSaveMenuWidget::RequestClose()
{
	if (Menu.IsValid()) Menu->RequestClose();
	else HandleMenuClosed();
}

void UTOLSaveMenuWidget::HandleMenuClosed()
{
	RemoveFromParent();
	RestoreOwnerItems();
	if (UUserWidget* Owner = OwnerMenu.Get()) Owner->SetKeyboardFocus(); // so Esc works on the menu below right away
	OnClosed.Broadcast();
}

void UTOLSaveMenuWidget::HideOwnerItems()
{
	// The main and pause menus draw their title and buttons over the same backdrop; hide them like Settings does.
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

void UTOLSaveMenuWidget::RestoreOwnerItems()
{
	for (const TPair<TWeakObjectPtr<UWidget>, ESlateVisibility>& Entry : HiddenItems)
		if (UWidget* Widget = Entry.Key.Get()) Widget->SetVisibility(Entry.Value);
	HiddenItems.Reset();
}

UTOLSaveMenuWidget* UTOLSaveMenuWidget::OpenSaveMenu(UObject* WorldContextObject, ETOLSaveMenuMode InMode, UUserWidget* HideWhileOpen, int32 ZOrder)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World) return nullptr;
	UTOLSaveMenuWidget* Widget = nullptr;
	if (APlayerController* Controller = World->GetFirstPlayerController())
		Widget = CreateWidget<UTOLSaveMenuWidget>(Controller, StaticClass());
	else
		Widget = CreateWidget<UTOLSaveMenuWidget>(World, StaticClass());
	if (!Widget) return nullptr;
	Widget->Mode = InMode;
	Widget->OwnerMenu = HideWhileOpen;
	Widget->AddToViewport(ZOrder);
	Widget->HideOwnerItems();
	// Focus the menu so Esc works without clicking it first.
	if (Widget->Menu.IsValid() && FSlateApplication::IsInitialized())
		FSlateApplication::Get().SetAllUserFocus(Widget->Menu, EFocusCause::SetDirectly);
	return Widget;
}
