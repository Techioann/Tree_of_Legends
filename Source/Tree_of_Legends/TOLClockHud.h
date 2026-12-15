#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "TOLClockHud.generated.h"

class STOLClockHud;

/**
 * HUD clock: a small clock face (hands at the game time; gold by day, pale blue at night) and the time "14:30",
 * in the same font and size as the coins counter. Reads ATOLTimeOfDay of the owning player's world; shows "--:--"
 * until it exists (main menu, a client before replication). Drawn procedurally; drop it into WBP_HUD.
 */
UCLASS(meta=(DisplayName="TOL Clock HUD"))
class TREE_OF_LEGENDS_API UTOLClockHud : public UWidget
{
	GENERATED_BODY()
public:
	UTOLClockHud();

	/** Font of the time text (default: Roboto Bold 24, like T_Coins). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Clock HUD")
	FSlateFontInfo Font;

	/** Pixels from the widget's left edge to the time text (matches the coins value column). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Clock HUD", meta=(ClampMin="0"))
	float TextOffset = 40.f;

	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<STOLClockHud> Clock;
};
