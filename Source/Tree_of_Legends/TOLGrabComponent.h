#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"
#include "Engine/NetSerialization.h"
#include "InputCoreTypes.h"
#include "TOLCutTraceComponent.h"
#include "TOLGrabComponent.generated.h"

class UPhysicsHandleComponent;
class UEnhancedInputComponent;
class UInputAction;
class UInputMappingContext;
class UEnhancedInputLocalPlayerSubsystem;
class APlayerController;
struct FInputActionValue;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTOLGrabChanged, UPrimitiveComponent*, Component, bool, bGrabbed);

/**
 * Physical carry. Reuses the character's existing handle and input assets.
 *
 * Multiplayer: logs are simulated by the server, so the server holds them with its physics handle. A client keeps
 * the input, camera limits, hold distance and rotation local and sends the resulting hold target to the server
 * every frame; the server confirms the grab through HeldComponent (replicated to the owner).
 *
 * Shared carry (Krok 7B): one player lifts KgPerPlayer (50 kg); heavier objects need ceil(mass / KgPerPlayer)
 * players, up to MaxGrabbers (4 -> 200 kg; heavier must be cut). Every holder has its own handle on the body. The
 * server counts the holders (RefreshShareGroup): too few -> nobody's handle is attached, the object stays on the
 * ground and the holders see "Too heavy - need X players (Y/X)"; enough -> all handles lift it together; one lets
 * go and the rest are too few -> it drops. Each holder's walk/turn limits use its share of the mass.
 */
UCLASS(ClassGroup=(Gameplay), meta=(BlueprintSpawnableComponent))
class TREE_OF_LEGENDS_API UTOLGrabComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UTOLGrabComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(Server, Reliable)
	void ServerGrab(UPrimitiveComponent* Component, FName Bone, FVector_NetQuantize10 ImpactPoint, FVector_NetQuantize10 View, FVector_NetQuantizeNormal ViewDirection);
	UFUNCTION(Server, Reliable)
	void ServerRelease();
	UFUNCTION(Server, Unreliable)
	void ServerSetHoldTarget(FVector_NetQuantize10 Target, FRotator Rotation);
	UFUNCTION(Client, Reliable)
	void ClientGrabRejected();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Input")
	TObjectPtr<UInputAction> GrabAction;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Input")
	TObjectPtr<UInputAction> LookAction;
	/** Runtime-only mapping for RotateKey; existing input assets remain untouched. */
	UPROPERTY(Transient, BlueprintReadOnly, Category="Grab|Input")
	TObjectPtr<UInputAction> RotateAction;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Input")
	FKey RotateKey = EKeys::R;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Input", meta=(ClampMin="0.01"))
	float RotationDegreesPerUnit = 1.5f;
	/** Runtime-only mouse wheel action: moves the held object away from / toward the view. */
	UPROPERTY(Transient, BlueprintReadOnly, Category="Grab|Input")
	TObjectPtr<UInputAction> DistanceAction;
	/** Change of the desired hold distance per mouse wheel notch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Input", meta=(ClampMin="1"))
	float WheelStepCm = 10.f;
	/** Linear speed at which the hold distance follows the wheel for a ReferenceMassKg object (slower when heavier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Input", meta=(ClampMin="1"))
	float HoldDistanceSpeed = 400.f;
	/** Provisional prototype limits, independent of the Cutting material/mass configuration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Limits", meta=(ClampMin="1"))
	float MaxGrabDistance = 450.f;
	/** Hold distance from the eyes (first-person camera), mouse wheel range. User decision 02.12: 30-60 cm from the
	 * camera, not 1-3 m away. Something grabbed further away glides in to this range (HoldDistanceSpeed).
	 * The held body ignores pawns (BUG-001) and NearClipPlane is 2 cm, so close holds neither clip nor push the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Limits", meta=(ClampMin="1"))
	float MinHoldDistance = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Limits", meta=(ClampMin="1"))
	float MaxHoldDistance = 60.f;
	/** Mass one player can lift. Heavier objects need ceil(mass / KgPerPlayer) players holding them together. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Limits", meta=(ClampMin="0.01"))
	float KgPerPlayer = 50.f;
	/** Most players that can hold one object. Heavier than KgPerPlayer * MaxGrabbers = must be cut first. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Limits", meta=(ClampMin="1", ClampMax="8"))
	int32 MaxGrabbers = 4;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Limits", meta=(ClampMin="1"))
	float BreakDistance = 250.f;
	/** The hold point never goes higher than this above the carrier's eyes (BUG-001: no lifting things - or players -
	 * into the sky by looking up). The server applies the same limit to the targets clients send. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Limits", meta=(ClampMin="0"))
	float MaxLiftAboveViewCm = 50.f;
	/** Fastest a held body may move upward (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Limits", meta=(ClampMin="10"))
	float MaxRiseSpeed = 300.f;
	/** Chaos handle drives are acceleration based. Scale their response by mass without overriding body mass. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="0.1"))
	float ReferenceMassKg = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="1"))
	float LinearStiffness = 15000.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="1"))
	float LinearDamping = 245.f; // ~critical damping (2*sqrt(LinearStiffness)); scaled with mass at grab time
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="1"))
	float AngularStiffness = 12000.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="1"))
	float AngularDamping = 220.f; // ~critical damping (2*sqrt(AngularStiffness))
	/** Walk speed while carrying = normal speed * max(MinCarrySpeedScale, (mass / ReferenceMassKg)^-exponent). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="0"))
	float CarrySpeedMassExponent = .35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="0.05", ClampMax="1"))
	float MinCarrySpeedScale = .25f;
	/** Jump height while carrying a ReferenceMassKg object, as a fraction of the normal jump height. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="0", ClampMax="1"))
	float MaxCarryJumpHeightScale = .5f;
	/** Jump height (cm) just below NoJumpMassKg. Heights in between follow log(mass). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="0"))
	float MinCarryJumpHeightCm = 1.f;
	/** Carrying an object at least this heavy disables jumping entirely (restored on release). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics", meta=(ClampMin="0.1"))
	float NoJumpMassKg = 100.f;
	/** Carrying anything disables jumping (restored on release). When off, jumping is limited by mass instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Physics")
	bool bDisableJumpWhileCarrying = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Debug")
	bool bDrawDebug = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grab|Debug")
	bool bShowStatus = true;

	/** Held by the server's handle (standalone/host: the local one). Replicated to the owning player. */
	UPROPERTY(Transient, BlueprintReadOnly, ReplicatedUsing=OnRep_HeldComponent, Category="Grab")
	TObjectPtr<UPrimitiveComponent> HeldComponent;
	UPROPERTY(Transient, BlueprintReadOnly, Replicated, Category="Grab")
	float HeldMassKg = 0.f;
	/** Shared carry (server decides, replicated to the owner): players holding HeldComponent, players it needs, and
	 * whether it is lifted. Not lifted = too heavy for the players holding it; the object stays on the ground. */
	UPROPERTY(Transient, BlueprintReadOnly, ReplicatedUsing=OnRep_Share, Category="Grab")
	int32 ShareCount = 0;
	UPROPERTY(Transient, BlueprintReadOnly, ReplicatedUsing=OnRep_Share, Category="Grab")
	int32 ShareRequired = 0;
	UPROPERTY(Transient, BlueprintReadOnly, ReplicatedUsing=OnRep_Share, Category="Grab")
	bool bLifted = false;
	/** The body this player lifts right now (server decides, replicated to everyone). Every machine makes a lifted body
	 * ignore pawns: movement is client authoritative, so a body that still blocks pawns on one player's machine lets
	 * that player stand on it and ride it up (BUG-001). */
	UPROPERTY(Transient, BlueprintReadOnly, ReplicatedUsing=OnRep_LiftedBody, Category="Grab")
	TObjectPtr<UPrimitiveComponent> LiftedBody;
	/** Total mass this player's share of the load feels like (HeldMassKg / players holding it). */
	UFUNCTION(BlueprintPure, Category="Grab")
	float GetCarryMassKg() const { return HeldMassKg / FMath::Max(1, ShareCount); }
	/** Players needed for a body of this mass (0 = too heavy even for MaxGrabbers: must be cut). */
	UFUNCTION(BlueprintPure, Category="Grab")
	int32 PlayersNeeded(float MassKg) const;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Grab")
	float HoldDistance = 0.f;
	/** Distance the wheel asks for; HoldDistance moves toward it at a constant speed. */
	UPROPERTY(Transient, BlueprintReadOnly, Category="Grab")
	float DesiredHoldDistance = 0.f;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Grab")
	bool bRotating = false;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Grab")
	bool bInputBound = false;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Grab")
	FString LastStatus;
	UPROPERTY(Transient, BlueprintReadOnly, Category="Grab")
	FVector TargetLocation = FVector::ZeroVector;
	UPROPERTY(BlueprintAssignable, Category="Grab")
	FTOLGrabChanged OnGrabChanged;

	UFUNCTION(BlueprintCallable, Category="Grab")
	bool TryGrabFromPlayerView();
	/** Validates the hit again against range, obstruction, body mobility and mass. */
	UFUNCTION(BlueprintCallable, Category="Grab")
	bool TryGrabHit(const FHitResult& Hit);
	UFUNCTION(BlueprintCallable, Category="Grab")
	void ReleaseGrab();
	UFUNCTION(BlueprintCallable, Category="Grab")
	void SetRotating(bool bEnabled);
	UFUNCTION(BlueprintCallable, Category="Grab")
	void RotateHeldObject(FVector2D MouseDelta);
	UFUNCTION(BlueprintCallable, Category="Grab")
	void AdjustHoldDistance(float DeltaCentimeters);
	/** On grab: DesiredHoldDistance in the hand range, HoldDistance where the grab point is now (glides in). */
	void StartHoldDistance(double DistanceFromView);

private:
	UPROPERTY(Transient)
	TObjectPtr<UPhysicsHandleComponent> Handle;
	TWeakObjectPtr<UEnhancedInputComponent> BoundInput;
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InputSubsystem;
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> RotateMapping;
	TWeakObjectPtr<APlayerController> LookLockController;
	TArray<uint32> ActionBindings;
	FTimerHandle InputTimer;
	FVector LocalGrabPoint = FVector::ZeroVector;
	/** Rate-limited hold direction (unit vector). Stored as a direction so strafing never reads as turning. */
	FVector HoldDirection = FVector::ForwardVector;
	/** MaxWalkSpeed before the carry slowdown; 0 when nothing to restore. */
	float WalkSpeedBeforeCarry = 0.f;
	/** JumpZVelocity before the carry reduction; negative when nothing to restore. */
	float JumpZBeforeCarry = -1.f;
	/** Whether jumping was allowed before a too-heavy carry disabled it. */
	bool bJumpAllowedBeforeCarry = true;
	bool bJumpDisabledByCarry = false;
	FQuat HeldRotation = FQuat::Identity;
	FName HeldBone;
	float OldLinearStiffness = 0, OldLinearDamping = 0, OldAngularStiffness = 0, OldAngularDamping = 0;
	float OldInterpolationSpeed = 0;
	bool bOldInterpolate = false;
	bool bOwnsHandle = false;

	// --- multiplayer ---
	UFUNCTION()
	void OnRep_HeldComponent();
	UFUNCTION()
	void OnRep_Share();
	UFUNCTION()
	void OnRep_LiftedBody(UPrimitiveComponent* OldBody);
	/** Server: someone stands on the lifted body -> every holder drops it (BUG-001 backstop). */
	bool DropIfStoodOn();
	bool IsLocalOwner() const;
	/** Server / standalone: joins the players holding the hit body (the handle attaches once enough players hold it). */
	bool JoinGrab(const FHitResult& Hit, const FVector& View, const FVector& ViewDirection);
	/** Server: recounts the players holding Body; lifts it (every holder's handle) when they are enough, else drops it. */
	static void RefreshShareGroup(UPrimitiveComponent* Body);
	/** Server: this holder's part of RefreshShareGroup. */
	void SetShareState(int32 Count, int32 Required, bool bLift, float Mass);
	/** Takes Component into the physics handle with drive settings scaled by mass and shared by Share handles. Without
	 * rotation, the body turns only by where its holders pull (shared carry). Old settings are kept for DetachHandle. */
	bool AttachHandle(UPrimitiveComponent* Component, FName Bone, const FVector& Point, float Mass, int32 Share, bool bRotation);
	void DetachHandle();
	/** Owner's machine: walk/jump limits, hold point, prediction and collision for the current share state. */
	void ApplyLocalShare();
	/** Hold distance/direction/rotation from where the held body is now (start of a lift). */
	void ResetHoldFromBody(const UPrimitiveComponent* Body);
	void ShowShareHint();
	/** Average velocity of the players holding the body (the carrier's own velocity when alone). */
	FVector GroupVelocity() const;
	bool bAppliedLift = false;
	int32 AppliedShare = 0;
	/** Client: own copy of the log is driven by the local handle (solo carry only). */
	bool bLocalPredicting = false;
	double LastHintTime = 0.0;
	/** Carry effects on the player's own machine: walk/jump limits, carry input context, local tick. */
	void BeginLocalCarry(UPrimitiveComponent* Component, const FVector& GrabPoint);
	void EndLocalCarry();
	void ApplyCarryMovement(float Mass);
	void RestoreCarryMovement();
	/** Glides/limits the hold point from the local view (camera swing limit included) into TargetLocation. */
	void UpdateHoldTarget(float DeltaTime, const FVector& View, const FRotator& Rotation, const UPrimitiveComponent* Held);
	/** Something is carried on this machine (authority: held by the handle; client: confirmed by the server). */
	bool IsCarrying() const;
	double LastTargetSendTime = 0.0;
	void ApplyHandleTarget(float DeltaTime);
	void TickServerRemote(float DeltaTime);
	void TickClientCarry(float DeltaTime);
	/** Client: carry state is active here (the server holds the body). */
	bool bLocalCarry = false;
	/** Client: grab sent, waiting for the server. */
	bool bGrabRequested = false;
	FVector RequestedGrabPoint = FVector::ZeroVector;
	TWeakObjectPtr<UPrimitiveComponent> LocalHeld;
	/** Server: latest hold target sent by a remote holder. */
	FVector NetTarget = FVector::ZeroVector;
	FQuat NetRotation = FQuat::Identity;
	bool bHasNetTarget = false;

	void UpdateInputBinding();
	void UnbindInput();
	bool GetPlayerView(FVector& Location, FRotator& Rotation) const;
	void InputGrab();
	void InputRotateStart();
	void InputRotateEnd();
	void InputLook(const FInputActionValue& Value);
	void InputDistance(const FInputActionValue& Value);
	void Status(const FString& Message, bool bFailure = false);
	UFUNCTION()
	void OnTreeCut(const FTOLCutTraceResult& Result, ATOLCutFragment* Fragment);
	UFUNCTION()
	void OnHeldPhysicsChanged(UPrimitiveComponent* Component, EComponentPhysicsStateChange StateChange);
};
