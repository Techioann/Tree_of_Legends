#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "TOLCenterHint.generated.h"

class APawn;
class STOLCenterHint;

/**
 * Short gameplay hint shown under the crosshair (e.g. "Switch to empty hand to grab").
 * Gameplay code calls UTOLCenterHint::Show(Pawn, Text); every hint widget owned by that pawn's player shows it,
 * fades it out after a few seconds, or earlier when its dismiss condition is met. Place one in WBP_HUD.
 */
UCLASS(meta=(DisplayName="TOL Center Hint"))
class TREE_OF_LEGENDS_API UTOLCenterHint : public UWidget
{
	GENERATED_BODY()
public:
	UTOLCenterHint();

	/** Shows Text on the hint widgets of Pawn's player. With bUntilHandEmpty the hint also disappears
	 * as soon as the axe is put away. */
	static void Show(const APawn* Pawn, const FText& Text, float Seconds = 2.5f, bool bUntilHandEmpty = false);

	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<STOLCenterHint> Hint;
	FDelegateHandle ShowHandle;
};
