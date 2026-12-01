#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "TOLFallDamageComponent.generated.h"

/**
 * Fall damage and death for a player character.
 *
 * - The machine that moves the character (the owning client, or the host for its own pawn) measures each fall from its
 *   highest point to the landing. Movement is client authoritative in this project, so a client reports the height
 *   with ServerReportFall; the server decides the damage, writes Health in BPC_PlayerStats and tells the owner.
 * - Fall >= MinFallCm: -FallDamage HP; fall >= LethalFallCm: -LethalFallDamage HP and the player dies.
 * - Health <= 0 (from a fall or anything else that lowers it on the server): the player dies - drops what the hand
 *   holds, cannot move or use the hands - and after RespawnDelay comes back at a PlayerStart with full health.
 *   Money, axe and the rest of the stats stay (the pawn is kept, only moved).
 * Added at runtime to every player character by UTOLFallDamageSubsystem (server), replicated to the clients.
 */
UCLASS(ClassGroup=(TreeOfLegends), meta=(BlueprintSpawnableComponent))
class TREE_OF_LEGENDS_API UTOLFallDamageComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTOLFallDamageComponent();

	/** Falls at least this high (cm, highest point to landing) hurt. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TOL|Fall Damage", meta=(ClampMin="0"))
	float MinFallCm = 300.f;

	/** HP lost by a fall of MinFallCm or more (below LethalFallCm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TOL|Fall Damage", meta=(ClampMin="0"))
	float FallDamage = 50.f;

	/** Falls higher than this (cm) are deadly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TOL|Fall Damage", meta=(ClampMin="0"))
	float LethalFallCm = 600.f;

	/** HP lost by a fall above LethalFallCm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TOL|Fall Damage", meta=(ClampMin="0"))
	float LethalFallDamage = 100.f;

	/** A fall above LethalFallCm kills even with more health than LethalFallDamage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TOL|Fall Damage")
	bool bLethalFallAlwaysKills = true;

	/** Seconds from death to respawn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TOL|Fall Damage", meta=(ClampMin="0.5"))
	float RespawnDelay = 5.f;

	/** HP a fall of this height costs (0 = harmless). */
	UFUNCTION(BlueprintPure, Category="TOL|Fall Damage")
	float DamageForFall(float FallCm) const;

	UFUNCTION(BlueprintPure, Category="TOL|Fall Damage")
	bool IsDead() const { return bDead; }

	/** Last fall measured on this machine (owner) or applied (server), in cm; for tests and the HUD. */
	UPROPERTY(BlueprintReadOnly, Category="TOL|Fall Damage")
	float LastFallCm = 0.f;

	/** Server: applies a fall of this height to the character (what a landing does). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="TOL|Fall Damage")
	void ApplyFall(float FallCm);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	UPROPERTY(ReplicatedUsing=OnRep_Dead)
	bool bDead = false;

	UFUNCTION()
	void OnRep_Dead();

	UFUNCTION(Server, Reliable)
	void ServerReportFall(float FallCm);

	UFUNCTION(Client, Reliable)
	void ClientHealthChanged(float NewHealth, float Damage, float FallCm);

	UFUNCTION(Client, Reliable)
	void ClientRespawned(FVector_NetQuantize10 Location, FRotator Rotation, float NewHealth);

	void TickFallTracking(float DeltaTime);
	void TickServerHealth();
	void Die(const FString& Reason);
	void Respawn();
	void ApplyDeadState(bool bNowDead);
	void ResetFallTracking();

	bool bFalling = false;
	float ApexZ = 0.f;
	float LastZ = 0.f;
	bool bSeenAlive = false;
	double LastFallTime = -10.0;
	float SinceHealthCheck = 0.f;
	FTimerHandle RespawnTimer;
};

/** Server / listen host: gives every player character a replicated UTOLFallDamageComponent (B_Character stays as is). */
UCLASS()
class TREE_OF_LEGENDS_API UTOLFallDamageSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	float SinceCheck = 1.f;
};
