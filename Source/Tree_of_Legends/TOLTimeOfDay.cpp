#include "TOLTimeOfDay.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogTOLTime, Log, All);

static TAutoConsoleVariable<float> CVarTOLDayLengthMinutes(
	TEXT("TOL.DayLengthMinutes"), 24.f,
	TEXT("Real minutes for one game day (24 game hours). Server / host only; clients follow."));

static TAutoConsoleVariable<float> CVarTOLStartHour(
	TEXT("TOL.StartHour"), 8.f,
	TEXT("Hour of the day when a new game world starts (a loaded save keeps its own hour)."));

static TAutoConsoleVariable<float> CVarTOLSunriseHour(
	TEXT("TOL.SunriseHour"), 5.f,
	TEXT("Hour when the sun rises (sun on the horizon)."));

static TAutoConsoleVariable<float> CVarTOLSunsetHour(
	TEXT("TOL.SunsetHour"), 22.f,
	TEXT("Hour when the sun sets (sun on the horizon). The sun is highest halfway between sunrise and sunset."));

static FAutoConsoleCommandWithWorldAndArgs GTOLSetTimeCommand(
	TEXT("TOL.SetTime"),
	TEXT("TOL.SetTime <hour 0-24>: jump to that time of day (server / host only)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World || Args.IsEmpty()) return;
		if (World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogTOLTime, Warning, TEXT("Time of day: TOL.SetTime rejected: only the host can change the time."));
			return;
		}
		if (ATOLTimeOfDay* Time = UTOLTimeOfDaySubsystem::GetOrSpawn(World)) Time->SetHours(FCString::Atod(*Args[0]));
	}));

namespace
{
	// Sun path: rises at TOL.SunriseHour (05:00), highest halfway (13:30, this many degrees above the horizon), sets at
	// TOL.SunsetHour (22:00).
	constexpr double NoonElevationDeg = 60.0;
	// Marks the level's sun as having been the atmosphere sun light (the moon is not one; see ApplyLighting).
	const FName AtmosphereSunTag(TEXT("TOL_AtmosphereSun"));

	/** Angle of the sun on its circle: 0 = sunrise, pi/2 = highest, pi = sunset, 3pi/2 = lowest (middle of the night).
	 * Day and night get their own speed, so a long summer day and a short night still join smoothly. */
	double SunAngle(double Hours)
	{
		double Rise = FMath::Fmod(FMath::Fmod(double(CVarTOLSunriseHour.GetValueOnGameThread()), 24.0) + 24.0, 24.0);
		double Day = FMath::Fmod(double(CVarTOLSunsetHour.GetValueOnGameThread()) - Rise + 48.0, 24.0);
		if (!FMath::IsFinite(Rise) || !FMath::IsFinite(Day) || Day < .5 || Day > 23.5) { Rise = 5.0; Day = 17.0; }
		const double SinceRise = FMath::Fmod(Hours - Rise + 48.0, 24.0);
		return SinceRise <= Day ? SinceRise / Day * UE_DOUBLE_PI
			: UE_DOUBLE_PI + (SinceRise - Day) / (24.0 - Day) * UE_DOUBLE_PI;
	}
	// Below this sun elevation the light is the moon (both are at zero brightness there, so the switch is invisible).
	constexpr float MoonSwitchDeg = -6.f;
	constexpr float MoonLux = 0.35f;
	const FLinearColor MoonColor(0.55f, 0.66f, 1.f);
	// Height fog brightness at full night (fraction of the level's value).
	constexpr float NightFogScale = 0.04f;

	float Ramp(float From, float To, float X) { return FMath::SmoothStep(0.f, 1.f, (X - From) / (To - From)); }
}

ATOLTimeOfDay::ATOLTimeOfDay()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);
	// Only the anchor replicates, when it changes (ForceNetUpdate); the hour is computed locally every frame.
	SetNetUpdateFrequency(1.f);
	SetMinNetUpdateFrequency(.2f);
}

ATOLTimeOfDay* ATOLTimeOfDay::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UTOLTimeOfDaySubsystem* Subsystem = World ? World->GetSubsystem<UTOLTimeOfDaySubsystem>() : nullptr;
	return Subsystem ? Subsystem->Current.Get() : nullptr;
}

void ATOLTimeOfDay::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ATOLTimeOfDay, AnchorHours);
	DOREPLIFETIME(ATOLTimeOfDay, AnchorServerTime);
	DOREPLIFETIME(ATOLTimeOfDay, DayLengthMinutes);
}

void ATOLTimeOfDay::BeginPlay()
{
	Super::BeginPlay();
	if (UTOLTimeOfDaySubsystem* Subsystem = GetWorld()->GetSubsystem<UTOLTimeOfDaySubsystem>()) Subsystem->Current = this;
	if (HasAuthority())
	{
		DayLengthMinutes = FMath::Clamp(CVarTOLDayLengthMinutes.GetValueOnGameThread(), .1f, 24.f * 60.f);
		if (!bAnchorSet) SetHours(CVarTOLStartHour.GetValueOnGameThread());
	}
	ApplyLighting(GetHours());
}

void ATOLTimeOfDay::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RestoreLighting();
	Super::EndPlay(EndPlayReason);
}

double ATOLTimeOfDay::ServerNow() const
{
	const UWorld* World = GetWorld();
	if (!World) return 0.0;
	if (const AGameStateBase* GameState = World->GetGameState()) return GameState->GetServerWorldTimeSeconds();
	return World->GetTimeSeconds();
}

double ATOLTimeOfDay::GetHours() const
{
	const double DaySeconds = FMath::Max(double(DayLengthMinutes), .1) * 60.0;
	const double Elapsed = FMath::Max(ServerNow() - AnchorServerTime, 0.0);
	return FMath::Fmod(AnchorHours + Elapsed * 24.0 / DaySeconds, 24.0);
}

FText ATOLTimeOfDay::GetClockText() const
{
	const int32 Minutes = FMath::FloorToInt32(GetHours() * 60.0) % (24 * 60);
	return FText::FromString(FString::Printf(TEXT("%02d:%02d"), Minutes / 60, Minutes % 60));
}

void ATOLTimeOfDay::SetHours(double Hours)
{
	if (!HasAuthority())
	{
		UE_LOG(LogTOLTime, Warning, TEXT("Time of day: SetHours rejected: not the server."));
		return;
	}
	if (!FMath::IsFinite(Hours)) return;
	AnchorHours = FMath::Fmod(FMath::Fmod(Hours, 24.0) + 24.0, 24.0);
	AnchorServerTime = ServerNow();
	bAnchorSet = true;
	ForceNetUpdate();
	UE_LOG(LogTOLTime, Log, TEXT("Time of day: set to %s (day = %.1f min)."), *GetClockText().ToString(), DayLengthMinutes);
}

void ATOLTimeOfDay::SetDayLengthMinutes(float Minutes)
{
	if (!HasAuthority() || !FMath::IsFinite(Minutes)) return;
	Minutes = FMath::Clamp(Minutes, .1f, 24.f * 60.f);
	if (FMath::IsNearlyEqual(Minutes, DayLengthMinutes)) return;
	// Keep the current hour; only the speed from now on changes.
	const double Now = GetHours();
	DayLengthMinutes = Minutes;
	SetHours(Now);
}

void ATOLTimeOfDay::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority())
	{
		CheckDayLengthIn -= DeltaSeconds;
		if (CheckDayLengthIn <= 0.f)
		{
			CheckDayLengthIn = 1.f;
			SetDayLengthMinutes(CVarTOLDayLengthMinutes.GetValueOnGameThread());
		}
	}
	ApplyLighting(GetHours());
}

void ATOLTimeOfDay::FindLights()
{
	bLightsFound = true;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		UDirectionalLightComponent* Light = Cast<UDirectionalLightComponent>(It->GetLightComponent());
		if (!Light) continue;
		if (!Original.Sun.IsValid() || Light->IsUsedAsAtmosphereSunLight()) Original.Sun = Light;
		if (Light->IsUsedAsAtmosphereSunLight()) break;
	}
	if (UDirectionalLightComponent* Sun = Original.Sun.Get())
	{
		Original.SunIntensity = Sun->Intensity;
		Original.SunColor = Sun->GetLightColor();
		Original.SunRotation = Sun->GetComponentRotation();
		Original.SunMobility = uint8(Sun->Mobility.GetValue());
		if (Sun->IsUsedAsAtmosphereSunLight()) Sun->ComponentTags.AddUnique(AtmosphereSunTag);
		// The sun turns all day: a Stationary light would keep shadows meant for one direction.
		if (Sun->Mobility != EComponentMobility::Movable) Sun->SetMobility(EComponentMobility::Movable);
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
		if (USkyLightComponent* Sky = It->GetLightComponent())
		{
			Original.Sky = Sky;
			Original.bSkyRealTime = Sky->bRealTimeCapture;
			// Ambient light from the sky as it is now (a captured daytime sky would light the night).
			if (!Sky->bRealTimeCapture) Sky->SetRealTimeCaptureEnabled(true);
			break;
		}
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
		if (UExponentialHeightFogComponent* Fog = It->GetComponent())
		{
			Original.Fog = Fog;
			Original.FogInscattering = Fog->FogInscatteringLuminance;
			break;
		}
	UE_LOG(LogTOLTime, Log, TEXT("Time of day: sun %s, sky light %s, fog %s."), *GetNameSafe(Original.Sun.Get() ? Original.Sun->GetOwner() : nullptr),
		*GetNameSafe(Original.Sky.Get() ? Original.Sky->GetOwner() : nullptr), *GetNameSafe(Original.Fog.Get() ? Original.Fog->GetOwner() : nullptr));
}

void ATOLTimeOfDay::ApplyLighting(double Hours)
{
	// Sun position: Angle 0 = sunrise (05:00), pi/2 = highest (13:30), pi = sunset (22:00).
	const double Angle = SunAngle(Hours);
	const double NoonRad = FMath::DegreesToRadians(NoonElevationDeg);
	const double SinA = FMath::Sin(Angle);
	SunElevationDeg = float(FMath::RadiansToDegrees(FMath::Asin(FMath::Sin(NoonRad) * SinA)));
	NightAmount = Ramp(-4.f, -12.f, SunElevationDeg);

	if (!bLightsFound) FindLights();
	UDirectionalLightComponent* Sun = Original.Sun.Get();
	if (!Sun) return;

	// The noon sun stands where the level's sun was placed (its compass direction); it rises on the right of it.
	const FRotator Yaw(0.0, Original.SunRotation.Yaw, 0.0);
	const FVector Forward = Yaw.RotateVector(FVector::ForwardVector); // where the level's light shone
	const FVector Right = Yaw.RotateVector(FVector::RightVector);
	FVector ToSun = (Right * FMath::Cos(Angle) + (-Forward * FMath::Cos(NoonRad) + FVector::UpVector * FMath::Sin(NoonRad)) * SinA).GetSafeNormal();

	const bool bMoon = SunElevationDeg < MoonSwitchDeg;
	// Twilight: a sun below the horizon would light only the underside of the world (pitch black dusk and dawn), so
	// its light stays just above the horizon in the same compass direction while it fades out.
	constexpr double TwilightLightDeg = 2.0;
	if (!bMoon && SunElevationDeg < TwilightLightDeg)
	{
		const FVector Flat = FVector(ToSun.X, ToSun.Y, 0.0).GetSafeNormal();
		const double E = FMath::DegreesToRadians(TwilightLightDeg);
		if (!Flat.IsNearlyZero()) ToSun = Flat * FMath::Cos(E) + FVector::UpVector * FMath::Sin(E);
	}
	const FVector LightDirection = bMoon ? ToSun : -ToSun; // the moon is opposite the sun
	// Both are dark at the switch; the sun fades out linearly (a smooth step left whole minutes of black twilight)
	// and the moon comes up within 2 degrees.
	const float Intensity = bMoon
		? MoonLux * Ramp(-MoonSwitchDeg, -MoonSwitchDeg + 2.f, -SunElevationDeg)
		: Original.SunIntensity * FMath::Clamp((SunElevationDeg - MoonSwitchDeg) / (3.f - MoonSwitchDeg), 0.f, 1.f); // fades through sunset
	Sun->SetWorldRotation(LightDirection.Rotation());
	if (!FMath::IsNearlyEqual(Sun->Intensity, Intensity, 1.e-4f)) Sun->SetIntensity(Intensity);
	const FLinearColor Color = bMoon ? MoonColor : Original.SunColor;
	if (!Sun->GetLightColor().Equals(Color)) Sun->SetLightColor(Color);
	// The moon stands low over the opposite horizon right after dusk. As the atmosphere sun light it would paint a
	// sunrise sky there (and auto exposure brightens it to morning), so at night the sky gets no light and stays dark.
	if (Sun->ComponentHasTag(AtmosphereSunTag) && Sun->IsUsedAsAtmosphereSunLight() == bMoon) Sun->SetAtmosphereSunLight(!bMoon);

	if (UExponentialHeightFogComponent* Fog = Original.Fog.Get())
	{
		const FLinearColor Inscattering = Original.FogInscattering * FMath::Lerp(1.f, NightFogScale, NightAmount);
		if (!Fog->FogInscatteringLuminance.Equals(Inscattering, 1.e-4f)) Fog->SetFogInscatteringColor(Inscattering);
	}
}

void ATOLTimeOfDay::RestoreLighting()
{
	if (UDirectionalLightComponent* Sun = Original.Sun.Get())
	{
		Sun->SetWorldRotation(Original.SunRotation);
		Sun->SetIntensity(Original.SunIntensity);
		Sun->SetLightColor(Original.SunColor);
		Sun->SetMobility(EComponentMobility::Type(Original.SunMobility));
		if (Sun->ComponentHasTag(AtmosphereSunTag))
		{
			Sun->SetAtmosphereSunLight(true);
			Sun->ComponentTags.Remove(AtmosphereSunTag);
		}
	}
	if (USkyLightComponent* Sky = Original.Sky.Get()) Sky->SetRealTimeCaptureEnabled(Original.bSkyRealTime);
	if (UExponentialHeightFogComponent* Fog = Original.Fog.Get()) Fog->SetFogInscatteringColor(Original.FogInscattering);
	Original = FOriginalLight();
	bLightsFound = false;
}

bool UTOLTimeOfDaySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UTOLTimeOfDaySubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	GetOrSpawn(&InWorld);
}

ATOLTimeOfDay* UTOLTimeOfDaySubsystem::GetOrSpawn(UWorld* World)
{
	UTOLTimeOfDaySubsystem* Subsystem = World ? World->GetSubsystem<UTOLTimeOfDaySubsystem>() : nullptr;
	if (!Subsystem) return nullptr;
	if (ATOLTimeOfDay* Existing = Subsystem->Current.Get()) return Existing;
	if (World->GetNetMode() == NM_Client) return nullptr;
	// The main menu has its own fixed backdrop lighting.
	if (FPackageName::GetShortName(UWorld::RemovePIEPrefix(World->GetOutermost()->GetName())) == TEXT("Menu")) return nullptr;
	FActorSpawnParameters Params;
	Params.Name = TEXT("TOL_TimeOfDay");
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	ATOLTimeOfDay* Time = World->SpawnActor<ATOLTimeOfDay>(Params);
	if (Time) Subsystem->Current = Time; // BeginPlay may run later (spawned before the world begins play)
	return Time;
}
