#include "TOLSaveMenuButtons.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "TOLSaveMenuWidget.h"
#include "TOLSaveSubsystem.h"

const FName UTOLSaveMenuButtons::SaveButtonName(TEXT("B_SaveGame"));
const FName UTOLSaveMenuButtons::LoadButtonName(TEXT("B_LoadGame"));
const FName UTOLSaveMenuButtons::ContinueButtonName(TEXT("B_Continue"));

namespace
{
	UButton* FindButton(const UUserWidget* Menu, FName Name)
	{
		return Menu && Menu->WidgetTree ? Cast<UButton>(Menu->WidgetTree->FindWidget(Name)) : nullptr;
	}
}

void UTOLSaveMenuButtons::BindTo(UUserWidget* Menu)
{
	if (!Menu || Menu->IsDesignTime()) return;
	UButton* Save = FindButton(Menu, SaveButtonName);
	UButton* Load = FindButton(Menu, LoadButtonName);
	UButton* Continue = FindButton(Menu, ContinueButtonName);
	if (!Save && !Load && !Continue) return;

	UTOLSaveMenuButtons& Handler = Menu->GetOrAddExtension<UTOLSaveMenuButtons>();
	if (Save) Save->OnClicked.AddUniqueDynamic(&Handler, &UTOLSaveMenuButtons::HandleSave);
	if (Load) Load->OnClicked.AddUniqueDynamic(&Handler, &UTOLSaveMenuButtons::HandleLoad);
	if (Continue)
	{
		Continue->OnClicked.AddUniqueDynamic(&Handler, &UTOLSaveMenuButtons::HandleContinue);
		Continue->SetVisibility(UTOLSaveSubsystem::HasAnySaveGame(Menu) ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

void UTOLSaveMenuButtons::HandleSave()
{
	if (UUserWidget* Menu = GetUserWidget()) UTOLSaveMenuWidget::OpenSaveMenu(Menu, ETOLSaveMenuMode::Save, Menu);
}

void UTOLSaveMenuButtons::HandleLoad()
{
	if (UUserWidget* Menu = GetUserWidget()) UTOLSaveMenuWidget::OpenSaveMenu(Menu, ETOLSaveMenuMode::Load, Menu);
}

void UTOLSaveMenuButtons::HandleContinue()
{
	UUserWidget* Menu = GetUserWidget();
	if (Menu && !UTOLSaveSubsystem::ContinueLatestSave(Menu))
		UTOLSaveMenuWidget::OpenSaveMenu(Menu, ETOLSaveMenuMode::Load, Menu); // the latest save failed: let the player pick
}
