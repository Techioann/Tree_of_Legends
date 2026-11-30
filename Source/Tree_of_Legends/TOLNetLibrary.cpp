#include "TOLNetLibrary.h"

#include "Blueprint/UserWidget.h"
#include "Components/WidgetComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"

FString UTOLNetLibrary::CleanPlayerName(const FString& Name)
{
	int32 Dash = INDEX_NONE;
	if (Name.FindLastChar(TEXT('-'), Dash) && Name.Len() - Dash - 1 == 32)
	{
		bool bHex = true;
		for (int32 I = Dash + 1; I < Name.Len() && bHex; ++I) bHex = FChar::IsHexDigit(Name[I]);
		if (bHex && Dash > 0) return Name.Left(Dash);
	}
	return Name;
}

FText UTOLNetLibrary::GetHeadTagName(UUserWidget* Widget)
{
	UWorld* World = Widget ? Widget->GetWorld() : nullptr;
	if (!World) return FText::GetEmpty();
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		TInlineComponentArray<UWidgetComponent*> Tags(*It);
		for (const UWidgetComponent* Tag : Tags)
		{
			if (!Tag || Tag->GetUserWidgetObject() != Widget) continue;
			// The player state replicates a moment after the pawn: empty until then.
			const APlayerState* State = It->GetPlayerState();
			return State ? FText::FromString(CleanPlayerName(State->GetPlayerName())) : FText::GetEmpty();
		}
	}
	return FText::GetEmpty();
}
