#include "TOLCenterHint.h"

#include "TOLHand.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

#define LOCTEXT_NAMESPACE "TOLCenterHint"

namespace
{
	DECLARE_MULTICAST_DELEGATE_FourParams(FTOLShowHint, const APawn*, const FText&, float, bool);
	FTOLShowHint& OnShowHint()
	{
		static FTOLShowHint Delegate;
		return Delegate;
	}

	const FLinearColor HintCream(0.96f, 0.92f, 0.82f, 1.f);
	const FLinearColor HintGold(0.95f, 0.74f, 0.36f, 1.f);
	const FLinearColor HintPanel(0.015f, 0.022f, 0.015f, 1.f);
}

class STOLCenterHint : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STOLCenterHint) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&) { SetCanTick(false); }

	/** Returns the pawn whose hand decides "until hand empty"; null in the Designer. */
	void SetPawnSource(TFunction<const APawn*()> InPawn) { PawnSource = MoveTemp(InPawn); }

	void ShowSample()
	{
		Text = LOCTEXT("Sample", "Switch to empty hand to grab");
		ShowTime = -1.0; // static, fully visible
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	void Show(const FText& InText, float Seconds, bool bInUntilHandEmpty)
	{
		Text = InText;
		const double Now = FPlatformTime::Seconds();
		// Pressing again while visible: keep it shown and give it a small nudge instead of fading in again.
		ShowTime = Alpha(Now) > 0.5f ? Now - FadeIn : Now;
		NudgeTime = Now;
		HideTime = Now + FMath::Max(0.5f, Seconds);
		bUntilHandEmpty = bInUntilHandEmpty;
		if (!Timer.IsValid())
			Timer = RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &STOLCenterHint::Animate));
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(560.0, 40.0); }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
		FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool) const override
	{
		const double Now = FPlatformTime::Seconds();
		const float A = Alpha(Now) * Style.GetColorAndOpacityTint().A;
		if (A <= 0.01f || Text.IsEmpty()) return LayerId;
		const FVector2f Size = Geometry.GetLocalSize();

		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 13);
		const FVector2f TextSize(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
		const float Nudge = NudgeTime < 0.0 ? 0.f : 4.f * FMath::Sin(float(Now - NudgeTime) * 40.f) *
			FMath::Max(0.f, 1.f - float(Now - NudgeTime) / 0.25f);
		const float Rise = 6.f * (1.f - FMath::Min(1.f, float(Now - ShowTime) / FadeIn)) * (ShowTime < 0.0 ? 0.f : 1.f);
		const FVector2f PillSize(TextSize.X + 28.f, TextSize.Y + 12.f);
		const FVector2f PillPos((Size.X - PillSize.X) * 0.5f + Nudge, (Size.Y - PillSize.Y) * 0.5f + Rise);

		FSlateRoundedBoxBrush Pill(FLinearColor::White, 4.f, HintGold.CopyWithNewOpacity(0.75f * A), 1.f);
		Pill.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		FSlateDrawElement::MakeBox(Out, LayerId, Geometry.ToPaintGeometry(PillSize, FSlateLayoutTransform(PillPos)),
			&Pill, ESlateDrawEffect::None, HintPanel.CopyWithNewOpacity(0.72f * A)); // MakeBox tint = fill colour
		const FVector2f TextPos = PillPos + (PillSize - TextSize) * 0.5f;
		FSlateDrawElement::MakeText(Out, LayerId + 1, Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(TextPos + FVector2f(1.f, 1.f))),
			Text, Font, ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, 0.6f * A));
		FSlateDrawElement::MakeText(Out, LayerId + 2, Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(TextPos)),
			Text, Font, ESlateDrawEffect::None, HintCream.CopyWithNewOpacity(A));
		return LayerId + 2;
	}

private:
	static constexpr double FadeIn = 0.12;
	static constexpr double FadeOut = 0.3;

	float Alpha(double Now) const
	{
		if (ShowTime < 0.0) return Text.IsEmpty() ? 0.f : 1.f;
		if (Now < HideTime) return FMath::Clamp(float((Now - ShowTime) / FadeIn), 0.f, 1.f);
		return FMath::Clamp(1.f - float((Now - HideTime) / FadeOut), 0.f, 1.f);
	}

	EActiveTimerReturnType Animate(double, float)
	{
		const double Now = FPlatformTime::Seconds();
		if (bUntilHandEmpty && Now < HideTime && PawnSource)
		{
			const APawn* Pawn = PawnSource();
			if (Pawn && !TOLIsAxeInHand(Pawn)) HideTime = Now; // hand is empty: the hint did its job
		}
		Invalidate(EInvalidateWidgetReason::Paint);
		if (Now > HideTime + FadeOut) { Timer.Reset(); return EActiveTimerReturnType::Stop; }
		return EActiveTimerReturnType::Continue;
	}

	TFunction<const APawn*()> PawnSource;
	FText Text;
	double ShowTime = 0.0, HideTime = 0.0, NudgeTime = -1.0;
	bool bUntilHandEmpty = false;
	TSharedPtr<FActiveTimerHandle> Timer;
};

UTOLCenterHint::UTOLCenterHint()
{
	SetVisibilityInternal(ESlateVisibility::HitTestInvisible);
}

void UTOLCenterHint::Show(const APawn* Pawn, const FText& Text, float Seconds, bool bUntilHandEmpty)
{
	OnShowHint().Broadcast(Pawn, Text, Seconds, bUntilHandEmpty);
}

TSharedRef<SWidget> UTOLCenterHint::RebuildWidget()
{
	Hint = SNew(STOLCenterHint);
	return Hint.ToSharedRef();
}

void UTOLCenterHint::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	if (!Hint.IsValid()) return;
	if (IsDesignTime()) { Hint->ShowSample(); return; }
	TWeakObjectPtr<UTOLCenterHint> WeakThis(this);
	Hint->SetPawnSource([WeakThis]() -> const APawn*
	{
		const APlayerController* PC = WeakThis.IsValid() ? WeakThis->GetOwningPlayer() : nullptr;
		return PC ? PC->GetPawn() : nullptr;
	});
	if (!ShowHandle.IsValid())
		ShowHandle = OnShowHint().AddWeakLambda(this, [this](const APawn* Pawn, const FText& Text, float Seconds, bool bUntilHandEmpty)
		{
			const APlayerController* PC = GetOwningPlayer();
			if (Hint.IsValid() && PC && Pawn && PC->GetPawn() == Pawn) Hint->Show(Text, Seconds, bUntilHandEmpty);
		});
}

void UTOLCenterHint::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	if (ShowHandle.IsValid()) { OnShowHint().Remove(ShowHandle); ShowHandle.Reset(); }
	Hint.Reset();
}

#if WITH_EDITOR
const FText UTOLCenterHint::GetPaletteCategory()
{
	return LOCTEXT("Category", "Tree of Legends");
}
#endif

#undef LOCTEXT_NAMESPACE
