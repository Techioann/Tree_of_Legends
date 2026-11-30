#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "TOLAxeHud.generated.h"

class STOLAxeHud;

/**
 * HUD badge for the hand slot: a circle showing an axe (axe in hand) or an open hand (empty hand),
 * and below it the equipped axe's name, level and a durability bar.
 * Reads the owning player's pawn every frame: UTOLCutTraceComponent (AxeData row in DT_Axe, ToolDurability)
 * and the visibility of the "Axe" mesh in the right-hand socket (the same test UTOLGrabComponent uses).
 * No Blueprint wiring needed: drop it into WBP_HUD. Everything is drawn procedurally (no textures).
 */
UCLASS(meta=(DisplayName="TOL Axe HUD"))
class TREE_OF_LEGENDS_API UTOLAxeHud : public UWidget
{
	GENERATED_BODY()
public:
	UTOLAxeHud();

	/** Durability that counts as a full bar (the shop equips axes with 100). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Axe HUD", meta=(ClampMin="1"))
	float MaxDurability = 100.f;

	/** Small key hint drawn on the circle; empty = none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Axe HUD")
	FText KeyHint;

	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<STOLAxeHud> Hud;
};
