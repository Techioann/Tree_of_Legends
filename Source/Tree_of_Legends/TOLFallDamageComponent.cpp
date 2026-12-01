#include "TOLFallDamageComponent.h"

#include "TOLCenterHint.h"
#include "TOLGrabComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogTOLFall, Log, All);

namespace
{
	// BPC_PlayerStats is a Blueprint component; its variables are read and written by name.
	const FName HealthName(TEXT("Health"));
	const FName MaxHealthName(TEXT("Max Health"));
	constexpr float DefaultMaxHealth = 100.f;
	constexpr float MaxReportedFallCm = 100000.f;

	FNumericProperty* FindNumeric(const UObject* Object, FName Name)
	{
		return Object ? CastField<FNumericProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
	}

	UObject* FindStats(const AActor* Owner)
	{
		if (!Owner) return nullptr;
		for (UActorComponent* Component : Owner->GetComponents())
			if (FindNumeric(Component, HealthName) && FindNumeric(Component, MaxHealthName)) return Component;
		return nullptr;
	}

	bool ReadStat(const UObject* Object, FName Name, double& Out)
	{
		const FNumericProperty* Property = FindNumeric(Object, Name);
		if (!Property) return false;
		const void* Value = Property->ContainerPtrToValuePtr<void>(Object);
		Out = Property->IsFloatingPoint() ? Property->GetFloatingPointPropertyValue(Value) : double(Property->GetSignedIntPropertyValue(Value));
		return FMath::IsFinite(Out);
	}

	void WriteStat(UObject* Object, FName Name, double Value)
	{
		const FNumericProperty* Property = FindNumeric(Object, Name);
		if (!Property) return;
		void* Target = Property->ContainerPtrToValuePtr<void>(Object);
		if (Property->IsFloatingPoint()) Property->SetFloatingPointPropertyValue(Target, Value);
		else Property->SetIntPropertyValue(Target, int64(FMath::RoundToInt64(Value)));
	}

	double MaxHealthOf(const UObject* Stats)
	{
		double Max = 0.0;
		return ReadStat(Stats, MaxHealthName, Max) && Max > 0.0 ? Max : double(DefaultMaxHealth);
	}
}

UTOLFallDamageComponent::UTOLFallDamageComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	SetIsReplicatedByDefault(true);
}

void UTOLFallDamageComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UTOLFallDamageComponent, bDead);
}

void UTOLFallDamageComponent::BeginPlay()
{
	Super::BeginPlay();
	ResetFallTracking();
}

void UTOLFallDamageComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(RespawnTimer);
	Super::EndPlay(Reason);
}

float UTOLFallDamageComponent::DamageForFall(float FallCm) const
{
	if (!FMath::IsFinite(FallCm)) return 0.f;
	if (FallCm >= LethalFallCm) return LethalFallDamage;
	if (FallCm >= MinFallCm) return FallDamage;
	return 0.f;
}

void UTOLFallDamageComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (Pawn && Pawn->IsLocallyControlled()) TickFallTracking(DeltaTime);
	if (GetOwnerRole() == ROLE_Authority)
	{
		SinceHealthCheck += DeltaTime;
		if (SinceHealthCheck >= .25f) { SinceHealthCheck = 0.f; TickServerHealth(); }
	}
}

void UTOLFallDamageComponent::ResetFallTracking()
{
	bFalling = false;
	const AActor* Owner = GetOwner();
	LastZ = ApexZ = Owner ? float(Owner->GetActorLocation().Z) : 0.f;
}

// The moving machine: highest point of the fall -> landing. A jump on flat ground is a "fall" of ~0.5 m.
void UTOLFallDamageComponent::TickFallTracking(float DeltaTime)
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const UCharacterMovementComponent* Move = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Move || bDead || Move->MovementMode == MOVE_None) { ResetFallTracking(); return; }
	const float Z = float(Character->GetActorLocation().Z);
	// A teleport (respawn, a test, a save being loaded) is not a fall: start measuring again from where it put us.
	const float MaxStep = FMath::Max(100.f, FMath::Abs(float(Move->Velocity.Z)) * DeltaTime * 2.f + 50.f);
	const bool bTeleported = FMath::Abs(Z - LastZ) > MaxStep;
	LastZ = Z;
	if (Move->IsFalling())
	{
		if (!bFalling || bTeleported) ApexZ = Z;
		bFalling = true;
		ApexZ = FMath::Max(ApexZ, Z);
		return;
	}
	if (!bFalling) return;
	bFalling = false;
	// Only a landing on ground hurts; into water (swimming) it does not.
	if (!Move->IsMovingOnGround() || bTeleported) return;
	const float FallCm = ApexZ - Z;
	if (DamageForFall(FallCm) <= 0.f) return;
	LastFallCm = FallCm;
	if (GetOwnerRole() == ROLE_Authority) ApplyFall(FallCm);
	else ServerReportFall(FallCm);
}

void UTOLFallDamageComponent::ServerReportFall_Implementation(float FallCm)
{
	ApplyFall(FallCm);
}

void UTOLFallDamageComponent::ApplyFall(float FallCm)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	const FString Name = GetNameSafe(GetOwner());
	if (bDead) { UE_LOG(LogTOLFall, Log, TEXT("Fall damage rejected: %s is dead."), *Name); return; }
	if (!FMath::IsFinite(FallCm) || FallCm < 0.f || FallCm > MaxReportedFallCm)
	{ UE_LOG(LogTOLFall, Warning, TEXT("Fall damage rejected: %s reported an invalid fall (%f cm)."), *Name, FallCm); return; }
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (Now - LastFallTime < .2) { UE_LOG(LogTOLFall, Log, TEXT("Fall damage rejected: %s landed twice within 0.2 s."), *Name); return; }
	LastFallTime = Now;
	LastFallCm = FallCm;
	const float Damage = DamageForFall(FallCm);
	if (Damage <= 0.f) return;
	UObject* Stats = FindStats(GetOwner());
	double Health = 0.0;
	if (!ReadStat(Stats, HealthName, Health))
	{ UE_LOG(LogTOLFall, Warning, TEXT("Fall damage rejected: %s has no BPC_PlayerStats Health."), *Name); return; }
	double NewHealth = FMath::Max(0.0, Health - Damage);
	if (FallCm >= LethalFallCm && bLethalFallAlwaysKills) NewHealth = 0.0;
	WriteStat(Stats, HealthName, NewHealth);
	if (NewHealth > 0.0) bSeenAlive = true;
	UE_LOG(LogTOLFall, Log, TEXT("Fall damage: %s fell %.2f m -> -%.0f HP (%.0f -> %.0f)."), *Name, FallCm / 100.f, Damage, Health, NewHealth);
	ClientHealthChanged(float(NewHealth), Damage, FallCm);
	if (NewHealth <= 0.0) Die(FString::Printf(TEXT("fell %.2f m"), FallCm / 100.f));
}

void UTOLFallDamageComponent::ClientHealthChanged_Implementation(float NewHealth, float Damage, float FallCm)
{
	// The owner's copy of BPC_PlayerStats (HUD bar, save) follows the server's value.
	if (GetOwnerRole() != ROLE_Authority) WriteStat(FindStats(GetOwner()), HealthName, NewHealth);
	LastFallCm = FallCm;
	if (NewHealth > 0.f)
	{
		FNumberFormattingOptions Whole; Whole.SetMaximumFractionalDigits(0);
		UTOLCenterHint::Show(Cast<APawn>(GetOwner()), FText::Format(NSLOCTEXT("TOLFall", "FallDamage", "Fall damage  -{0} HP"),
			FText::AsNumber(FMath::RoundToInt(Damage), &Whole)), 2.f);
	}
}

void UTOLFallDamageComponent::TickServerHealth()
{
	if (bDead) return;
	double Health = 0.0;
	if (!ReadStat(FindStats(GetOwner()), HealthName, Health)) return;
	// Only after the player had health once: a pawn whose stats are still being set up is not dead.
	if (Health > 0.0) { bSeenAlive = true; return; }
	if (bSeenAlive) Die(TEXT("health reached 0"));
}

void UTOLFallDamageComponent::Die(const FString& Reason)
{
	if (bDead || GetOwnerRole() != ROLE_Authority) return;
	bDead = true;
	UE_LOG(LogTOLFall, Log, TEXT("Player died: %s (%s) - respawn in %.0f s."), *GetNameSafe(GetOwner()), *Reason, RespawnDelay);
	// The hands let go (the owner's carry ends when HeldComponent replicates as empty).
	if (UTOLGrabComponent* Grab = GetOwner()->FindComponentByClass<UTOLGrabComponent>()) Grab->ReleaseGrab();
	ApplyDeadState(true);
	GetOwner()->ForceNetUpdate();
	GetWorld()->GetTimerManager().SetTimer(RespawnTimer, this, &UTOLFallDamageComponent::Respawn, FMath::Max(.5f, RespawnDelay), false);
}

void UTOLFallDamageComponent::OnRep_Dead()
{
	ApplyDeadState(bDead);
}

// Every machine: a dead player stands still and has no hands (pawn input off on the owner; menus stay usable).
void UTOLFallDamageComponent::ApplyDeadState(bool bNowDead)
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	UCharacterMovementComponent* Move = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Character || !Move) return;
	if (bNowDead)
	{
		// In the air (health lost by something else mid-jump): let gravity bring the body down, only the input stops.
		if (!Move->IsFalling())
		{
			Move->StopMovementImmediately();
			Move->DisableMovement();
		}
	}
	else if (Move->MovementMode == MOVE_None) Move->SetMovementMode(MOVE_Walking);
	ResetFallTracking();
	if (!Character->IsLocallyControlled()) return;
	APlayerController* PC = Cast<APlayerController>(Character->GetController());
	if (!PC) return;
	if (bNowDead)
	{
		if (UTOLGrabComponent* Grab = Character->FindComponentByClass<UTOLGrabComponent>()) Grab->ReleaseGrab();
		Character->DisableInput(PC);
		// Counts down every second (5, 4, 3 ...) until the respawn; stops by itself once alive again.
		UWorld* World = GetWorld();
		if (!World) return;
		const double RespawnAt = World->GetTimeSeconds() + FMath::Max(.5f, RespawnDelay);
		TSharedRef<FTimerHandle> Countdown = MakeShared<FTimerHandle>();
		TWeakObjectPtr<UTOLFallDamageComponent> WeakThis(this);
		auto ShowCountdown = [WeakThis, RespawnAt, Countdown]()
		{
			UTOLFallDamageComponent* Self = WeakThis.Get();
			UWorld* W = Self ? Self->GetWorld() : nullptr;
			const int32 Left = W ? FMath::CeilToInt(float(RespawnAt - W->GetTimeSeconds()) - .05f) : 0;
			if (!Self || !W || !Self->bDead || Left <= 0)
			{
				if (W) W->GetTimerManager().ClearTimer(*Countdown);
				return;
			}
			UTOLCenterHint::Show(Cast<APawn>(Self->GetOwner()), FText::Format(NSLOCTEXT("TOLFall", "Died", "You died — respawning in {0} s"),
				FText::AsNumber(Left)), 1.2f);
			UE_LOG(LogTOLFall, Verbose, TEXT("Respawn countdown: %s %d s."), *GetNameSafe(Self->GetOwner()), Left);
		};
		ShowCountdown();
		World->GetTimerManager().SetTimer(*Countdown, FTimerDelegate::CreateLambda(ShowCountdown), 1.f, true);
	}
	else Character->EnableInput(PC);
}

void UTOLFallDamageComponent::Respawn()
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!bDead || !Character || GetOwnerRole() != ROLE_Authority) return;
	AController* Controller = Character->GetController();
	AGameModeBase* GameMode = GetWorld()->GetAuthGameMode();
	const AActor* Start = GameMode && Controller ? GameMode->FindPlayerStart(Controller) : nullptr;
	const FVector Location = Start ? Start->GetActorLocation() : Character->GetActorLocation();
	const FRotator Rotation = Start ? FRotator(0.f, Start->GetActorRotation().Yaw, 0.f) : Character->GetActorRotation();
	UObject* Stats = FindStats(Character);
	const double MaxHealth = MaxHealthOf(Stats);
	WriteStat(Stats, HealthName, MaxHealth);
	bDead = false;
	ApplyDeadState(false);
	// The pawn is kept (money, axe and stats live on it): it is only moved. Movement is client authoritative, so the
	// owner moves itself too (ClientRespawned); TeleportTo finds a free spot next to the start if someone stands there.
	Character->TeleportTo(Location, Rotation);
	ResetFallTracking();
	GetOwner()->ForceNetUpdate();
	UE_LOG(LogTOLFall, Log, TEXT("Player respawned: %s at %s (%.0f HP)."), *GetNameSafe(Character), *GetNameSafe(Start), MaxHealth);
	ClientRespawned(Character->GetActorLocation(), Rotation, float(MaxHealth));
}

void UTOLFallDamageComponent::ClientRespawned_Implementation(FVector_NetQuantize10 Location, FRotator Rotation, float NewHealth)
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character) return;
	if (GetOwnerRole() != ROLE_Authority)
	{
		WriteStat(FindStats(Character), HealthName, NewHealth);
		Character->TeleportTo(Location, Rotation);
		if (UCharacterMovementComponent* Move = Character->GetCharacterMovement()) Move->Velocity = FVector::ZeroVector;
		ApplyDeadState(false); // also when bDead's replication arrives after this call
	}
	if (APlayerController* PC = Cast<APlayerController>(Character->GetController())) PC->SetControlRotation(Rotation);
	ResetFallTracking();
	UTOLCenterHint::Show(Character, NSLOCTEXT("TOLFall", "Respawned", "Respawned"), 1.5f);
}

#if !UE_BUILD_SHIPPING
// Development / tests: "TOL.SetHealth <hp>" writes Health of every player character in the world it runs in (clamped to
// 0..Max Health). Writes the variable directly: BPC_PlayerStats' Health Increase also updates W_HUD, which only the local
// player's copy has ("Accessed None ... WBP_HUD" on the others). A client changes only its own copy; the server decides.
static FAutoConsoleCommandWithWorldAndArgs GTOLSetHealthCommand(
	TEXT("TOL.SetHealth"),
	TEXT("TOL.SetHealth <hp> - sets Health of every player character in this world (development only)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World || Args.IsEmpty() || !Args[0].IsNumeric()) { UE_LOG(LogTOLFall, Warning, TEXT("TOL.SetHealth rejected: usage TOL.SetHealth <hp>.")); return; }
		const double Wanted = FCString::Atod(*Args[0]);
		int32 Count = 0;
		for (TActorIterator<ACharacter> It(World); It; ++It)
		{
			UObject* Stats = FindStats(*It);
			if (!Stats) continue;
			WriteStat(Stats, HealthName, FMath::Clamp(Wanted, 0.0, MaxHealthOf(Stats)));
			++Count;
		}
		UE_LOG(LogTOLFall, Log, TEXT("TOL.SetHealth %.0f: %d characters (%s)."), Wanted, Count, *GetNameSafe(World));
	}));
#endif

// ---------------------------------------------------------------------------------------------------------------
// Subsystem (server / listen host)

bool UTOLFallDamageSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UTOLFallDamageSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTOLFallDamageSubsystem, STATGROUP_Tickables);
}

void UTOLFallDamageSubsystem::Tick(float DeltaTime)
{
	SinceCheck += DeltaTime;
	if (SinceCheck < .25f) return;
	SinceCheck = 0.f;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return; // clients get the component through replication
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		ACharacter* Character = It->Get() ? Cast<ACharacter>(It->Get()->GetPawn()) : nullptr;
		if (!Character || Character->FindComponentByClass<UTOLFallDamageComponent>()) continue;
		UTOLFallDamageComponent* Fall = NewObject<UTOLFallDamageComponent>(Character, TEXT("TOLFallDamage"));
		Fall->SetIsReplicated(true);
		Character->AddInstanceComponent(Fall);
		Fall->RegisterComponent();
	}
}
