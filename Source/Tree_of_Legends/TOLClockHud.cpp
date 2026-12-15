#include "TOLClockHud.h"

#include "TOLTimeOfDay.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Font.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"
#include "Widgets/SLeafWidget.h"

#define LOCTEXT_NAMESPACE "TOLClockHud"

namespace
{
	struct FTOLClockState
	{
		bool bValid = false;
		int32 Minutes = 0; // minute of the day, 0..1439
		float Night = 0.f;

		bool operator==(const FTOLClockState& O) const
		{
			return bValid == O.bValid && Minutes == O.Minutes && FMath::IsNearlyEqual(Night, O.Night, 0.01f);
		}
	};

	const FLinearColor DayRing(0.95f, 0.74f, 0.36f, 1.f);   // gold, as the axe HUD
	const FLinearColor NightRing(0.62f, 0.74f, 1.f, 1.f);   // moonlight
	const FLinearColor Hands(1.f, 1.f, 1.f, 1.f);           // white, as the coins text
	const FLinearColor Panel(0.015f, 0.022f, 0.015f, 1.f);

	FLinearColor WithAlpha(FLinearColor C, float A) { C.A *= A; return C; }
}

class STOLClockHud : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STOLClockHud) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		SetCanTick(false);
		Capsule = FSlateRoundedBoxBrush(FLinearColor::White, 4.f);
		Capsule.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		Capsule.OutlineSettings.Width = 0.f;
	}

	/** Runtime: Source is polled every frame. Without a source (Designer) a sample time is shown. */
	void SetSource(TFunction<bool(FTOLClockState&)> InSource, const FSlateFontInfo& InFont, float InTextOffset)
	{
		Source = MoveTemp(InSource);
		Font = InFont;
		TextOffset = InTextOffset;
		if (Source && !Timer.IsValid())
			Timer = RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &STOLClockHud::Poll));
		if (!Source) { State.bValid = true; State.Minutes = 8 * 60 + 30; State.Night = 0.f; }
		Invalidate(EInvalidateWidgetReason::LayoutAndVolatility);
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		const FVector2f TextSize = Measure(SampleText(), Font);
		return FVector2D(TextOffset + TextSize.X + 4.f, FMath::Max(TextSize.Y, Diameter + 4.f));
	}

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
		FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool) const override
	{
		const float Tint = Style.GetColorAndOpacityTint().A;
		const FVector2f Size = Geometry.GetLocalSize();
		const FVector2f C(TextOffset * 0.5f, Size.Y * 0.5f);

		// Clock face: dark disc with a ring that turns from gold (day) to moonlight blue (night).
		const FLinearColor Ring = FMath::Lerp(DayRing, NightRing, State.Night);
		FSlateRoundedBoxBrush Disc(FLinearColor::White, 4.f, WithAlpha(Ring, Tint), 2.f);
		Disc.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		FSlateDrawElement::MakeBox(Out, LayerId, Geometry.ToPaintGeometry(FVector2f(Diameter, Diameter),
			FSlateLayoutTransform(C - FVector2f(Diameter, Diameter) * 0.5f)), &Disc, ESlateDrawEffect::None, WithAlpha(Panel, 0.66f * Tint));

		// Hour marks at 12, 3, 6 and 9.
		for (int32 i = 0; i < 4; ++i)
		{
			const float A = i * UE_HALF_PI;
			const FVector2f Dir(FMath::Sin(A), -FMath::Cos(A));
			DrawBar(Geometry, Out, LayerId + 1, C + Dir * (Diameter * 0.5f - 5.f), 3.f, 2.f, A + UE_HALF_PI, WithAlpha(Ring, 0.8f * Tint));
		}

		if (State.bValid)
		{
			// Hands (12-hour face): angle clockwise from 12 o'clock.
			const float Minute = float(State.Minutes % 60);
			const float Hour = float(State.Minutes % 720) / 60.f;
			DrawHand(Geometry, Out, LayerId + 2, C, Hour / 12.f * UE_TWO_PI, Diameter * 0.25f, 3.f, WithAlpha(Hands, Tint));
			DrawHand(Geometry, Out, LayerId + 2, C, Minute / 60.f * UE_TWO_PI, Diameter * 0.36f, 2.f, WithAlpha(Hands, Tint));
		}
		const FVector2f Dot(4.f, 4.f);
		FSlateDrawElement::MakeBox(Out, LayerId + 3, Geometry.ToPaintGeometry(Dot, FSlateLayoutTransform(C - Dot * 0.5f)),
			&Capsule, ESlateDrawEffect::None, WithAlpha(Ring, Tint));

		const FText Text = State.bValid
			? FText::FromString(FString::Printf(TEXT("%02d:%02d"), State.Minutes / 60, State.Minutes % 60))
			: LOCTEXT("NoTime", "--:--");
		const FVector2f TextSize = Measure(Text, Font);
		FSlateDrawElement::MakeText(Out, LayerId + 1, Geometry.ToPaintGeometry(TextSize,
			FSlateLayoutTransform(FVector2f(TextOffset, (Size.Y - TextSize.Y) * 0.5f))), Text, Font, ESlateDrawEffect::None,
			WithAlpha(FLinearColor::White, Tint));
		return LayerId + 3;
	}

private:
	static constexpr float Diameter = 28.f;

	EActiveTimerReturnType Poll(double, float)
	{
		FTOLClockState New;
		if (Source) Source(New);
		if (!(New == State)) { State = New; Invalidate(EInvalidateWidgetReason::Paint); }
		return EActiveTimerReturnType::Continue;
	}

	static FText SampleText() { return FText::FromString(TEXT("00:00")); }

	static FVector2f Measure(const FText& Text, const FSlateFontInfo& Font)
	{
		return FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
	}

	/** Rounded bar of Length x Thickness centred on Center, rotated by Angle (radians, clockwise on screen). */
	void DrawBar(const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer, FVector2f Center,
		float Length, float Thickness, float Angle, const FLinearColor& Color) const
	{
		const FVector2f BarSize(Length, Thickness);
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(BarSize, FSlateLayoutTransform(Center - BarSize * 0.5f),
			FSlateRenderTransform(FQuat2f(Angle)), FVector2f(0.5f, 0.5f)), &Capsule, ESlateDrawEffect::None, Color);
	}

	/** A hand from the centre, Angle clockwise from 12 o'clock. */
	void DrawHand(const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer, FVector2f C, float Angle,
		float Length, float Thickness, const FLinearColor& Color) const
	{
		const FVector2f Dir(FMath::Sin(Angle), -FMath::Cos(Angle));
		DrawBar(Geometry, Out, Layer, C + Dir * (Length * 0.5f), Length + Thickness, Thickness, Angle - UE_HALF_PI, Color);
	}

	TFunction<bool(FTOLClockState&)> Source;
	FSlateFontInfo Font;
	float TextOffset = 40.f;
	FTOLClockState State;
	FSlateBrush Capsule;
	TSharedPtr<FActiveTimerHandle> Timer;
};

UTOLClockHud::UTOLClockHud()
{
	SetVisibilityInternal(ESlateVisibility::HitTestInvisible);
	static ConstructorHelpers::FObjectFinder<UObject> Roboto(TEXT("/Engine/EngineFonts/Roboto.Roboto"));
	if (Roboto.Succeeded()) Font = FSlateFontInfo(Roboto.Object, 24, TEXT("Bold"));
	else Font = FCoreStyle::GetDefaultFontStyle("Bold", 24);
}

TSharedRef<SWidget> UTOLClockHud::RebuildWidget()
{
	Clock = SNew(STOLClockHud);
	return Clock.ToSharedRef();
}

void UTOLClockHud::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	if (!Clock.IsValid()) return;
	TFunction<bool(FTOLClockState&)> Source;
	if (!IsDesignTime())
	{
		TWeakObjectPtr<UTOLClockHud> WeakThis(this);
		Source = [WeakThis](FTOLClockState& Out) -> bool
		{
			const UTOLClockHud* Self = WeakThis.Get();
			const APlayerController* PC = Self ? Self->GetOwningPlayer() : nullptr;
			const ATOLTimeOfDay* Time = ATOLTimeOfDay::Get(PC ? static_cast<const UObject*>(PC) : static_cast<const UObject*>(Self));
			if (!Time) return false;
			Out.bValid = true;
			Out.Minutes = FMath::FloorToInt32(Time->GetHours() * 60.0) % (24 * 60);
			Out.Night = Time->GetNightAmount();
			return true;
		};
	}
	Clock->SetSource(MoveTemp(Source), Font, TextOffset);
}

void UTOLClockHud::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Clock.Reset();
}

#if WITH_EDITOR
const FText UTOLClockHud::GetPaletteCategory()
{
	return LOCTEXT("Category", "Tree of Legends");
}
#endif

#undef LOCTEXT_NAMESPACE
