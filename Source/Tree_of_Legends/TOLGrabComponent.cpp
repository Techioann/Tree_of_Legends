#include "TOLGrabComponent.h"
#include "TOLCutFragment.h"
#include "TOLSprintComponent.h"
#include "TOLCenterHint.h"
#include "TOLHand.h"
#include "TOLCutMeshData.h"
#include "Net/UnrealNetwork.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Character.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputModifiers.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "Containers/Ticker.h"
#include "TOLRemotePlayerSmoothing.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "PhysicsEngine/PhysicsHandleComponent.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogTOLGrab, Log, All);

static void UpdateLiftedCollision(UPrimitiveComponent* Body);

UTOLGrabComponent::UTOLGrabComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	// Multiplayer: a client's grab runs through this component's server RPCs.
	SetIsReplicatedByDefault(true);
}

void UTOLGrabComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UTOLGrabComponent, HeldComponent, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UTOLGrabComponent, HeldMassKg, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UTOLGrabComponent, ShareCount, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UTOLGrabComponent, ShareRequired, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UTOLGrabComponent, bLifted, COND_OwnerOnly);
	DOREPLIFETIME(UTOLGrabComponent, LiftedBody);
}

int32 UTOLGrabComponent::PlayersNeeded(float MassKg) const
{
	if (!FMath::IsFinite(MassKg) || MassKg <= 0.f) return 0;
	// A hair of slack, so exactly 50 / 100 / 200 kg needs 1 / 2 / 4 players and not one more for a rounding error.
	const int32 Needed = FMath::Max(1, FMath::CeilToInt(MassKg / FMath::Max(.01f, KgPerPlayer) - 1e-3f));
	return Needed <= FMath::Max(1, MaxGrabbers) ? Needed : 0;
}

bool UTOLGrabComponent::IsLocalOwner() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->IsLocallyControlled();
}

bool UTOLGrabComponent::IsCarrying() const
{
	return GetOwnerRole() == ROLE_Authority ? IsValid(HeldComponent) : bLocalCarry;
}

void UTOLGrabComponent::BeginPlay()
{
	Super::BeginPlay();
	Handle = GetOwner()->FindComponentByClass<UPhysicsHandleComponent>();
	if (!Handle)
	{
		Handle = NewObject<UPhysicsHandleComponent>(GetOwner());
		Handle->RegisterComponent();
		bOwnsHandle = true;
	}
	Handle->AddTickPrerequisiteComponent(this);
	// Frame order while holding: controller input -> movement -> this (mass rate limit) -> spring arm/camera.
	// Otherwise the camera renders the unlimited turn first and is pulled back a frame later (visible flicker).
	if (auto* Move = GetOwner()->FindComponentByClass<UPawnMovementComponent>()) AddTickPrerequisiteComponent(Move);
	if (auto* Arm = GetOwner()->FindComponentByClass<USpringArmComponent>()) Arm->AddTickPrerequisiteComponent(this);
	if (auto* Cut = GetOwner()->FindComponentByClass<UTOLCutTraceComponent>())
		Cut->OnSegmentCutCompleted.AddUniqueDynamic(this, &UTOLGrabComponent::OnTreeCut);
	GetWorld()->GetTimerManager().SetTimer(InputTimer, this, &UTOLGrabComponent::UpdateInputBinding, .1f, true);
	UpdateInputBinding();
	// The host's view of other players (and of the logs in their hands): smoothed turning and walking.
	TOLRemotePlayerSmoothing::Track(Cast<ACharacter>(GetOwner()));
}

void UTOLGrabComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	TOLRemotePlayerSmoothing::Untrack(Cast<ACharacter>(GetOwner()));
	ReleaseGrab();
	if (LiftedBody)
	{
		// Client: this player left while lifting - the body no longer counts as lifted here.
		UPrimitiveComponent* Old = LiftedBody;
		LiftedBody = nullptr;
		UpdateLiftedCollision(Old);
	}
	UnbindInput();
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(InputTimer);
	if (auto* Cut = GetOwner()->FindComponentByClass<UTOLCutTraceComponent>())
		Cut->OnSegmentCutCompleted.RemoveDynamic(this, &UTOLGrabComponent::OnTreeCut);
	if (auto* Move = GetOwner()->FindComponentByClass<UPawnMovementComponent>()) RemoveTickPrerequisiteComponent(Move);
	if (auto* Arm = GetOwner()->FindComponentByClass<USpringArmComponent>()) Arm->RemoveTickPrerequisiteComponent(this);
	if (Handle)
	{
		Handle->RemoveTickPrerequisiteComponent(this);
		if (bOwnsHandle) Handle->DestroyComponent();
	}
	Super::EndPlay(Reason);
}

// The physics handle only runs where the bodies are simulated with authority (standalone / the listen host). A client
// of someone else's game asks the server to hold the body (ServerGrab) and steers it with ServerSetHoldTarget.
// Above IMC_Mapping (priority 0), so the carry wheel action consumes the wheel before IA_ToggleAxe sees it.
static constexpr int32 CarryInputPriority = 100;

static bool IsValidMass(float Mass) { return FMath::IsFinite(Mass) && Mass > 0.f; }

// Heavier than all players together can lift: the log has to be cut into smaller pieces first.
static void ShowCutFirstHint(const AActor* Owner, float Mass, float MaxKg)
{
	if (!IsValidMass(Mass)) return; // broken mass: not a "too heavy" case for the player
	FNumberFormattingOptions Kg; Kg.SetMaximumFractionalDigits(0);
	UTOLCenterHint::Show(Cast<APawn>(Owner), FText::Format(NSLOCTEXT("TOLGrab", "TooHeavyCut", "Too heavy — cut it first  ({0} kg / max {1} kg)"),
		FText::AsNumber(FMath::RoundToInt(Mass), &Kg), FText::AsNumber(FMath::RoundToInt(MaxKg), &Kg)), 2.5f);
}

static void GatherGrabbers(UWorld* World, const UPrimitiveComponent* Body, TArray<UTOLGrabComponent*>& Out)
{
	Out.Reset();
	if (!World || !Body) return;
	for (TActorIterator<APawn> It(World); It; ++It)
		if (UTOLGrabComponent* Grab = It->FindComponentByClass<UTOLGrabComponent>())
			if (Grab->HeldComponent == Body) Out.Add(Grab);
}

// Bodies lifted right now on this machine (any world) and the collision settings to restore once nobody lifts them.
struct FTOLLiftedCollision
{
	ECollisionResponse PawnResponse = ECR_Block;
	TEnumAsByte<ECanBeCharacterBase> StepUpOn = ECB_Yes;
	bool bWaitForPawns = false; // put down inside a player: keeps ignoring pawns until nobody is inside it (BUG-002)
};
static TMap<TWeakObjectPtr<UPrimitiveComponent>, FTOLLiftedCollision> GLiftedBodies;
static FTSTicker::FDelegateHandle GPawnWaitTicker;

// A character whose capsule is inside Body (geometry only: the body may ignore pawns right now). The exact capsule: even
// a shallow overlap pops the player (a 1 cm smaller capsule let a bar resting on the feet push the player 44 cm), while
// a player standing on it or leaning against it is not inside (character movement keeps ~2 cm off floors and walls).
static ACharacter* FindCharacterInside(const UPrimitiveComponent* Body)
{
	if (!IsValid(Body) || !Body->GetWorld() || !Body->GetBodyInstance()) return nullptr;
	for (TActorIterator<ACharacter> It(Body->GetWorld()); It; ++It)
	{
		const UCapsuleComponent* Capsule = It->GetCapsuleComponent();
		if (!Capsule || !Capsule->IsCollisionEnabled()) continue;
		if (Body->OverlapComponent(Capsule->GetComponentLocation(), Capsule->GetComponentQuat(), Capsule->GetCollisionShape()))
			return *It;
	}
	return nullptr;
}

// Re-checks the bodies put down inside a player until they are all clear (10 times a second, only while any waits).
static bool TickPawnWait(float)
{
	TArray<UPrimitiveComponent*> Waiting;
	for (const auto& Pair : GLiftedBodies)
		if (Pair.Value.bWaitForPawns && Pair.Key.IsValid()) Waiting.Add(Pair.Key.Get());
	for (UPrimitiveComponent* Body : Waiting) UpdateLiftedCollision(Body);
	for (const auto& Pair : GLiftedBodies)
		if (Pair.Value.bWaitForPawns && Pair.Key.IsValid()) return true;
	GPawnWaitTicker.Reset();
	return false;
}

// Every machine (server and clients): a body that any player lifts (LiftedBody, replicated to everyone) ignores pawns
// and cannot be stepped on. Movement is client authoritative, so it has to ignore pawns on every client, not only on
// the server and the carrier's machine: otherwise another player's copy still blocks that player, who stands on it and rides it
// up into the sky (BUG-001), or pushes the other player on one machine but not on another, and that player's movement
// is corrected back and forth (BUG-002). Put down (not lifted) it blocks pawns again - but only once no player is inside
// it: blocking a capsule that is already inside the body pops the player out (jitter) and flings the log on the server.
// Each machine decides from its own copy; the moment may differ a little, the result (blocking) is the same.
static void UpdateLiftedCollision(UPrimitiveComponent* Body)
{
	for (auto It = GLiftedBodies.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	if (!Body) return;
	bool bLifted = false;
	if (IsValid(Body) && Body->GetWorld())
		for (TActorIterator<APawn> It(Body->GetWorld()); It && !bLifted; ++It)
			if (const UTOLGrabComponent* Grab = It->FindComponentByClass<UTOLGrabComponent>())
				bLifted = Grab->LiftedBody == Body;
	FTOLLiftedCollision* Saved = GLiftedBodies.Find(Body);
	if (bLifted)
	{
		if (Saved) { Saved->bWaitForPawns = false; return; } // lifted again before it was clear
		GLiftedBodies.Add(Body, { Body->GetCollisionResponseToChannel(ECC_Pawn), Body->CanCharacterStepUpOn });
		Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Body->CanCharacterStepUpOn = ECB_No;
		return;
	}
	if (!Saved) return;
	if (const ACharacter* Inside = FindCharacterInside(Body))
	{
		if (!Saved->bWaitForPawns)
		{
			Saved->bWaitForPawns = true;
			UE_LOG(LogTOLGrab, Log, TEXT("Lifted collision: %s put down inside %s - ignores pawns until clear (%s)."),
				*GetNameSafe(Body->GetOwner()), *GetNameSafe(Inside), *GetNameSafe(Body->GetWorld()));
		}
		if (!GPawnWaitTicker.IsValid())
			GPawnWaitTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickPawnWait), .1f);
		return;
	}
	const FTOLLiftedCollision Old = *Saved;
	GLiftedBodies.Remove(Body);
	if (Old.bWaitForPawns)
		UE_LOG(LogTOLGrab, Log, TEXT("Lifted collision: %s clear of players - blocks pawns again (%s)."),
			*GetNameSafe(Body->GetOwner()), *GetNameSafe(Body->GetWorld()));
	Body->SetCollisionResponseToChannel(ECC_Pawn, Old.PawnResponse);
	Body->CanCharacterStepUpOn = Old.StepUpOn;
}

// Client: this machine's own hand on a log it carries together with other players (shared carry, no prediction). The
// log's copy is placed by ATOLCutFragment::Tick from the server's state, moved on by how far this player's hold target
// went since the server saw it (one round trip ago) - so the log stays in this player's hands instead of trailing a
// round trip (+ smoothing) behind them. Keyed by the body: in PIE several worlds run in one process.
struct FTOLLocalShareGrip
{
	FVector LocalGrip = FVector::ZeroVector;        // grip point in the body's space
	TArray<TPair<double, FVector>> Targets;         // (world time, hold target), oldest first
};
static TMap<TWeakObjectPtr<const UPrimitiveComponent>, FTOLLocalShareGrip> GLocalShareGrips;
static constexpr double LocalShareHistorySeconds = 1.0;

static void RecordLocalShareGrip(const UPrimitiveComponent* Body, const FVector& LocalGrip, const FVector& Target, double Now)
{
	for (auto It = GLocalShareGrips.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	FTOLLocalShareGrip& Grip = GLocalShareGrips.FindOrAdd(Body);
	Grip.LocalGrip = LocalGrip;
	if (!Grip.Targets.IsEmpty() && Now < Grip.Targets.Last().Key) Grip.Targets.Reset(); // new PIE session / time reset
	Grip.Targets.Emplace(Now, Target);
	int32 Old = 0;
	while (Old + 2 < Grip.Targets.Num() && Grip.Targets[Old + 1].Key < Now - LocalShareHistorySeconds) ++Old;
	if (Old > 0) Grip.Targets.RemoveAt(0, Old, EAllowShrinking::No);
}

static void ForgetLocalShareGrip(const UPrimitiveComponent* Body)
{
	GLocalShareGrips.Remove(Body);
}

/** Used by ATOLCutFragment (declared there): this machine's grip on Body in a shared carry, its hold target now and the
 * one it had LagSeconds ago (what the server's latest state of the body answers). False when this player does not
 * hold Body together with others. */
bool TOLGetLocalShareGrip(const UPrimitiveComponent* Body, double LagSeconds, FVector& OutLocalGrip, FVector& OutTargetNow, FVector& OutTargetThen)
{
	const FTOLLocalShareGrip* Grip = Body ? GLocalShareGrips.Find(Body) : nullptr;
	if (!Grip || Grip->Targets.IsEmpty()) return false;
	OutLocalGrip = Grip->LocalGrip;
	OutTargetNow = Grip->Targets.Last().Value;
	const double When = Grip->Targets.Last().Key - FMath::Max(0.0, LagSeconds);
	OutTargetThen = Grip->Targets[0].Value;
	for (int32 i = Grip->Targets.Num() - 1; i > 0; --i)
	{
		const TPair<double, FVector>& A = Grip->Targets[i - 1];
		const TPair<double, FVector>& B = Grip->Targets[i];
		if (A.Key > When) continue;
		const double Span = B.Key - A.Key;
		OutTargetThen = Span > 0.0 ? FMath::Lerp(A.Value, B.Value, FMath::Clamp((When - A.Key) / Span, 0.0, 1.0)) : B.Value;
		break;
	}
	return true;
}

// Server: a character standing on Body. Uses the movement base (for clients it is the base they report, the server
// trusts it) and, for the server's own pawns, a short capsule sweep down onto the body.
static constexpr float StandProbeCm = 15.f;
static ACharacter* FindCharacterStandingOn(UPrimitiveComponent* Body)
{
	if (!IsValid(Body) || !Body->GetWorld()) return nullptr;
	for (TActorIterator<ACharacter> It(Body->GetWorld()); It; ++It)
	{
		ACharacter* Character = *It;
		if (Character->GetMovementBaseObject() == Body) return Character;
		const UCharacterMovementComponent* Move = Character->GetCharacterMovement();
		const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
		if (!Move || !Capsule || !Move->IsMovingOnGround()) continue; // jumping over / falling through is not standing
		const FVector Start = Capsule->GetComponentLocation();
		FHitResult Hit;
		if (Body->SweepComponent(Hit, Start, Start - FVector(0.f, 0.f, StandProbeCm), Capsule->GetComponentQuat(), Capsule->GetCollisionShape())
			&& !Hit.bStartPenetrating && Hit.ImpactNormal.Z > .5f)
			return Character;
	}
	return nullptr;
}

static bool CanGrabInNetMode(const UActorComponent& Component)
{
	return Component.GetNetMode() != NM_DedicatedServer;
}

// Mass without UPrimitiveComponent::GetMass's "has to have Simulate Physics enabled" warning: a client's copy of a
// log does not simulate (it follows the server) but its body still has the right mass.
static float BodyMass(const UPrimitiveComponent* Component)
{
	if (!Component) return 0.f;
	if (const FBodyInstance* Body = Component->GetBodyInstance()) return Body->GetBodyMass();
	return Component->GetMass();
}

// A body that can be carried. A client's copy of a log does not simulate (it follows the server), but the server's does.
static bool IsPhysicsBody(const UActorComponent& Grabber, const UPrimitiveComponent* Target, FName Bone)
{
	if (!Target || Target->Mobility != EComponentMobility::Movable) return false;
	if (Target->IsSimulatingPhysics(Bone)) return true;
	return Grabber.GetOwnerRole() != ROLE_Authority && Cast<ATOLCutFragment>(Target->GetOwner()) != nullptr;
}

bool UTOLGrabComponent::GetPlayerView(FVector& Location, FRotator& Rotation) const
{
	const auto* Pawn = Cast<APawn>(GetOwner());
	const auto* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC || !Pawn->IsLocallyControlled() || !CanGrabInNetMode(*this)) return false;
	// Use this frame's state, not the camera manager's cached view from the previous frame: the control rotation
	// already contains this frame's mouse input, and the camera component has already followed this frame's movement.
	PC->GetPlayerViewPoint(Location, Rotation);
	Rotation = PC->GetControlRotation();
	if (const auto* Camera = Pawn->FindComponentByClass<UCameraComponent>()) Location = Camera->GetComponentLocation();
	return !Location.ContainsNaN() && !Rotation.ContainsNaN();
}

void UTOLGrabComponent::UpdateInputBinding()
{
	const auto* Pawn = Cast<APawn>(GetOwner());
	auto* Input = Pawn && Pawn->IsLocallyControlled() && CanGrabInNetMode(*this)
		? Cast<UEnhancedInputComponent>(Pawn->InputComponent) : nullptr;
	if (bInputBound && BoundInput.IsValid() && BoundInput.Get() == Input) return;
	// Only a lost/changed binding cancels the grab. While unbound (no input or no actions
	// assigned) keep grabs made from Blueprint via TryGrabHit alive.
	if (bInputBound)
	{
		ReleaseGrab();
		UnbindInput();
	}
	if (!Input || !GrabAction || !LookAction) return;
	auto* PC = Cast<APlayerController>(Pawn->GetController());
	auto* Subsystem = PC && PC->GetLocalPlayer() ? PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Subsystem) return;
	AddTickPrerequisiteActor(PC); // mouse look must be applied to the control rotation before the rate limit runs
	RotateAction = NewObject<UInputAction>(this);
	RotateAction->ValueType = EInputActionValueType::Boolean;
	RotateAction->bConsumeInput = false;
	// Carry controls (R + mouse, wheel distance) live in a context that is active only while something is held
	// (added in TryGrabHit, removed in ReleaseGrab). Its wheel action consumes the wheel notches, so the lower
	// priority IA_ToggleAxe (mouse wheel in IMC_Mapping) cannot draw the axe - and drop the load - mid-carry.
	RotateMapping = NewObject<UInputMappingContext>(this);
	RotateMapping->MapKey(RotateAction, RotateKey);
	DistanceAction = NewObject<UInputAction>(this);
	DistanceAction->ValueType = EInputActionValueType::Axis1D;
	DistanceAction->bConsumeInput = true;
	RotateMapping->MapKey(DistanceAction, EKeys::MouseScrollUp);
	RotateMapping->MapKey(DistanceAction, EKeys::MouseScrollDown).Modifiers.Add(NewObject<UInputModifierNegate>(RotateMapping));
	InputSubsystem = Subsystem;
	BoundInput = Input;
	ActionBindings.Add(Input->BindAction(GrabAction, ETriggerEvent::Started, this, &UTOLGrabComponent::InputGrab).GetHandle());
	ActionBindings.Add(Input->BindAction(GrabAction, ETriggerEvent::Completed, this, &UTOLGrabComponent::ReleaseGrab).GetHandle());
	ActionBindings.Add(Input->BindAction(GrabAction, ETriggerEvent::Canceled, this, &UTOLGrabComponent::ReleaseGrab).GetHandle());
	ActionBindings.Add(Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &UTOLGrabComponent::InputLook).GetHandle());
	ActionBindings.Add(Input->BindAction(RotateAction, ETriggerEvent::Started, this, &UTOLGrabComponent::InputRotateStart).GetHandle());
	ActionBindings.Add(Input->BindAction(RotateAction, ETriggerEvent::Completed, this, &UTOLGrabComponent::InputRotateEnd).GetHandle());
	ActionBindings.Add(Input->BindAction(RotateAction, ETriggerEvent::Canceled, this, &UTOLGrabComponent::InputRotateEnd).GetHandle());
	ActionBindings.Add(Input->BindAction(DistanceAction, ETriggerEvent::Triggered, this, &UTOLGrabComponent::InputDistance).GetHandle());
	bInputBound = true;
}

void UTOLGrabComponent::UnbindInput()
{
	if (auto* Input = BoundInput.Get())
	{
		for (uint32 Id : ActionBindings) Input->RemoveBindingByHandle(Id);
	}
	if (auto* Subsystem = InputSubsystem.Get()) if (RotateMapping) Subsystem->RemoveMappingContext(RotateMapping);
	if (const auto* Pawn = Cast<APawn>(GetOwner())) if (auto* Controller = Pawn->GetController()) RemoveTickPrerequisiteActor(Controller);
	InputSubsystem.Reset(); RotateMapping = nullptr; RotateAction = nullptr; DistanceAction = nullptr;
	ActionBindings.Reset();
	BoundInput.Reset();
	bInputBound = false;
}

void UTOLGrabComponent::Status(const FString& Message, bool bFailure)
{
	LastStatus = Message;
	UE_LOG(LogTOLGrab, Log, TEXT("%s: %s"), *GetNameSafe(GetOwner()), *Message);
	if (bShowStatus && GEngine)
		GEngine->AddOnScreenDebugMessage(uint64(GetUniqueID()), 3.f, bFailure ? FColor::Yellow : FColor::Cyan, Message);
}

void UTOLGrabComponent::InputGrab() { TryGrabFromPlayerView(); }
void UTOLGrabComponent::InputRotateStart() { SetRotating(true); }
void UTOLGrabComponent::InputRotateEnd() { SetRotating(false); }
void UTOLGrabComponent::InputLook(const FInputActionValue& Value)
{
	if (bRotating && Value.GetValueType() == EInputActionValueType::Axis2D) RotateHeldObject(Value.Get<FVector2D>());
}
// Wheel up (+) pushes the object away, wheel down (-) pulls it closer; Tick glides HoldDistance there linearly.
void UTOLGrabComponent::InputDistance(const FInputActionValue& Value)
{
	const float Notches = Value.Get<float>();
	if (IsCarrying() && FMath::IsFinite(Notches) && !FMath::IsNearlyZero(Notches)) AdjustHoldDistance(Notches * FMath::Max(1.f, WheelStepCm));
}

bool UTOLGrabComponent::TryGrabFromPlayerView()
{
	if (IsCarrying() || bGrabRequested) return false;
	FVector View; FRotator Rotation;
	if (!GetPlayerView(View, Rotation)) { Status(TEXT("Grab: wymagany lokalny gracz (singleplayer)."), true); return false; }
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TOLGrabTrace), true, GetOwner());
	const FVector End = View + Rotation.Vector() * FMath::Max(1.f, MaxGrabDistance);
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, View, End, ECC_Visibility, Params);
	if (bDrawDebug) DrawDebugLine(GetWorld(), View, bHit ? Hit.ImpactPoint : End, bHit ? FColor::Green : FColor::Red, false, 1.f);
	if (TOLIsAxeInHand(GetOwner()))
	{
		// Aiming at a physics body (a cut log): tell the player how to free the hand - unless it is too heavy
		// anyway, then freeing the hand would not help.
		const UPrimitiveComponent* Target = bHit ? Hit.GetComponent() : nullptr;
		if (IsPhysicsBody(*this, Target, Hit.BoneName)
			&& FVector::Dist(View, Hit.ImpactPoint) <= FMath::Max(1.f, MaxGrabDistance))
		{
			const float Mass = BodyMass(Target);
			if (IsValidMass(Mass) && PlayersNeeded(Mass) == 0) ShowCutFirstHint(GetOwner(), Mass, KgPerPlayer * MaxGrabbers);
			else UTOLCenterHint::Show(Cast<APawn>(GetOwner()),
				NSLOCTEXT("TOLGrab", "SwitchToHand", "Switch to empty hand to grab  (Mouse Wheel)"), 2.5f, true);
		}
		Status(TEXT("Grab: schowaj siekiere (kolko myszy), zeby chwytac pusta reka."), true);
		return false;
	}
	if (!bHit) { Status(TEXT("Grab: brak obiektu w zasiegu."), true); return false; }
	return TryGrabHit(Hit);
}


bool UTOLGrabComponent::TryGrabHit(const FHitResult& Hit)
{
	if (IsCarrying() || bGrabRequested || !Handle || Handle->GetGrabbedComponent() || TOLIsAxeInHand(GetOwner())) return false;
	FVector View; FRotator ViewRotation;
	auto* Component = Hit.GetComponent();
	if (!GetPlayerView(View, ViewRotation) || !Hit.bBlockingHit || !IsValid(Component) || Component->GetOwner() == GetOwner()
		|| Hit.ImpactPoint.ContainsNaN() || FVector::Dist(View, Hit.ImpactPoint) > FMath::Max(1.f, MaxGrabDistance))
	{ Status(TEXT("Grab: nieprawidlowe trafienie lub poza zasiegiem."), true); return false; }
	if (!IsPhysicsBody(*this, Component, Hit.BoneName))
	{ Status(TEXT("Grab: obiekt musi miec aktywna fizyke. Najpierw odetnij fragment."), true); return false; }
	// Up to KgPerPlayer the player lifts it alone; up to KgPerPlayer * MaxGrabbers it waits for more players (the
	// server counts them); heavier ones must be cut first.
	const float Mass = BodyMass(Component);
	if (!IsValidMass(Mass)) { Status(TEXT("Grab rejected: invalid mass."), true); return false; }
	if (PlayersNeeded(Mass) == 0)
	{
		ShowCutFirstHint(GetOwner(), Mass, KgPerPlayer * MaxGrabbers);
		Status(FString::Printf(TEXT("Grab rejected: too heavy, cut it first (%.1f kg / max %.1f kg)."), Mass, KgPerPlayer * MaxGrabbers), true);
		return false;
	}
	// Check supplied hits too: callers cannot grab a body through a different blocking object.
	FHitResult Obstruction;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TOLGrabValidate), true, GetOwner());
	const FVector Direction = (Hit.ImpactPoint - View).GetSafeNormal();
	if (!GetWorld()->LineTraceSingleByChannel(Obstruction, View, Hit.ImpactPoint + Direction * 2.f, ECC_Visibility, Params)
		|| Obstruction.GetComponent() != Component)
	{ Status(TEXT("Grab: obiekt zasloniety."), true); return false; }

	if (GetOwnerRole() != ROLE_Authority)
	{
		// Multiplayer client: the server's copy of the log is the real one. Carry starts when it confirms.
		bGrabRequested = true;
		RequestedGrabPoint = Hit.ImpactPoint;
		ServerGrab(Component, Hit.BoneName, Hit.ImpactPoint, View, ViewRotation.Vector());
		return true;
	}
	if (!JoinGrab(Hit, View, ViewRotation.Vector())) return false;
	RefreshShareGroup(Component);
	BeginLocalCarry(Component, Hit.ImpactPoint);
	return true;
}

bool UTOLGrabComponent::AttachHandle(UPrimitiveComponent* Component, FName Bone, const FVector& Point, float Mass, int32 Share, bool bRotation)
{
	if (!Handle || !IsValid(Component)) return false;
	OldLinearStiffness = Handle->LinearStiffness; OldLinearDamping = Handle->LinearDamping;
	OldAngularStiffness = Handle->AngularStiffness; OldAngularDamping = Handle->AngularDamping;
	OldInterpolationSpeed = Handle->InterpolationSpeed; bOldInterpolate = Handle->bInterpolateTarget;
	// Chaos handle drives are acceleration based, so heaviness is faked by softening the drive with mass.
	// Damping scales with sqrt(stiffness) to keep the damping ratio constant: heavy bodies respond slower,
	// but are not overdamped (the old /MassFactor stiffness vs /sqrt damping gave a ratio of ~7 at 150 kg).
	// Shared carry: every holder's handle pulls on the same body and their accelerations add up, so each drive gets
	// 1/Share of the strength - together they move the body like one handle, toward the mean of their targets.
	const float MassFactor = FMath::Clamp(Mass / FMath::Max(.1f, ReferenceMassKg), 1.f, 100.f);
	const float StiffnessScale = 1.f / FMath::Pow(MassFactor, .75f);
	const float DampingScale = FMath::Sqrt(StiffnessScale);
	const float ShareScale = 1.f / FMath::Max(1, Share);
	Handle->SetLinearStiffness(FMath::Max(1.f, LinearStiffness) * StiffnessScale * ShareScale);
	Handle->SetLinearDamping(FMath::Max(1.f, LinearDamping) * DampingScale * ShareScale);
	Handle->SetAngularStiffness(FMath::Max(1.f, AngularStiffness) * StiffnessScale * ShareScale);
	Handle->SetAngularDamping(FMath::Max(1.f, AngularDamping) * DampingScale * ShareScale);
	Handle->bInterpolateTarget = true;
	Handle->SetInterpolationSpeed(24.f * FMath::Sqrt(DampingScale));
	// Several holders: no rotation drive (their rotation targets would fight); the log turns by where they pull it.
	if (bRotation) Handle->GrabComponentAtLocationWithRotation(Component, Bone, Point, Component->GetComponentRotation());
	else Handle->GrabComponentAtLocation(Component, Bone, Point);
	if (Handle->GetGrabbedComponent() == Component) return true;
	DetachHandle();
	return false;
}

void UTOLGrabComponent::DetachHandle()
{
	if (!Handle) return;
	if (Handle->GetGrabbedComponent()) Handle->ReleaseComponent();
	Handle->SetLinearStiffness(OldLinearStiffness); Handle->SetLinearDamping(OldLinearDamping);
	Handle->SetAngularStiffness(OldAngularStiffness); Handle->SetAngularDamping(OldAngularDamping);
	Handle->SetInterpolationSpeed(OldInterpolationSpeed); Handle->bInterpolateTarget = bOldInterpolate;
}

bool UTOLGrabComponent::JoinGrab(const FHitResult& Hit, const FVector& View, const FVector& ViewDirection)
{
	UPrimitiveComponent* Component = Hit.GetComponent();
	if (!IsValid(Component) || !Handle) return false;
	TArray<UTOLGrabComponent*> Group;
	GatherGrabbers(GetWorld(), Component, Group);
	if (Group.Num() >= FMath::Max(1, MaxGrabbers))
	{
		Status(FString::Printf(TEXT("Grab rejected: already held by %d players (max %d)."), Group.Num(), MaxGrabbers), true);
		return false;
	}
	// Joining only: RefreshShareGroup attaches the handle once the holders are enough to lift the body.
	HeldComponent = Component; HeldBone = Hit.BoneName; HeldMassKg = BodyMass(Component);
	ShareCount = 0; ShareRequired = 0; bLifted = false;
	Component->OnComponentPhysicsStateChanged.AddUniqueDynamic(this, &UTOLGrabComponent::OnHeldPhysicsChanged);
	LocalGrabPoint = Component->GetComponentTransform().InverseTransformPosition(Hit.ImpactPoint);
	HeldRotation = Component->GetComponentQuat();
	StartHoldDistance(FVector::Dist(View, Hit.ImpactPoint));
	HoldDirection = ViewDirection.GetSafeNormal();
	TargetLocation = Hit.ImpactPoint;
	NetTarget = Hit.ImpactPoint; NetRotation = HeldRotation; bHasNetTarget = false;
	// Whoever carried a log last is paid when it is sold.
	if (UTOLCutMeshData* Data = Component->GetOwner() ? Component->GetOwner()->FindComponentByClass<UTOLCutMeshData>() : nullptr)
		Data->SetLastHolder(Cast<APawn>(GetOwner()));
	SetComponentTickEnabled(true);
	return true;
}

void UTOLGrabComponent::RefreshShareGroup(UPrimitiveComponent* Body)
{
	if (!Body) return;
	TArray<UTOLGrabComponent*> Group;
	if (IsValid(Body)) GatherGrabbers(Body->GetWorld(), Body, Group);
	const float Mass = BodyMass(Body);
	const int32 Required = Group.Num() > 0 ? Group[0]->PlayersNeeded(Mass) : 0;
	const bool bLift = Required > 0 && Group.Num() >= Required;
	bool bWasLifted = false;
	for (const UTOLGrabComponent* Grab : Group) bWasLifted |= Grab->bLifted;
	for (UTOLGrabComponent* Grab : Group) Grab->SetShareState(Group.Num(), Required, bLift, Mass);
	// A lifted body ignores pawns (here; clients follow LiftedBody): its holders walk freely and nobody can stand on it
	// and ride it up (BUG-001). On the ground it blocks pawns again.
	UpdateLiftedCollision(Body);
	if (!IsValid(Body)) return;
	// Body being destroyed (physics state gone, mass 0): the holders release it themselves; nothing to report.
	if (!IsValidMass(Mass) && !bLift) return;

	const FString Name = GetNameSafe(Body->GetOwner());
	if (bLift && !bWasLifted && Group.Num() > 1)
	{
		UE_LOG(LogTOLGrab, Log, TEXT("Shared grab: %s lifted by %d players (%.1f kg, needs %d)."), *Name, Group.Num(), Mass, Required);
	}
	else if (!bLift && bWasLifted)
	{
		// Too few holders left: everyone's handle let go. Calm the body so it drops instead of flying off.
		if (Body->IsSimulatingPhysics())
		{
			Body->SetPhysicsLinearVelocity(Body->GetPhysicsLinearVelocity().GetClampedToMaxSize(200.f));
			Body->SetPhysicsAngularVelocityInDegrees(Body->GetPhysicsAngularVelocityInDegrees().GetClampedToMaxSize(90.f));
		}
		UE_LOG(LogTOLGrab, Log, TEXT("Shared grab: %s dropped - not enough players (%d/%d, %.1f kg)."), *Name, Group.Num(), Required, Mass);
	}
	else if (!bLift && Group.Num() > 0)
	{
		UE_LOG(LogTOLGrab, Log, TEXT("Shared grab: %s waits for players (%d/%d, %.1f kg)."), *Name, Group.Num(), Required, Mass);
	}
	if (AActor* Owner = Body->GetOwner()) Owner->ForceNetUpdate();
}

void UTOLGrabComponent::SetShareState(int32 Count, int32 Required, bool bLift, float Mass)
{
	UPrimitiveComponent* Body = HeldComponent;
	if (!IsValid(Body)) return;
	HeldMassKg = Mass;
	const bool bReattach = bLift && (!bLifted || ShareCount != Count);
	ShareCount = Count; ShareRequired = Required;
	if (!bLift)
	{
		if (Handle && Handle->GetGrabbedComponent()) DetachHandle();
		bLifted = false;
	}
	else if (bReattach)
	{
		// Grab again where this player's hand is on the body now, with drives for the new number of holders.
		const FVector Point = Body->GetComponentTransform().TransformPosition(LocalGrabPoint);
		if (Handle && Handle->GetGrabbedComponent()) DetachHandle();
		HeldRotation = Body->GetComponentQuat();
		bLifted = AttachHandle(Body, HeldBone, Point, Mass, Count, Count <= 1);
		// Hold where the hand is until the holder sends a new target (no yank toward a target from before the lift).
		TargetLocation = Point; NetTarget = Point; NetRotation = HeldRotation; bHasNetTarget = false;
		if (!bLifted) Status(TEXT("Grab (server): nie mozna utworzyc chwytu."), true);
	}
	LiftedBody = bLifted ? Body : nullptr; // replicated: every machine makes it ignore pawns
	if (IsLocalOwner()) ApplyLocalShare();
	else if (GetOwnerRole() == ROLE_Authority)
	{
		// The server's copy of a client's pawn walks with the same carry limits as the client. Movement is client
		// authoritative: at full speed here every received move overshot and was then set back to the client's
		// position, so the host saw the carrier - and the log in his hands - jerk back and forth.
		RestoreCarryMovement();
		if (bLifted) ApplyCarryMovement(GetCarryMassKg());
	}
}

void UTOLGrabComponent::ApplyLocalShare()
{
	const bool bLift = bLifted && IsCarrying();
	const int32 Share = FMath::Max(1, ShareCount);
	if (bLift == bAppliedLift && (!bLift || Share == AppliedShare)) return;
	UPrimitiveComponent* Body = GetOwnerRole() == ROLE_Authority ? HeldComponent.Get() : LocalHeld.Get();
	// Each holder carries its share of the weight: walk/jump/turn limits use HeldMassKg / holders.
	RestoreCarryMovement();
	if (bLift)
	{
		ApplyCarryMovement(GetCarryMassKg());
		if (!bAppliedLift && IsValid(Body)) ResetHoldFromBody(Body);
	}
	if (!bLift || Share > 1) SetRotating(false);
	// Pawn collision of the lifted copy: UpdateLiftedCollision (OnRep_LiftedBody), the same on every machine.
	if (GetOwnerRole() != ROLE_Authority && IsValid(Body))
	{
		// Prediction: a solo carrier drives its copy toward the targets it sends, so it never waits a round trip.
		// With several holders only the server knows the result of everyone's pull: the copy just follows it.
		auto* Fragment = Cast<ATOLCutFragment>(Body->GetOwner());
		const bool bPredict = bLift && Share == 1;
		if (bPredict && !bLocalPredicting)
		{
			if (Fragment) Fragment->SetLocallyPredicted(true); // the copy needs physics for the handle
			bLocalPredicting = AttachHandle(Body, NAME_None, Body->GetComponentTransform().TransformPosition(LocalGrabPoint), HeldMassKg, 1, true);
			if (!bLocalPredicting && Fragment) Fragment->SetLocallyPredicted(false);
		}
		else if (!bPredict && bLocalPredicting)
		{
			if (Handle && Handle->GetGrabbedComponent()) DetachHandle();
			if (Fragment) Fragment->SetLocallyPredicted(false);
			bLocalPredicting = false;
		}
	}
	bAppliedLift = bLift;
	AppliedShare = Share;
	if (bLift) Status(Share > 1
		? FString::Printf(TEXT("Wspolny chwyt: %.1f kg, %d graczy (%.1f kg na gracza)"), HeldMassKg, Share, GetCarryMassKg())
		: FString::Printf(TEXT("Chwyt: %.1f kg | R + mysz: obrot | kolko: dalej/blizej"), HeldMassKg));
}

void UTOLGrabComponent::ResetHoldFromBody(const UPrimitiveComponent* Body)
{
	const FVector Point = Body->GetComponentTransform().TransformPosition(LocalGrabPoint);
	HeldRotation = Body->GetComponentQuat();
	TargetLocation = Point;
	FVector View; FRotator Rotation;
	if (GetPlayerView(View, Rotation))
	{
		StartHoldDistance(FVector::Dist(View, Point));
		// Start from where the body is; the swing limit then brings it in front of the camera.
		HoldDirection = (Point - View).GetSafeNormal();
		if (HoldDirection.IsNearlyZero()) HoldDirection = Rotation.Vector();
	}
	else DesiredHoldDistance = HoldDistance;
}

void UTOLGrabComponent::ShowShareHint()
{
	if (bLifted || ShareRequired <= 0 || !IsLocalOwner()) return;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastHintTime < .25) return;
	LastHintTime = Now;
	UTOLCenterHint::Show(Cast<APawn>(GetOwner()), FText::Format(NSLOCTEXT("TOLGrab", "NeedPlayers", "Too heavy — need {0} players  ({1}/{0})"),
		FText::AsNumber(ShareRequired), FText::AsNumber(FMath::Max(1, ShareCount))), .6f);
}

FVector UTOLGrabComponent::GroupVelocity() const
{
	const AActor* Owner = GetOwner();
	if (ShareCount <= 1 || !HeldComponent) return Owner->GetVelocity();
	TArray<UTOLGrabComponent*> Group;
	GatherGrabbers(GetWorld(), HeldComponent, Group);
	if (Group.IsEmpty()) return Owner->GetVelocity();
	FVector Sum = FVector::ZeroVector;
	for (const UTOLGrabComponent* Grab : Group) Sum += Grab->GetOwner()->GetVelocity();
	return Sum / Group.Num();
}

void UTOLGrabComponent::ApplyCarryMovement(float Mass)
{
	// Carrying is as heavy for the legs as for the camera: slow walking down with mass, restored on release.
	// Multiplayer: movement is client authoritative (B_Character); the carrier's machine and the server apply the same
	// limits (SetShareState), so the server's copy of the pawn moves like the client's.
	auto* Move = GetOwner()->FindComponentByClass<UCharacterMovementComponent>();
	if (!Move || WalkSpeedBeforeCarry > 0.f) return;
	const float MassFactor = FMath::Clamp(Mass / FMath::Max(.1f, ReferenceMassKg), 1.f, 100.f);
	// No sprinting while carrying: drop the sprint factor first, so the speed restored on release is the walk speed.
	if (auto* Sprint = GetOwner()->FindComponentByClass<UTOLSprintComponent>(); Sprint && !Sprint->bAllowSprintWhileCarrying)
		Sprint->StopSprintSpeed();
	WalkSpeedBeforeCarry = Move->MaxWalkSpeed;
	Move->MaxWalkSpeed *= FMath::Max(FMath::Clamp(MinCarrySpeedScale, .05f, 1.f), FMath::Pow(MassFactor, -FMath::Max(0.f, CarrySpeedMassExponent)));
	// Jump height (not velocity) falls from MaxCarryJumpHeightScale * normal at ReferenceMassKg
	// to MinCarryJumpHeightCm at NoJumpMassKg, linearly in log(mass). h = v^2 / 2g.
	// At NoJumpMassKg and above (or always, with bDisableJumpWhileCarrying) the player cannot jump at all.
	JumpZBeforeCarry = Move->JumpZVelocity;
	if (bDisableJumpWhileCarrying || Mass >= NoJumpMassKg)
	{
		bJumpAllowedBeforeCarry = Move->IsJumpAllowed();
		Move->SetJumpAllowed(false);
		bJumpDisabledByCarry = true;
	}
	const float Gravity = FMath::Max(1.f, FMath::Abs(Move->GetGravityZ()));
	const float NormalJumpHeight = FMath::Square(JumpZBeforeCarry) / (2.f * Gravity);
	const float MassRange = FMath::Max(1.01f, FMath::Min(NoJumpMassKg, KgPerPlayer) / FMath::Max(.1f, ReferenceMassKg));
	const float HeavyT = FMath::Clamp(FMath::Loge(MassFactor) / FMath::Loge(MassRange), 0.f, 1.f);
	const float LightJumpHeight = NormalJumpHeight * FMath::Clamp(MaxCarryJumpHeightScale, 0.f, 1.f);
	const float JumpHeight = FMath::Lerp(LightJumpHeight, FMath::Min(FMath::Max(0.f, MinCarryJumpHeightCm), LightJumpHeight), HeavyT);
	Move->JumpZVelocity = FMath::Sqrt(2.f * Gravity * JumpHeight);
}

void UTOLGrabComponent::RestoreCarryMovement()
{
	auto* Move = GetOwner() ? GetOwner()->FindComponentByClass<UCharacterMovementComponent>() : nullptr;
	if (WalkSpeedBeforeCarry > 0.f)
	{
		if (Move) Move->MaxWalkSpeed = WalkSpeedBeforeCarry;
		WalkSpeedBeforeCarry = 0.f;
	}
	if (JumpZBeforeCarry >= 0.f)
	{
		if (Move) Move->JumpZVelocity = JumpZBeforeCarry;
		JumpZBeforeCarry = -1.f;
	}
	if (bJumpDisabledByCarry)
	{
		if (Move) Move->SetJumpAllowed(bJumpAllowedBeforeCarry);
		bJumpDisabledByCarry = false;
	}
}

void UTOLGrabComponent::BeginLocalCarry(UPrimitiveComponent* Component, const FVector& GrabPoint)
{
	if (!IsValid(Component)) return;
	const float Mass = HeldMassKg > 0.f ? HeldMassKg : BodyMass(Component);
	if (GetOwnerRole() != ROLE_Authority)
	{
		// The server holds the body; this machine steers it from the local camera. Collision, prediction and
		// carry limits follow the share state (ApplyLocalShare): a too-heavy log is held but not lifted.
		bLocalCarry = true;
		LocalHeld = Component;
		bLocalPredicting = false;
		bAppliedLift = false; AppliedShare = 0;
		LocalGrabPoint = Component->GetComponentTransform().InverseTransformPosition(GrabPoint);
		HeldRotation = Component->GetComponentQuat();
		FVector View; FRotator Rotation;
		if (GetPlayerView(View, Rotation))
		{
			StartHoldDistance(FVector::Dist(View, GrabPoint));
			// Start from where the body is; the swing limit then brings it in front of the camera.
			HoldDirection = (GrabPoint - View).GetSafeNormal();
			if (HoldDirection.IsNearlyZero()) HoldDirection = Rotation.Vector();
		}
		else
		{
			HoldDistance = DesiredHoldDistance = FMath::Max(1.f, MinHoldDistance);
			HoldDirection = GetOwner()->GetActorForwardVector();
		}
		TargetLocation = GrabPoint;
		LastTargetSendTime = 0.0;
		SetComponentTickEnabled(true);
	}
	if (auto* Subsystem = InputSubsystem.Get())
		if (RotateMapping && !Subsystem->HasMappingContext(RotateMapping)) Subsystem->AddMappingContext(RotateMapping, CarryInputPriority);
	Status(FString::Printf(TEXT("Chwyt: %.1f kg"), Mass));
	OnGrabChanged.Broadcast(Component, true);
	ApplyLocalShare();
}

void UTOLGrabComponent::EndLocalCarry()
{
	SetRotating(false);
	RestoreCarryMovement();
	if (auto* Subsystem = InputSubsystem.Get()) if (RotateMapping && Subsystem->HasMappingContext(RotateMapping)) Subsystem->RemoveMappingContext(RotateMapping);
	bAppliedLift = false; AppliedShare = 0;
	if (!bLocalCarry) return;
	UPrimitiveComponent* Previous = LocalHeld.Get();
	ForgetLocalShareGrip(Previous);
	if (Handle && Handle->GetGrabbedComponent()) DetachHandle();
	if (IsValid(Previous))
		if (auto* Fragment = Cast<ATOLCutFragment>(Previous->GetOwner())) Fragment->SetLocallyPredicted(false);
	bLocalPredicting = false;
	bLocalCarry = false;
	LocalHeld.Reset();
	HoldDistance = 0.f; DesiredHoldDistance = 0.f;
	SetComponentTickEnabled(false);
	Status(TEXT("Grab: puszczono obiekt."));
	OnGrabChanged.Broadcast(Previous, false);
}

void UTOLGrabComponent::ReleaseGrab()
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		const bool bWasActive = bLocalCarry || bGrabRequested;
		bGrabRequested = false;
		if (bWasActive && GetOwner() && GetOwner()->HasActorBegunPlay()) ServerRelease();
		EndLocalCarry();
		return;
	}
	SetRotating(false);
	UPrimitiveComponent* Previous = HeldComponent;
	if (Previous)
	{
		Previous->OnComponentPhysicsStateChanged.RemoveDynamic(this, &UTOLGrabComponent::OnHeldPhysicsChanged);
		if (Handle && Handle->GetGrabbedComponent() == Previous) DetachHandle();
	}
	RestoreCarryMovement();
	HeldComponent = nullptr; HeldMassKg = 0.f; HoldDistance = 0.f; DesiredHoldDistance = 0.f; HeldBone = NAME_None;
	ShareCount = 0; ShareRequired = 0; bLifted = false; bAppliedLift = false; AppliedShare = 0;
	LiftedBody = nullptr;
	bHasNetTarget = false;
	SetComponentTickEnabled(false);
	if (auto* Subsystem = InputSubsystem.Get()) if (RotateMapping && Subsystem->HasMappingContext(RotateMapping)) Subsystem->RemoveMappingContext(RotateMapping);
	if (Previous)
	{
		// The other holders may now be too few: they drop it (and keep holding until more players come).
		// Also restores the body's pawn collision and tells clients at once.
		RefreshShareGroup(Previous);
		Status(TEXT("Grab: puszczono obiekt."));
		OnGrabChanged.Broadcast(Previous, false);
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Multiplayer

void UTOLGrabComponent::ServerGrab_Implementation(UPrimitiveComponent* Component, FName Bone, FVector_NetQuantize10 ImpactPoint,
	FVector_NetQuantize10 View, FVector_NetQuantizeNormal ViewDirection)
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	auto Reject = [this](const FString& Why)
	{
		Status(FString::Printf(TEXT("Grab rejected (server): %s"), *Why), true);
		ClientGrabRejected();
	};
	if (HeldComponent) ReleaseGrab(); // a release that never arrived
	if (!Pawn || !Handle || Handle->GetGrabbedComponent()) return Reject(TEXT("brak uchwytu"));
	if (!IsValid(Component) || Component->GetOwner() == GetOwner()) return Reject(TEXT("brak obiektu"));
	if (TOLIsAxeInHand(Pawn)) return Reject(TEXT("siekiera w rece"));
	// The view and the hit come from the client: they must be plausible for this pawn.
	if (FVector::Dist(FVector(View), Pawn->GetActorLocation()) > 300.f
		|| FVector::Dist(FVector(View), FVector(ImpactPoint)) > FMath::Max(1.f, MaxGrabDistance) + 100.f)
		return Reject(TEXT("poza zasiegiem"));
	if (Component->Mobility != EComponentMobility::Movable || !Component->IsSimulatingPhysics(Bone)) return Reject(TEXT("brak fizyki"));
	// The server's mass decides how many players it needs (RefreshShareGroup); only "must be cut" is refused here.
	const float Mass = BodyMass(Component);
	if (!IsValidMass(Mass)) return Reject(TEXT("invalid mass"));
	if (PlayersNeeded(Mass) == 0)
		return Reject(FString::Printf(TEXT("too heavy, cut it first (%.1f kg / max %.1f kg)"), Mass, KgPerPlayer * MaxGrabbers));
	// The client aimed at its copy; the server's body may be a little elsewhere: grab the closest point of it.
	FVector GrabPoint = ImpactPoint;
	FVector Closest;
	if (Component->GetClosestPointOnCollision(ImpactPoint, Closest, Bone) > 0.f) GrabPoint = Closest;
	FHitResult Hit;
	Hit.bBlockingHit = true;
	Hit.Component = Component;
	Hit.BoneName = Bone;
	Hit.ImpactPoint = GrabPoint;
	Hit.Location = GrabPoint;
	if (!JoinGrab(Hit, View, ViewDirection)) return Reject(TEXT("cannot join the grab (too many players)"));
	RefreshShareGroup(Component);
	Status(FString::Printf(TEXT("Grab (server): %s trzyma %s (%.1f kg, %d/%d graczy, %s)."), *GetNameSafe(GetOwner()),
		*GetNameSafe(Component->GetOwner()), HeldMassKg, ShareCount, ShareRequired, bLifted ? TEXT("podniesione") : TEXT("czeka")));
}

void UTOLGrabComponent::ServerRelease_Implementation()
{
	ReleaseGrab();
}

void UTOLGrabComponent::ServerSetHoldTarget_Implementation(FVector_NetQuantize10 Target, FRotator Rotation)
{
	const AActor* Owner = GetOwner();
	if (!HeldComponent || !Owner || Target.ContainsNaN() || Rotation.ContainsNaN()) return;
	// A target is always within reach of the carrier's camera.
	const FVector Carrier = Owner->GetActorLocation();
	const float MaxReach = FMath::Max(MinHoldDistance, MaxHoldDistance) + 200.f;
	NetTarget = Carrier + (FVector(Target) - Carrier).GetClampedToMaxSize(MaxReach);
	// No higher than the carrier's eyes + MaxLiftAboveViewCm (the client does the same; slack for the eye estimate).
	if (const APawn* Pawn = Cast<APawn>(Owner))
		NetTarget.Z = FMath::Min(NetTarget.Z, Pawn->GetPawnViewLocation().Z + FMath::Max(0.f, MaxLiftAboveViewCm) + 50.f);
	NetRotation = Rotation.Quaternion().GetNormalized();
	bHasNetTarget = true;
}

void UTOLGrabComponent::ClientGrabRejected_Implementation()
{
	bGrabRequested = false;
	if (bLocalCarry) EndLocalCarry();
	Status(TEXT("Grab: serwer odrzucil chwyt."), true);
}

void UTOLGrabComponent::OnRep_HeldComponent()
{
	if (GetOwnerRole() == ROLE_Authority || !IsLocalOwner()) return;
	if (IsValid(HeldComponent))
	{
		// Only a grab this player still wants (the button may have been released while the request travelled).
		if (bGrabRequested && !bLocalCarry)
		{
			bGrabRequested = false;
			BeginLocalCarry(HeldComponent, RequestedGrabPoint);
		}
	}
	else if (bLocalCarry) EndLocalCarry(); // the server dropped it (out of reach, sold, recut)
}

void UTOLGrabComponent::OnRep_Share()
{
	// Lifted / dropped / another player joined or left: carry limits, prediction and collision follow.
	if (GetOwnerRole() == ROLE_Authority || !IsLocalOwner()) return;
	if (bLocalCarry) ApplyLocalShare();
}

void UTOLGrabComponent::OnRep_LiftedBody(UPrimitiveComponent* OldBody)
{
	// Any player's lift, seen on this machine: the body ignores pawns here too (BUG-001).
	if (OldBody != LiftedBody) UpdateLiftedCollision(OldBody);
	UpdateLiftedCollision(LiftedBody);
}

bool UTOLGrabComponent::DropIfStoodOn()
{
	UPrimitiveComponent* Body = HeldComponent;
	if (!bLifted || !IsValid(Body)) return false;
	const ACharacter* Rider = FindCharacterStandingOn(Body);
	if (!Rider) return false;
	// Nobody can ride a held object: it ignores pawns everywhere, so this means a machine disagreed. Drop it for all.
	TArray<UTOLGrabComponent*> Group;
	GatherGrabbers(GetWorld(), Body, Group);
	UE_LOG(LogTOLGrab, Warning, TEXT("Grab dropped: %s stands on the held object %s (%d holders)."),
		*GetNameSafe(Rider), *GetNameSafe(Body->GetOwner()), Group.Num());
	for (UTOLGrabComponent* Grab : Group) Grab->ReleaseGrab();
	if (Body->IsSimulatingPhysics())
	{
		FVector Velocity = Body->GetPhysicsLinearVelocity().GetClampedToMaxSize(200.f);
		Velocity.Z = FMath::Min(Velocity.Z, 0.f);
		Body->SetPhysicsLinearVelocity(Velocity);
		Body->SetPhysicsAngularVelocityInDegrees(Body->GetPhysicsAngularVelocityInDegrees().GetClampedToMaxSize(90.f));
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------

void UTOLGrabComponent::SetRotating(bool bEnabled)
{
	// R-rotation only when lifting alone: shared logs turn by where their holders pull them.
	bEnabled = bEnabled && IsCarrying() && bLifted && ShareCount <= 1;
	if (bRotating == bEnabled) return;
	bRotating = bEnabled;
	if (bEnabled)
	{
		if (const auto* Pawn = Cast<APawn>(GetOwner()))
			if (auto* PC = Cast<APlayerController>(Pawn->GetController())) { LookLockController = PC; PC->SetIgnoreLookInput(true); }
	}
	else
	{
		// Balance our own lock only. Never reset another system's ignore-look stack.
		if (auto* PC = LookLockController.Get()) PC->SetIgnoreLookInput(false);
		LookLockController.Reset();
	}
}

void UTOLGrabComponent::RotateHeldObject(FVector2D MouseDelta)
{
	if (!bRotating || !FMath::IsFinite(MouseDelta.X) || !FMath::IsFinite(MouseDelta.Y)) return;
	FVector View; FRotator Rotation;
	if (!GetPlayerView(View, Rotation)) return;
	const FQuat Yaw(FVector::UpVector, FMath::DegreesToRadians(MouseDelta.X * RotationDegreesPerUnit));
	const FQuat Pitch(FRotationMatrix(Rotation).GetUnitAxis(EAxis::Y), FMath::DegreesToRadians(-MouseDelta.Y * RotationDegreesPerUnit));
	HeldRotation = (Yaw * Pitch * HeldRotation).GetNormalized();
}

void UTOLGrabComponent::StartHoldDistance(double DistanceFromView)
{
	// Held in the hands (MinHoldDistance..MaxHoldDistance from the eyes). Grabbed further away: hold it where it is
	// and let TickComponent glide it in (HoldDistanceSpeed) - a jump straight to the hands would exceed BreakDistance.
	const float Near = FMath::Max(1.f, MinHoldDistance);
	const float Far = FMath::Max(Near, MaxHoldDistance);
	const float Distance = FMath::IsFinite(DistanceFromView) ? float(DistanceFromView) : Near;
	DesiredHoldDistance = FMath::Clamp(Distance, Near, Far);
	HoldDistance = FMath::Clamp(Distance, Near, FMath::Max(Far, MaxGrabDistance));
}

void UTOLGrabComponent::AdjustHoldDistance(float DeltaCentimeters)
{
	// Changes the desired distance only; TickComponent moves HoldDistance toward it at a constant, mass-scaled speed.
	if (IsCarrying() && FMath::IsFinite(DeltaCentimeters))
		DesiredHoldDistance = FMath::Clamp(DesiredHoldDistance + DeltaCentimeters, FMath::Max(1.f, MinHoldDistance), FMath::Max(MinHoldDistance, MaxHoldDistance));
}

void UTOLGrabComponent::OnTreeCut(const FTOLCutTraceResult& Result, ATOLCutFragment* Fragment)
{
	// A recut rebuilds the body's collision/constraint. Release instead of retaining a stale physics handle.
	if (HeldComponent && Result.Hit.GetComponent() == HeldComponent) ReleaseGrab();
}

void UTOLGrabComponent::OnHeldPhysicsChanged(UPrimitiveComponent* Component, EComponentPhysicsStateChange StateChange)
{
	if (Component == HeldComponent && StateChange == EComponentPhysicsStateChange::Destroyed) ReleaseGrab();
}

void UTOLGrabComponent::UpdateHoldTarget(float DeltaTime, const FVector& View, const FRotator& Rotation, const UPrimitiveComponent* Held)
{
	// Chaos handle drives are acceleration based, so the drive alone would whip a 250 kg log around a fast mouse
	// flick like a 5 kg one. Limit how fast the hold point may swing around the view, falling with sqrt(mass).
	const float MassFactor = FMath::Clamp(GetCarryMassKg() / FMath::Max(.1f, ReferenceMassKg), 1.f, 100.f); // this player's share
	const float MaxSwingRad = FMath::DegreesToRadians(540.f) / FMath::Sqrt(MassFactor);
	// Wheel distance: constant-speed (linear) glide toward the desired distance, slower for heavier objects.
	HoldDistance = FMath::FInterpConstantTo(HoldDistance, DesiredHoldDistance, DeltaTime,
		FMath::Max(1.f, HoldDistanceSpeed) / FMath::Pow(MassFactor, .25f));
	const FVector DesiredDir = Rotation.Vector();
	// Previous direction, not (TargetLocation - View): moving the view sideways (A/D) must not count as turning.
	FVector HoldDir = HoldDirection.GetSafeNormal();
	if (HoldDir.IsNearlyZero()) HoldDir = DesiredDir;
	const float SwingAngle = FMath::Acos(FMath::Clamp(float(HoldDir | DesiredDir), -1.f, 1.f));
	const float MaxStep = MaxSwingRad * FMath::Max(0.f, DeltaTime);
	if (SwingAngle <= MaxStep) HoldDir = DesiredDir;
	else
	{
		HoldDir = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(HoldDir, DesiredDir), MaxStep / SwingAngle).RotateVector(HoldDir);
		// The camera is just as heavy: pull the control rotation back by the part of the turn the object could not
		// follow, so the view turns at the same mass-limited rate as the held object.
		if (auto* Pawn = Cast<APawn>(GetOwner()))
			if (auto* PC = Cast<APlayerController>(Pawn->GetController()))
			{
				FRotator Control = (FQuat::FindBetweenNormals(DesiredDir, HoldDir) * PC->GetControlRotation().Quaternion()).Rotator();
				Control.Roll = 0.f;
				PC->SetControlRotation(Control);
				Pawn->FaceRotation(Control, DeltaTime); // keep the body yaw in step with the limited view
			}
	}
	HoldDirection = HoldDir;
	TargetLocation = View + HoldDir * HoldDistance;
	// Looking up does not raise the load above head height (BUG-001).
	TargetLocation.Z = FMath::Min(TargetLocation.Z, View.Z + FMath::Max(0.f, MaxLiftAboveViewCm));
	// Keep only the grip target out of walls/terrain. The held body collides physically on its own; sweeping its
	// whole AABB from the camera started inside the terrain for any log and dropped the grab on the next frame.
	FHitResult Wall;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TOLGrabTarget), false, GetOwner());
	if (Held) Params.AddIgnoredActor(Held->GetOwner());
	if (GetWorld()->SweepSingleByChannel(Wall, View, TargetLocation, FQuat::Identity, ECC_Visibility,
		FCollisionShape::MakeSphere(10.f), Params) && !Wall.bStartPenetrating)
		TargetLocation = Wall.Location;
}

void UTOLGrabComponent::ApplyHandleTarget(float DeltaTime)
{
	UPrimitiveComponent* Body = Handle ? Handle->GetGrabbedComponent() : nullptr;
	if (!IsValid(Body)) return;
	Handle->SetTargetLocationAndRotation(TargetLocation, HeldRotation.Rotator());
	// Cap the body's speed relative to the carrier and its spin, so flicks (and releasing mid-swing) cannot fling it.
	const float MassFactor = FMath::Clamp(GetCarryMassKg() / FMath::Max(.1f, ReferenceMassKg), 1.f, 100.f); // this player's share
	const float MaxSwingRad = FMath::DegreesToRadians(540.f) / FMath::Sqrt(MassFactor);
	const FVector CarrierVelocity = GroupVelocity();
	const float MaxRelativeSpeed = MaxSwingRad * FMath::Max(HoldDistance, MinHoldDistance) + 150.f;
	const FVector Relative = Body->GetPhysicsLinearVelocity(HeldBone) - CarrierVelocity;
	FVector Velocity = CarrierVelocity + Relative.GetClampedToMaxSize(MaxRelativeSpeed);
	// Absolute rise limit: a handle never shoots a body (or anything on it) upward (BUG-001).
	Velocity.Z = FMath::Min(Velocity.Z, FMath::Max(10.f, MaxRiseSpeed));
	if (!Velocity.Equals(Body->GetPhysicsLinearVelocity(HeldBone), 1.f))
		Body->SetPhysicsLinearVelocity(Velocity, false, HeldBone);
	const float MaxSpinDeg = FMath::RadiansToDegrees(MaxSwingRad) * 1.5f;
	const FVector Spin = Body->GetPhysicsAngularVelocityInDegrees(HeldBone);
	if (Spin.SizeSquared() > FMath::Square(MaxSpinDeg))
		Body->SetPhysicsAngularVelocityInDegrees(Spin.GetClampedToMaxSize(MaxSpinDeg), false, HeldBone);
	if (bDrawDebug)
	{
		DrawDebugSphere(GetWorld(), TargetLocation, 5.f, 8, FColor::Cyan);
		DrawDebugLine(GetWorld(), Body->GetComponentTransform().TransformPosition(LocalGrabPoint), TargetLocation, FColor::Yellow);
	}
}

void UTOLGrabComponent::TickServerRemote(float DeltaTime)
{
	// The server's copy of a client's pawn: the body follows the hold target the client sends.
	if (!IsValid(HeldComponent) || !HeldComponent->IsSimulatingPhysics(HeldBone) || TOLIsAxeInHand(GetOwner())
		|| (bLifted && (!Handle || Handle->GetGrabbedComponent() != HeldComponent)))
	{ ReleaseGrab(); return; }
	const FVector CurrentGrab = HeldComponent->GetComponentTransform().TransformPosition(LocalGrabPoint);
	// Network delay: the client's target runs ahead of the server's body, so the limits get some slack.
	constexpr float LatencySlack = 150.f;
	if (FVector::Dist(GetOwner()->GetActorLocation(), CurrentGrab) > FMath::Max(1.f, MaxGrabDistance) + FMath::Max(1.f, BreakDistance) + LatencySlack)
	{ ReleaseGrab(); Status(TEXT("Grab (server): puszczono - obiekt poza zasiegiem."), true); return; }
	if (!bLifted) return; // too heavy for the players holding it: it stays on the ground
	if (DropIfStoodOn()) return;
	if (bHasNetTarget) { TargetLocation = NetTarget; HeldRotation = NetRotation; }
	if (FVector::Dist(CurrentGrab, TargetLocation) > FMath::Max(1.f, BreakDistance) + LatencySlack)
	{ ReleaseGrab(); Status(TEXT("Grab (server): puszczono - przekroczono odleglosc chwytu."), true); return; }
	ApplyHandleTarget(DeltaTime);
}

void UTOLGrabComponent::TickClientCarry(float DeltaTime)
{
	UPrimitiveComponent* Held = LocalHeld.Get();
	if (!bLocalCarry) { SetComponentTickEnabled(false); return; }
	FVector View; FRotator Rotation;
	if (!IsValid(Held) || !GetPlayerView(View, Rotation) || TOLIsAxeInHand(GetOwner())) { ReleaseGrab(); return; }
	// Waiting for more players: the camera stays free and no targets are sent (the server holds nothing yet).
	if (!bLifted) { ForgetLocalShareGrip(Held); ShowShareHint(); return; }
	UpdateHoldTarget(DeltaTime, View, Rotation, Held);
	if (bLocalPredicting && Handle && Handle->GetGrabbedComponent() == Held) ApplyHandleTarget(DeltaTime);
	// Shared carry: the log's copy is placed from the server's state and this player's hand (ATOLCutFragment::Tick).
	if (ShareCount > 1 && !bLocalPredicting) RecordLocalShareGrip(Held, LocalGrabPoint, TargetLocation, GetWorld()->GetTimeSeconds());
	else ForgetLocalShareGrip(Held);
	// ~60 updates a second is plenty for the server's interpolating handle.
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastTargetSendTime >= 1.0 / 60.0)
	{
		LastTargetSendTime = Now;
		ServerSetHoldTarget(TargetLocation, HeldRotation.Rotator());
	}
}

void UTOLGrabComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (GetOwnerRole() != ROLE_Authority) { TickClientCarry(DeltaTime); return; }
	if (!IsLocalOwner()) { TickServerRemote(DeltaTime); return; }
	FVector View; FRotator Rotation;
	if (!IsValid(HeldComponent) || !HeldComponent->IsSimulatingPhysics(HeldBone) || !GetPlayerView(View, Rotation)
		|| (bLifted && (!Handle || Handle->GetGrabbedComponent() != HeldComponent))
		|| TOLIsAxeInHand(GetOwner())) // drawing the axe drops whatever the hand was carrying
	{ ReleaseGrab(); return; }
	const FVector CurrentGrab = HeldComponent->GetComponentTransform().TransformPosition(LocalGrabPoint);
	if (FVector::Dist(View, CurrentGrab) > FMath::Max(1.f, MaxGrabDistance) + FMath::Max(1.f, BreakDistance))
	{ ReleaseGrab(); Status(TEXT("Grab: puszczono - obiekt poza zasiegiem."), true); return; }
	if (!bLifted) { ShowShareHint(); return; } // too heavy for the players holding it: wait for more
	if (DropIfStoodOn()) return;
	UpdateHoldTarget(DeltaTime, View, Rotation, HeldComponent);
	if (FVector::Dist(CurrentGrab, TargetLocation) > FMath::Max(1.f, BreakDistance))
	{ ReleaseGrab(); Status(TEXT("Grab: puszczono - przekroczono odleglosc chwytu."), true); return; }
	ApplyHandleTarget(DeltaTime);
}
