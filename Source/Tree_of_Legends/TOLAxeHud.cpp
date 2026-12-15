#include "TOLAxeHud.h"

#include "TOLCutTraceComponent.h"
#include "TOLHand.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

#define LOCTEXT_NAMESPACE "TOLAxeHud"

namespace
{
	struct FTOLAxeHudState
	{
		bool bHasAxe = false;   // AxeData points at a DT_Axe row
		bool bInHand = false;   // the axe mesh is visible in the hand
		FText Name;
		int32 Level = 0;
		float Durability = 0.f;
		float MaxDurability = 100.f;

		bool operator==(const FTOLAxeHudState& O) const
		{
			return bHasAxe == O.bHasAxe && bInHand == O.bInHand && Name.EqualTo(O.Name) && Level == O.Level &&
				Durability == O.Durability && MaxDurability == O.MaxDurability;
		}
	};

	// DT_Axe is a Blueprint struct (S_Axe), so columns are found by their authored name ("Name", "Require Level").
	const FProperty* FindColumn(const UScriptStruct* Struct, const TCHAR* Key)
	{
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
			if (It->GetAuthoredName().ToLower().Replace(TEXT(" "), TEXT("")) == Key) return *It;
		return nullptr;
	}

	void ReadAxeRow(const FDataTableRowHandle& Handle, FText& OutName, int32& OutLevel, float& InOutMaxDurability)
	{
		OutName = FText::FromName(Handle.RowName);
		OutLevel = 0;
		const UScriptStruct* Struct = Handle.DataTable ? Handle.DataTable->GetRowStruct() : nullptr;
		const uint8* const* Row = Struct ? Handle.DataTable->GetRowMap().Find(Handle.RowName) : nullptr;
		if (!Row) return;
		if (const FProperty* P = FindColumn(Struct, TEXT("name")))
		{
			const void* V = P->ContainerPtrToValuePtr<void>(*Row);
			FText Name;
			if (const FTextProperty* T = CastField<FTextProperty>(P)) Name = T->GetPropertyValue(V);
			else if (const FStrProperty* S = CastField<FStrProperty>(P)) Name = FText::FromString(S->GetPropertyValue(V));
			else if (const FNameProperty* N = CastField<FNameProperty>(P))
			{
				const FName Value = N->GetPropertyValue(V);
				if (!Value.IsNone()) Name = FText::FromName(Value);
			}
			if (!Name.IsEmptyOrWhitespace()) OutName = Name;
		}
		if (const FNumericProperty* P = CastField<FNumericProperty>(FindColumn(Struct, TEXT("requirelevel"))))
		{
			const void* V = P->ContainerPtrToValuePtr<void>(*Row);
			OutLevel = P->IsFloatingPoint() ? FMath::RoundToInt(P->GetFloatingPointPropertyValue(V))
				: int32(P->GetSignedIntPropertyValue(V));
		}
		// DT_Axe "Durability" = the durability a new axe of this row starts with, i.e. a full bar.
		if (const FNumericProperty* P = CastField<FNumericProperty>(FindColumn(Struct, TEXT("durability"))))
		{
			const void* V = P->ContainerPtrToValuePtr<void>(*Row);
			const double Max = P->IsFloatingPoint() ? P->GetFloatingPointPropertyValue(V) : double(P->GetSignedIntPropertyValue(V));
			if (FMath::IsFinite(Max) && Max > 0.0) InOutMaxDurability = float(Max);
		}
	}

	const FLinearColor Gold(0.95f, 0.74f, 0.36f, 1.f);
	const FLinearColor Cream(0.96f, 0.92f, 0.82f, 1.f);
	const FLinearColor Shadow(0.f, 0.f, 0.f, 0.65f);
	const FLinearColor Panel(0.015f, 0.022f, 0.015f, 1.f); // fill colour goes in MakeBox: it does not multiply the brush tint

	FLinearColor WithAlpha(FLinearColor C, float A) { C.A *= A; return C; }

	FLinearColor DurabilityColor(float Fraction)
	{
		const FLinearColor Red(0.86f, 0.24f, 0.16f, 1.f), Amber(0.95f, 0.70f, 0.22f, 1.f), Green(0.47f, 0.80f, 0.32f, 1.f);
		return Fraction < 0.5f ? FMath::Lerp(Red, Amber, Fraction * 2.f) : FMath::Lerp(Amber, Green, (Fraction - 0.5f) * 2.f);
	}
}

class STOLAxeHud : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STOLAxeHud) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		SetCanTick(false);
		Capsule = FSlateRoundedBoxBrush(FLinearColor::White, 4.f);
		Capsule.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		Capsule.OutlineSettings.Width = 0.f;
	}

	/** Runtime: Source is polled every frame. Without a source (Designer) a sample state is shown. */
	void SetSource(TFunction<bool(FTOLAxeHudState&)> InSource, const FText& InKeyHint)
	{
		Source = MoveTemp(InSource);
		KeyHint = InKeyHint;
		if (Source && !Timer.IsValid())
			Timer = RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &STOLAxeHud::Poll));
		if (!Source)
		{
			State.bHasAxe = true; State.bInHand = true; State.Name = LOCTEXT("SampleName", "Iron Axe");
			State.Level = 1; State.Durability = 72.f; State.MaxDurability = 100.f;
			ToggleTime = -1.0;
		}
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Width, Height); }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
		FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool) const override
	{
		const float Tint = Style.GetColorAndOpacityTint().A;
		const float CenterX = Width * 0.5f;

		// Toggle feedback: a short pop of the circle and a crossfade between the two icons.
		const float T = ToggleTime < 0.0 ? 1.f : FMath::Clamp(float((FPlatformTime::Seconds() - ToggleTime) / ToggleDuration), 0.f, 1.f);
		const float Pop = 1.f + 0.12f * FMath::Sin(T * UE_PI);
		const float D = Diameter * Pop;
		const FVector2f C(CenterX, 4.f + Diameter * 0.5f);

		// Circle: dark fill, ring brighter with the axe in hand.
		const FLinearColor Ring = State.bInHand ? Gold : WithAlpha(Cream, 0.55f);
		FSlateRoundedBoxBrush Disc(FLinearColor::White, 4.f, WithAlpha(Ring, Tint), State.bInHand ? 3.f : 2.f);
		Disc.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		FSlateDrawElement::MakeBox(Out, LayerId, Geometry.ToPaintGeometry(FVector2f(D, D),
			FSlateLayoutTransform(C - FVector2f(D, D) * 0.5f)), &Disc, ESlateDrawEffect::None, WithAlpha(Panel, 0.66f * Tint));

		const float IconSize = D * 0.62f;
		const float In = FMath::InterpEaseOut(0.f, 1.f, T, 2.f);
		if (In < 1.f) // previous icon fading out
			DrawIcon(!State.bInHand, Geometry, Out, LayerId + 1, C, IconSize * (1.f - 0.25f * In), Tint * (1.f - In));
		DrawIcon(State.bInHand, Geometry, Out, LayerId + 1, C, IconSize * (0.75f + 0.25f * In), Tint * In);

		// Key hint pill on the lower right of the circle.
		if (!KeyHint.IsEmpty())
		{
			const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 8);
			const FVector2f TextSize = Measure(KeyHint, Font);
			const FVector2f PillSize(TextSize.X + 10.f, 15.f);
			const FVector2f PillPos(C.X + Diameter * 0.5f - PillSize.X * 0.6f, C.Y + Diameter * 0.5f - PillSize.Y);
			FSlateRoundedBoxBrush Pill(FLinearColor::White, 4.f, WithAlpha(Gold, 0.8f * Tint), 1.f);
			Pill.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
			FSlateDrawElement::MakeBox(Out, LayerId + 2, Geometry.ToPaintGeometry(PillSize, FSlateLayoutTransform(PillPos)),
				&Pill, ESlateDrawEffect::None, WithAlpha(Panel, 0.85f * Tint));
			PaintText(Geometry, Out, LayerId + 3, KeyHint, Font, PillPos + (PillSize - TextSize) * 0.5f, WithAlpha(Gold, Tint), false);
		}

		// Axe info below the circle; dimmed while the hand is empty.
		const float InfoAlpha = Tint * (State.bInHand || !State.bHasAxe ? 1.f : 0.55f);
		float Y = 4.f + Diameter + 8.f;
		const FSlateFontInfo NameFont = FCoreStyle::GetDefaultFontStyle("Bold", 14);
		const FText Name = State.bHasAxe ? State.Name : LOCTEXT("NoAxe", "No axe");
		const FVector2f NameSize = Measure(Name, NameFont);
		PaintText(Geometry, Out, LayerId + 2, Name, NameFont, FVector2f(CenterX - NameSize.X * 0.5f, Y), WithAlpha(Cream, InfoAlpha), true);
		Y += NameSize.Y + 1.f;
		if (!State.bHasAxe) return LayerId + 3;

		const FSlateFontInfo LevelFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);
		const FText Level = FText::Format(LOCTEXT("Level", "LVL {0}"), FText::AsNumber(State.Level));
		const FVector2f LevelSize = Measure(Level, LevelFont);
		PaintText(Geometry, Out, LayerId + 2, Level, LevelFont, FVector2f(CenterX - LevelSize.X * 0.5f, Y), WithAlpha(Gold, InfoAlpha), true);
		Y += LevelSize.Y + 5.f;

		// Durability bar.
		const float Max = FMath::Max(State.MaxDurability, 1.f);
		const float Fraction = FMath::Clamp(State.Durability / Max, 0.f, 1.f);
		const FVector2f BarPos(CenterX - BarWidth * 0.5f, Y);
		FSlateRoundedBoxBrush Track(FLinearColor::White, 4.f, WithAlpha(Cream, 0.35f * InfoAlpha), 1.f);
		Track.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		FSlateDrawElement::MakeBox(Out, LayerId + 2, Geometry.ToPaintGeometry(FVector2f(BarWidth, BarHeight), FSlateLayoutTransform(BarPos)),
			&Track, ESlateDrawEffect::None, WithAlpha(Panel, 0.75f * InfoAlpha));
		const float FillWidth = (BarWidth - 4.f) * Fraction;
		if (FillWidth > 0.5f)
			FSlateDrawElement::MakeBox(Out, LayerId + 3, Geometry.ToPaintGeometry(FVector2f(FMath::Max(FillWidth, BarHeight - 4.f), BarHeight - 4.f),
				FSlateLayoutTransform(BarPos + FVector2f(2.f, 2.f))), &Capsule, ESlateDrawEffect::None, WithAlpha(DurabilityColor(Fraction), InfoAlpha));
		Y += BarHeight + 2.f;

		const FSlateFontInfo SmallFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);
		const FText Numbers = FText::Format(LOCTEXT("Durability", "{0} / {1}"),
			FText::AsNumber(FMath::CeilToInt(State.Durability)), FText::AsNumber(FMath::RoundToInt(Max)));
		const FVector2f NumbersSize = Measure(Numbers, SmallFont);
		PaintText(Geometry, Out, LayerId + 2, Numbers, SmallFont, FVector2f(CenterX - NumbersSize.X * 0.5f, Y),
			WithAlpha(Cream, InfoAlpha * 0.8f), true);
		return LayerId + 3;
	}

private:
	static constexpr float Width = 160.f;
	static constexpr float Height = 176.f;
	static constexpr float Diameter = 84.f;
	static constexpr float BarWidth = 124.f;
	static constexpr float BarHeight = 10.f;
	static constexpr double ToggleDuration = 0.22;

	EActiveTimerReturnType Poll(double, float)
	{
		FTOLAxeHudState New;
		if (Source && Source(New))
		{
			if (New.bInHand != State.bInHand) ToggleTime = FPlatformTime::Seconds();
			if (!(New == State)) { State = MoveTemp(New); Invalidate(EInvalidateWidgetReason::Paint); }
		}
		if (FPlatformTime::Seconds() - ToggleTime < ToggleDuration + 0.05) Invalidate(EInvalidateWidgetReason::Paint);
		return EActiveTimerReturnType::Continue;
	}

	static FVector2f Measure(const FText& Text, const FSlateFontInfo& Font)
	{
		return FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
	}

	static void PaintText(const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer, const FText& Text,
		const FSlateFontInfo& Font, FVector2f Pos, const FLinearColor& Color, bool bShadow)
	{
		const FVector2f Size = Measure(Text, Font);
		if (bShadow)
			FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Pos + FVector2f(1.f, 1.f))),
				Text, Font, ESlateDrawEffect::None, WithAlpha(Shadow, Color.A));
		FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)),
			Text, Font, ESlateDrawEffect::None, Color);
	}

	/** Rounded bar of Length x Thickness centred on Center, rotated by Angle (radians, clockwise on screen). */
	void DrawCapsule(const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer, FVector2f Center,
		float Length, float Thickness, float Angle, const FLinearColor& Color) const
	{
		const FVector2f Size(Length, Thickness);
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Center - Size * 0.5f),
			FSlateRenderTransform(FQuat2f(Angle)), FVector2f(0.5f, 0.5f)), &Capsule, ESlateDrawEffect::None, Color);
	}

	/** Filled polygon (star-shaped around FanCenter), plus an anti-aliased outline to soften its edges. */
	static void DrawPolygon(const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer,
		const TArray<FVector2f>& Points, FVector2f FanCenter, const FLinearColor& Color)
	{
		const FSlateRenderTransform& ToWindow = Geometry.GetAccumulatedRenderTransform();
		const FColor VertexColor = Color.ToFColor(true);
		TArray<FSlateVertex> Verts;
		TArray<SlateIndex> Indexes;
		Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, FanCenter, FVector2f(0.5f, 0.5f), VertexColor));
		for (const FVector2f& P : Points)
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, P, FVector2f(0.5f, 0.5f), VertexColor));
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			Indexes.Add(0);
			Indexes.Add(SlateIndex(1 + i));
			Indexes.Add(SlateIndex(1 + (i + 1) % Points.Num()));
		}
		const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White);
		FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, Verts, Indexes, nullptr, 0, 0);

		TArray<FVector2f> Loop = Points;
		Loop.Add(Points[0]);
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Loop, ESlateDrawEffect::None, Color, true, 1.f);
	}

	void DrawIcon(bool bAxe, const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer,
		FVector2f C, float S, float Alpha) const
	{
		if (Alpha <= 0.01f) return;
		const FLinearColor Color = WithAlpha(Cream, Alpha);
		if (bAxe)
		{
			// Upright axe (blade on the left, y down), shifted to its centre and tilted clockwise.
			const float Tilt = 0.6f;
			const FQuat2f Rotation(Tilt);
			const FVector2f Shift(0.08f, 0.03f);
			auto Map = [&](FVector2f P) { return C + Rotation.TransformPoint((P + Shift) * S); };

			const FVector2f HandleTop(0.11f, -0.40f), HandleBottom(0.11f, 0.44f);
			DrawCapsule(Geometry, Out, Layer, Map((HandleTop + HandleBottom) * 0.5f),
				(HandleBottom.Y - HandleTop.Y) * S, 0.09f * S, UE_HALF_PI + Tilt, WithAlpha(FLinearColor(0.78f, 0.62f, 0.44f, 1.f), Alpha));

			static const FVector2f Head[] = {
				{0.20f, -0.36f}, {0.20f, -0.22f}, {0.12f, -0.20f}, {0.01f, -0.20f}, {-0.23f, -0.05f}, {-0.32f, -0.15f},
				{-0.36f, -0.28f}, {-0.33f, -0.41f}, {-0.25f, -0.51f}, {0.01f, -0.36f}, {0.12f, -0.38f}};
			TArray<FVector2f> Points;
			for (const FVector2f& P : Head) Points.Add(Map(P));
			DrawPolygon(Geometry, Out, Layer + 1, Points, Map(FVector2f(0.02f, -0.28f)), Color);
		}
		else
		{
			// Open hand: palm, four fingers, thumb.
			const FVector2f O = C + FVector2f(0.f, 0.045f * S);
			const FVector2f PalmSize(0.46f * S, 0.42f * S);
			const FSlateRoundedBoxBrush Palm(FLinearColor::White, 0.12f * S);
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(PalmSize,
				FSlateLayoutTransform(O + FVector2f(0.f, 0.14f * S) - PalmSize * 0.5f)), &Palm, ESlateDrawEffect::None, Color);
			const float FingerX[] = {-0.1725f, -0.0575f, 0.0575f, 0.1725f};
			const float FingerTop[] = {-0.36f, -0.44f, -0.42f, -0.30f};
			for (int32 i = 0; i < 4; ++i)
			{
				const float Top = FingerTop[i], Bottom = 0.02f;
				DrawCapsule(Geometry, Out, Layer, O + FVector2f(FingerX[i], (Top + Bottom) * 0.5f) * S,
					(Bottom - Top) * S, 0.095f * S, UE_HALF_PI, Color);
			}
			DrawCapsule(Geometry, Out, Layer, O + FVector2f(-0.27f, 0.10f) * S, 0.30f * S, 0.11f * S, UE_HALF_PI - 0.62f, Color);
		}
	}

	TFunction<bool(FTOLAxeHudState&)> Source;
	FText KeyHint;
	FTOLAxeHudState State;
	FSlateBrush Capsule;
	TSharedPtr<FActiveTimerHandle> Timer;
	double ToggleTime = -1.0;
};

UTOLAxeHud::UTOLAxeHud()
{
	SetVisibilityInternal(ESlateVisibility::HitTestInvisible);
	KeyHint = LOCTEXT("KeyHint", "SCROLL");
}

TSharedRef<SWidget> UTOLAxeHud::RebuildWidget()
{
	Hud = SNew(STOLAxeHud);
	return Hud.ToSharedRef();
}

void UTOLAxeHud::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	if (!Hud.IsValid()) return;
	TFunction<bool(FTOLAxeHudState&)> Source;
	if (!IsDesignTime())
	{
		TWeakObjectPtr<UTOLAxeHud> WeakThis(this);
		Source = [WeakThis](FTOLAxeHudState& Out) -> bool
		{
			const UTOLAxeHud* Self = WeakThis.Get();
			const APlayerController* PC = Self ? Self->GetOwningPlayer() : nullptr;
			const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
			if (!Pawn) return false;
			Out.bInHand = TOLIsAxeInHand(Pawn);
			Out.MaxDurability = Self->MaxDurability;
			if (const UTOLCutTraceComponent* Cut = Pawn->FindComponentByClass<UTOLCutTraceComponent>())
			{
				Out.bHasAxe = Cut->AxeData.DataTable && !Cut->AxeData.RowName.IsNone() &&
					Cut->AxeData.DataTable->GetRowMap().Contains(Cut->AxeData.RowName);
				if (Out.bHasAxe) ReadAxeRow(Cut->AxeData, Out.Name, Out.Level, Out.MaxDurability);
				Out.Durability = float(Cut->ToolDurability);
				Out.MaxDurability = FMath::Max(Out.MaxDurability, Out.Durability);
			}
			return true;
		};
	}
	Hud->SetSource(MoveTemp(Source), KeyHint);
}

void UTOLAxeHud::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Hud.Reset();
}

#if WITH_EDITOR
const FText UTOLAxeHud::GetPaletteCategory()
{
	return LOCTEXT("Category", "Tree of Legends");
}
#endif

#undef LOCTEXT_NAMESPACE
