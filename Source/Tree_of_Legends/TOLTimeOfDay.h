#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "Subsystems/WorldSubsystem.h"
#include "TOLTimeOfDay.generated.h"

class UDirectionalLightComponent;
class UExponentialHeightFogComponent;
class USkyLightComponent;

/**
 * Day and night. One per game world, spawned by UTOLTimeOfDaySubsystem on the server (or standalone) and replicated.
 *
 * The time is not sent every frame: the server replicates an anchor (the hour at a moment of the synchronized server
 * clock, AGameStateBase::GetServerWorldTimeSeconds) and the day length; every machine computes the same hour from it
 * and moves its own sun locally, so the sky is smooth and the same for all players.
 *
 * Lighting: the level's sun (the DirectionalLight used as the atmosphere sun light) turns around the sky - rises at
 * 06:00 in the east, highest at 12:00, sets at 18:00. After dusk the same light becomes a dim, bluish moon on the
 * opposite side (switched while its brightness is zero). The SkyLight captures the sky in real time and the height
 * fog darkens at night. Day length: TOL.DayLengthMinutes (default 24 real minutes). Set the hour: TOL.SetTime <hour>.
 * The hour is stored in the save slot (UTOLSaveGame::TimeOfDayHours).
 */
UCLASS(NotBlueprintable)
class TREE_OF_LEGENDS_API ATOLTimeOfDay : public AInfo
{
	GENERATED_BODY()
public:
	ATOLTimeOfDay();

	/** The day/night actor of this world, or null (main menu, not replicated yet). */
	static ATOLTimeOfDay* Get(const UObject* WorldContext);

	/** Hour of the day, 0..24 (14.5 = 14:30). */
	UFUNCTION(BlueprintPure, Category="Time of Day")
	double GetHours() const;

	/** "14:30". */
	UFUNCTION(BlueprintPure, Category="Time of Day")
	FText GetClockText() const;

	/** 0 = full day, 1 = full night (sun well below the horizon). */
	UFUNCTION(BlueprintPure, Category="Time of Day")
	float GetNightAmount() const { return NightAmount; }

	/** Server only: jump to an hour (0..24). Clients follow through replication. */
	UFUNCTION(BlueprintCallable, Category="Time of Day")
	void SetHours(double Hours);

	/** Real minutes for one game day (24 game hours). Server only; replicated. */
	UFUNCTION(BlueprintCallable, Category="Time of Day")
	void SetDayLengthMinutes(float Minutes);

	UFUNCTION(BlueprintPure, Category="Time of Day")
	float GetDayLengthMinutes() const { return DayLengthMinutes; }

	/** Sun elevation above the horizon in degrees (negative at night). */
	UFUNCTION(BlueprintPure, Category="Time of Day")
	float GetSunElevationDegrees() const { return SunElevationDeg; }

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Hour of the day at AnchorServerTime. */
	UPROPERTY(Replicated)
	double AnchorHours = 8.0;

	/** AGameStateBase::GetServerWorldTimeSeconds when the anchor was set. */
	UPROPERTY(Replicated)
	double AnchorServerTime = 0.0;

	UPROPERTY(Replicated)
	float DayLengthMinutes = 24.f;

	double ServerNow() const;
	void FindLights();
	void ApplyLighting(double Hours);
	void RestoreLighting();

	struct FOriginalLight
	{
		TWeakObjectPtr<UDirectionalLightComponent> Sun;
		float SunIntensity = 10.f;
		FLinearColor SunColor = FLinearColor::White;
		FRotator SunRotation = FRotator::ZeroRotator;
		uint8 SunMobility = 0;
		TWeakObjectPtr<USkyLightComponent> Sky;
		bool bSkyRealTime = false;
		TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
		FLinearColor FogInscattering = FLinearColor::White;
	};
	FOriginalLight Original;
	bool bLightsFound = false;
	float NightAmount = 0.f;
	float SunElevationDeg = 0.f;
	float CheckDayLengthIn = 0.f;
	/** SetHours ran before BeginPlay (a loaded save): keep that hour instead of TOL.StartHour. */
	bool bAnchorSet = false;
};

/** Spawns ATOLTimeOfDay in game worlds (server / standalone), except the main menu map. */
UCLASS()
class TREE_OF_LEGENDS_API UTOLTimeOfDaySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** Server: the world's day/night actor, spawned now if missing (null on clients and in the main menu). */
	static ATOLTimeOfDay* GetOrSpawn(UWorld* World);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	friend class ATOLTimeOfDay;
	/** Set by the actor's BeginPlay on every machine (clients too, once it has replicated). */
	TWeakObjectPtr<ATOLTimeOfDay> Current;
};
