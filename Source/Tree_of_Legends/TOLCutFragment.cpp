#include "TOLCutFragment.h"

#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerState.h"
#include "ProceduralMeshComponent.h"
#include "TOLCutMeshData.h"
#include "TOLGrabComponent.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<bool> CVarTOLCarriedLogHandFollow(
	TEXT("TOL.CarriedLogHandFollow"), true,
	TEXT("Clients: a log carried by one other player is placed in his drawn hands (off: follows the server on its own)."));
static TAutoConsoleVariable<bool> CVarTOLSharedCarryFollow(
	TEXT("TOL.SharedCarryFollow"), true,
	TEXT("Clients: a log carried by several players is placed in their hands - this player's own hand without a round trip, ")
	TEXT("the others' drawn hands (off: follows the server on its own)."));

static TAutoConsoleVariable<int32> CVarTOLSharedCarryFollowDebug(
	TEXT("TOL.SharedCarryFollowDebug"), 0, TEXT("1: log every frame of the shared carry follow (LogTOLCarryFollow)."));
DEFINE_LOG_CATEGORY_STATIC(LogTOLCarryFollow, Log, All);

/** TOLGrabComponent.cpp: this machine's grip on Body in a shared carry and its hold target now / LagSeconds ago. */
bool TOLGetLocalShareGrip(const UPrimitiveComponent* Body, double LagSeconds, FVector& OutLocalGrip, FVector& OutTargetNow, FVector& OutTargetThen);

namespace
{
	/**
	 * Client copy of a log that ONE other player carries: where it sits relative to that player, smoothed.
	 * The carrier's body is drawn with its own network smoothing (TOLRemotePlayerSmoothing), the log followed the server
	 * separately; with 70+ ms ping and jitter both drifted apart and the log wobbled against his hands while he turned
	 * (1-3.5 cm). Placing it relative to the DRAWN body keeps it in his hands, turning included.
	 */
	struct FHandFollow
	{
		TWeakObjectPtr<ACharacter> Carrier;
		FTransform Relative; // the log in the carrier's drawn actor space
		/** The carrier's drawn turn while he carries: a spring toward his replicated yaw (see SmoothCarrierTurn). */
		float BodyYaw = 0.f;
		float BodyYawRate = 0.f; // deg/s
	};
	TMap<TWeakObjectPtr<const ATOLCutFragment>, FHandFollow> GHandFollow;

	/** 1/s: how fast the log's place in the hands follows the server (absorbs update timing noise). */
	constexpr float HandRelativeRate = 10.f;
	/** 1/s: the carrier's drawn turn (critically damped; ~0.1 s behind his replicated yaw, like the engine's smoothing). */
	constexpr float BodyTurnStiffness = 20.f;
	/** A bigger difference is a teleport/respawn, not a turn: shown at once. */
	constexpr float MaxSmoothedBodyTurnDeg = 90.f;

	/**
	 * Clients: the engine smooths another player's turn exponentially toward each replicated rotation, so with uneven
	 * updates his body turns in small jerks (measured 0.7 deg/frame of unevenness vs 0.25 on his own machine), and a
	 * log in his hands, ~1 m from the turning axis, shows them. While he carries, his drawn body turns with a critically
	 * damped spring instead (speed changes without jumps). Runs after his movement (fragments tick post-physics on
	 * clients) and only replaces the mesh rotation; the engine takes over again after he lets go.
	 */
	void SmoothCarrierTurn(const ACharacter& Carrier, FHandFollow& Follow, float DeltaSeconds)
	{
		USkeletalMeshComponent* Mesh = Carrier.GetMesh();
		if (!Mesh) return;
		const float Error = FRotator::NormalizeAxis(Carrier.GetActorRotation().Yaw - Follow.BodyYaw);
		if (FMath::Abs(Error) > MaxSmoothedBodyTurnDeg)
		{
			Follow.BodyYaw = Carrier.GetActorRotation().Yaw;
			Follow.BodyYawRate = 0.f;
		}
		else
		{
			const float K = BodyTurnStiffness, Dt = DeltaSeconds;
			Follow.BodyYawRate = (Follow.BodyYawRate + Dt * FMath::Square(K) * Error) / (1.f + 2.f * K * Dt + FMath::Square(K * Dt));
			Follow.BodyYaw = FRotator::NormalizeAxis(Follow.BodyYaw + Follow.BodyYawRate * Dt);
		}
		const FRotator Actor = Carrier.GetActorRotation();
		Mesh->SetWorldRotation(FRotator(Actor.Pitch, Follow.BodyYaw, Actor.Roll).Quaternion() * Carrier.GetBaseRotationOffset());
	}

	/** Gives the carrier's mesh rotation back to the engine (it stops writing it once its own smoothing is done). */
	void EndHandFollow(const FHandFollow& Follow)
	{
		const ACharacter* Carrier = Follow.Carrier.Get();
		if (USkeletalMeshComponent* Mesh = Carrier ? Carrier->GetMesh() : nullptr)
			Mesh->SetRelativeRotation(Carrier->GetBaseRotationOffset());
	}

	void RemoveHandFollow(const ATOLCutFragment* Fragment)
	{
		FHandFollow Removed;
		if (GHandFollow.RemoveAndCopyValue(Fragment, Removed)) EndHandFollow(Removed);
	}
	/** Further than this from the server's log: something is off, follow the server directly. */
	constexpr float MaxHandFollowErrorCm = 150.f;
	/** The log's place in the hands uses the server's log moved on by its velocity for at most this long: after a gap in
	 * the updates (lag spike, lost packets) a longer guess threw the log forward out of his hands (up to ~75 cm). */
	constexpr float MaxHandAheadSeconds = .1f;
	/** cm/s: the log's place in the hands never changes faster (one bad update cannot make it jump). */
	constexpr float MaxHandRelativeSpeed = 600.f;

	/** The only player (not this machine's) who lifts Body, or null (nobody, several holders, or the local player). */
	const ACharacter* FindSoleRemoteCarrier(const UPrimitiveComponent* Body)
	{
		const ACharacter* Found = nullptr;
		for (TActorIterator<ACharacter> It(Body->GetWorld()); It; ++It)
		{
			const UTOLGrabComponent* Grab = It->FindComponentByClass<UTOLGrabComponent>();
			if (!Grab || Grab->LiftedBody != Body) continue;
			if (Found || It->IsLocallyControlled()) return nullptr;
			Found = *It;
		}
		return Found;
	}

	/** The carrier's actor transform as this machine DRAWS him (mesh with network smoothing offsets). */
	FTransform DrawnActorTransform(const ACharacter& Character)
	{
		const USkeletalMeshComponent* Mesh = Character.GetMesh();
		if (!Mesh) return FTransform(Character.GetActorQuat(), Character.GetActorLocation());
		const FQuat Rotation = (Mesh->GetComponentQuat() * Character.GetBaseRotationOffset().Inverse()).GetNormalized();
		return FTransform(Rotation, Mesh->GetComponentLocation() - Rotation.RotateVector(Character.GetBaseTranslationOffset()));
	}

	/**
	 * Client copy of a log that SEVERAL players lift together (shared carry). Nobody predicts it (only the server knows
	 * the result of everyone's pull), so on its own the copy trailed the server by a round trip plus smoothing: it slid
	 * out of this player's hands whenever he walked or turned, and wobbled against the other carriers' drawn hands.
	 * Each holder's grip point is pinned to where it belongs on this machine:
	 *  - this player: his hold target NOW plus how far the server's grip lags behind the target he sent one round trip ago,
	 *  - another player: the server's grip relative to that player, re-applied to his DRAWN body (like FHandFollow).
	 * The log is then the rigid pose that fits these points best (this player's grip exactly, the rest by direction);
	 * roll and anything the grips do not fix come from the server. Its turn is smoothed (ShareTurnRate) about that grip:
	 * unevenly arriving updates (internet jitter) otherwise shook the far end.
	 */
	struct FShareHolder
	{
		FHandFollow Turn;                        // Carrier + drawn-turn spring (other players only)
		FVector LocalGrip = FVector::ZeroVector; // grip point in the log's space
		FVector Relative = FVector::ZeroVector;  // own: grip minus hold target (world); other: grip in his actor space
		bool bOwn = false;                       // this machine's player, placed from his hold target
	};
	struct FShareFollow
	{
		TArray<FShareHolder> Holders;
		FQuat Rotation = FQuat::Identity; // the log's drawn rotation (smoothed)
		bool bHasRotation = false;
	};
	TMap<TWeakObjectPtr<const ATOLCutFragment>, FShareFollow> GShareFollow;

	/** 1/s: own grip's lag behind the hold target follows the server slower than another player's grip: it is in front of
	 * this player's eyes, where update jitter shows most; a rigid hold is what the hands expect. */
	constexpr float OwnRelativeRate = 5.f;
	/** 1/s: the log's drawn turn follows the fitted turn (~0.08 s): hides update jitter, the grips stay put. */
	constexpr float ShareTurnRate = 12.f;

	/** Own grip weighs this much more than another player's: the log must sit in this player's hands, the far end may be
	 * a little off (the others are seen a one-way trip late, so while everyone walks the grips cannot all match). */
	constexpr float OwnGripWeight = 1000.f;

	void RemoveShareFollow(const ATOLCutFragment* Fragment)
	{
		FShareFollow Removed;
		if (!GShareFollow.RemoveAndCopyValue(Fragment, Removed)) return;
		for (const FShareHolder& Holder : Removed.Holders) if (!Holder.bOwn) EndHandFollow(Holder.Turn);
	}

	/** Moves Relative toward Target like the solo hand follow (exponential, speed-clamped: one bad update cannot jump). */
	void GlideRelative(FVector& Relative, const FVector& Target, float DeltaSeconds, float Rate = HandRelativeRate)
	{
		const float Alpha = 1.f - FMath::Exp(-Rate * DeltaSeconds);
		Relative += (FMath::Lerp(Relative, Target, Alpha) - Relative).GetClampedToMaxSize(MaxHandRelativeSpeed * DeltaSeconds);
	}

	/**
	 * The pose of a log lifted by 2+ players (Server = its replicated pose, Shown = where this copy is drawn now).
	 * False when fewer than two players lift it or a grip is implausibly far from the server's (then it follows the server).
	 */
	bool SharedCarryPose(const ATOLCutFragment& Fragment, const UPrimitiveComponent& Body, const FTransform& Server,
		const FTransform& Shown, float DeltaSeconds, FTransform& OutPose)
	{
		TArray<ACharacter*, TInlineAllocator<4>> Lifters;
		for (TActorIterator<ACharacter> It(Body.GetWorld()); It; ++It)
			if (const UTOLGrabComponent* Grab = It->FindComponentByClass<UTOLGrabComponent>(); Grab && Grab->LiftedBody == &Body)
				Lifters.Add(*It);
		if (Lifters.Num() < 2) return false;

		for (auto It = GShareFollow.CreateIterator(); It; ++It)
			if (!It.Key().IsValid())
			{
				for (const FShareHolder& Holder : It.Value().Holders) if (!Holder.bOwn) EndHandFollow(Holder.Turn);
				It.RemoveCurrent();
			}
		FShareFollow& Follow = GShareFollow.FindOrAdd(&Fragment);
		TArray<FShareHolder>& Holders = Follow.Holders;
		for (int32 i = Holders.Num() - 1; i >= 0; --i)
			if (!Lifters.Contains(Holders[i].Turn.Carrier.Get()))
			{
				if (!Holders[i].bOwn) EndHandFollow(Holders[i].Turn); // let go: the engine draws his turn again
				Holders.RemoveAt(i);
			}

		TArray<FVector, TInlineAllocator<4>> ServerGrips, Grips;
		TArray<float, TInlineAllocator<4>> Weights;
		for (ACharacter* Lifter : Lifters)
		{
			// This player's grip: hold target now vs one round trip ago (what the server's latest state answers).
			FVector OwnGrip = FVector::ZeroVector, TargetNow = FVector::ZeroVector, TargetThen = FVector::ZeroVector;
			const APlayerState* State = Lifter->GetPlayerState();
			const double RoundTrip = State ? FMath::Clamp(State->GetPingInMilliseconds() / 1000.0, 0.0, .5) : 0.0;
			const bool bOwn = Lifter->IsLocallyControlled() && TOLGetLocalShareGrip(&Body, RoundTrip, OwnGrip, TargetNow, TargetThen);
			FShareHolder* Holder = Holders.FindByPredicate([Lifter](const FShareHolder& H) { return H.Turn.Carrier.Get() == Lifter; });
			if (Holder && Holder->bOwn != bOwn) { if (!Holder->bOwn) EndHandFollow(Holder->Turn); Holders.RemoveAll([Lifter](const FShareHolder& H) { return H.Turn.Carrier.Get() == Lifter; }); Holder = nullptr; }
			if (!Holder)
			{
				// Start from where the log is drawn now (no pop), then glide to the server's grip.
				FShareHolder Start;
				Start.Turn.Carrier = Lifter;
				Start.bOwn = bOwn;
				if (bOwn) Start.LocalGrip = OwnGrip;
				else
				{
					// Another player's grip is not replicated: the point of the log nearest to his eyes (it is held
					// MinHoldDistance..MaxHoldDistance in front of them).
					const FVector Eyes = Lifter->GetPawnViewLocation();
					FVector Closest = Eyes;
					if (Body.GetClosestPointOnCollision(Eyes, Closest) <= 0.f) Closest = Eyes;
					Start.LocalGrip = Shown.InverseTransformPosition(Closest);
				}
				const FVector ShownGrip = Shown.TransformPosition(Start.LocalGrip);
				if (bOwn) Start.Relative = ShownGrip - TargetNow;
				else
				{
					const FTransform Drawn = DrawnActorTransform(*Lifter);
					Start.Relative = Drawn.InverseTransformPosition(ShownGrip);
					Start.Turn.BodyYaw = Drawn.Rotator().Yaw;
				}
				Holder = &Holders.Add_GetRef(Start);
			}
			const FVector ServerGrip = Server.TransformPosition(Holder->LocalGrip);
			FVector Grip;
			if (Holder->bOwn)
			{
				GlideRelative(Holder->Relative, ServerGrip - TargetThen, DeltaSeconds, OwnRelativeRate);
				Grip = TargetNow + Holder->Relative;
				if (CVarTOLSharedCarryFollowDebug.GetValueOnGameThread())
					UE_LOG(LogTOLCarryFollow, Log, TEXT("own rtt %.3f now %s moved %s server-then %s rel %s"), RoundTrip, *TargetNow.ToCompactString(),
						*(TargetNow - TargetThen).ToCompactString(), *(ServerGrip - TargetThen).ToCompactString(), *Holder->Relative.ToCompactString());
			}
			else
			{
				if (!Lifter->IsLocallyControlled()) SmoothCarrierTurn(*Lifter, Holder->Turn, DeltaSeconds);
				const FTransform Replicated(Lifter->GetActorQuat(), Lifter->GetActorLocation());
				GlideRelative(Holder->Relative, Replicated.InverseTransformPosition(ServerGrip), DeltaSeconds);
				Grip = DrawnActorTransform(*Lifter).TransformPosition(Holder->Relative);
			}
			if (FVector::DistSquared(Grip, ServerGrip) > FMath::Square(MaxHandFollowErrorCm))
			{
				UE_LOG(LogTOLCarryFollow, Log, TEXT("Shared carry follow skipped: %s grip of %s is %.0f cm from the server's."),
					*Fragment.GetName(), *Lifter->GetName(), FVector::Dist(Grip, ServerGrip));
				return false;
			}
			ServerGrips.Add(ServerGrip);
			Grips.Add(Grip);
			Weights.Add(Holder->bOwn ? OwnGripWeight : 1.f);
		}

		// Best rigid fit of the server's grips onto the grips here: weighted centroid shift + rotation about it.
		FVector FromCenter = FVector::ZeroVector, ToCenter = FVector::ZeroVector;
		float WeightSum = 0.f;
		for (int32 i = 0; i < Grips.Num(); ++i)
		{
			FromCenter += ServerGrips[i] * Weights[i]; ToCenter += Grips[i] * Weights[i]; WeightSum += Weights[i];
		}
		FromCenter /= WeightSum; ToCenter /= WeightSum;
		FQuat Sum(0.f, 0.f, 0.f, 0.f);
		for (int32 i = 0; i < Grips.Num(); ++i)
		{
			const FVector From = ServerGrips[i] - FromCenter, To = Grips[i] - ToCenter;
			const float Lever = FMath::Min(From.SizeSquared(), To.SizeSquared());
			if (Lever < 1.f) continue; // at the centre: says nothing about the direction
			FQuat Turn = FQuat::FindBetweenVectors(From, To);
			if ((Sum | Turn) < 0.f) Turn = -Turn;
			Sum += Turn * (Lever * Weights[i]);
		}
		const FQuat Turn = Sum.SizeSquared() > UE_SMALL_NUMBER ? Sum.GetNormalized() : FQuat::Identity;
		// Smoothed turn about the fitted centre (this player's grip when he holds it): that point stays exactly in place.
		const FQuat Fitted = (Turn * Server.GetRotation()).GetNormalized();
		if (!Follow.bHasRotation) { Follow.Rotation = Shown.GetRotation(); Follow.bHasRotation = true; }
		Follow.Rotation = FQuat::Slerp(Follow.Rotation, Fitted, 1.f - FMath::Exp(-ShareTurnRate * DeltaSeconds)).GetNormalized();
		const FVector CenterInLog = Server.InverseTransformPositionNoScale(FromCenter); // unscaled offset from the origin
		OutPose = FTransform(Follow.Rotation, ToCenter - Follow.Rotation.RotateVector(CenterInLog));
		return true;
	}
}

ATOLCutFragment::ATOLCutFragment()
{
	CutMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("CutMesh"));
	RootComponent = CutMesh;
	CutMesh->bUseComplexAsSimpleCollision = false;
	CutMesh->SetCollisionProfileName(TEXT("PhysicsActor"));
	// Loose logs are not stairs: pieces under MaxStepHeight (45 cm) were auto-stepped onto, lifting the player
	// on top of them. Walking into a piece now blocks and pushes it instead; landing on one still stands on it.
	CutMesh->CanCharacterStepUpOn = ECB_No;
	// Thin pieces can cross a contact plane between discrete physics steps.
	CutMesh->SetUseCCD(true);
	CutData = CreateDefaultSubobject<UTOLCutMeshData>(TEXT("CutData"));

	// Multiplayer: the server owns the log; clients see its physics through replicated movement. Logs are few and
	// small to keep up to date (sleeping bodies send nothing), and must exist on every client to be grabbed or sold.
	bReplicates = true;
	SetReplicatingMovement(true);
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(60.f);
	SetMinNetUpdateFrequency(2.f);
	// Finer than the defaults (whole cm, 1.4 degree rotation bytes): 1.4 degrees moves the end of a 10 m log by 25 cm.
	FRepMovement& Movement = GetReplicatedMovement_Mutable();
	Movement.LocationQuantizationLevel = EVectorQuantization::RoundTwoDecimals;
	Movement.VelocityQuantizationLevel = EVectorQuantization::RoundOneDecimal;
	Movement.RotationQuantizationLevel = ERotatorQuantization::ShortComponents;
	// Clients only (enabled in BeginPlay): glide toward the replicated state.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

void ATOLCutFragment::BeginPlay()
{
	Super::BeginPlay();
	SetActorTickEnabled(!HasAuthority());
	// Clients: after the characters moved this frame, so a log in another player's hands uses his pose of THIS frame.
	if (!HasAuthority()) SetTickGroup(TG_PostPhysics);
}

void ATOLCutFragment::OnRep_ReplicatedMovement()
{
	// Not Super: it would turn physics on to match the server and hand the body to engine physics replication.
	if (HasAuthority() || !IsReplicatingMovement()) return;
	const FRepMovement& Movement = GetReplicatedMovement();
	NetLocation = Movement.Location;
	NetRotation = Movement.Rotation.Quaternion();
	NetLinearVelocity = Movement.bRepPhysics ? Movement.LinearVelocity : FVector::ZeroVector;
	NetAngularVelocityDeg = Movement.bRepPhysics ? Movement.AngularVelocity : FVector::ZeroVector;
	NetStateTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (!bHasNetState && !bLocallyPredicted && CutMesh)
		SetActorLocationAndRotation(NetLocation, NetRotation, false, nullptr, ETeleportType::TeleportPhysics);
	bHasNetState = true;
}

void ATOLCutFragment::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() || bLocallyPredicted || !CutMesh) return;
	// Snapshots (TOLWorldSave::ApplyNetPiece) turn physics on; on a client the server's state moves the log.
	if (CutMesh->IsSimulatingPhysics()) CutMesh->SetSimulatePhysics(false);
	if (!bHasNetState) return;
	// Where the server's body is now: the last state moved on by its velocity (at most 0.25 s ahead).
	const float Ahead = FMath::Clamp(float(GetWorld()->GetTimeSeconds() - NetStateTime), 0.f, .25f);
	const FVector Predicted = NetLocation + NetLinearVelocity * Ahead;
	FQuat PredictedRotation = NetRotation;
	const float Spin = NetAngularVelocityDeg.Size();
	if (Spin > KINDA_SMALL_NUMBER)
		PredictedRotation = (FQuat(NetAngularVelocityDeg / Spin, FMath::DegreesToRadians(Spin * Ahead)) * NetRotation).GetNormalized();
	const FVector Current = GetActorLocation();
	// The shown velocity of this copy; kept in ComponentVelocity, so GetVelocity() is right on clients too.
	FVector& Velocity = CutMesh->ComponentVelocity;
	// Carried by one other player: keep it in his drawn hands (see FHandFollow). Let go / shared: the spring below
	// takes over from the current place and speed, so there is no jolt.
	// Lifted by several players (this one maybe among them): every grip in its holder's hands (see SharedCarryPose).
	if (DeltaSeconds > 0.f && CVarTOLSharedCarryFollow.GetValueOnGameThread())
	{
		// The server's pose moved on by its velocity and spin (at most MaxHandAheadSeconds). With the actor scale: logs
		// keep the tree's scale, and grip points are in the log's (scaled) space.
		const float HandAhead = FMath::Min(Ahead, MaxHandAheadSeconds);
		FQuat ServerRotation = NetRotation;
		if (Spin > KINDA_SMALL_NUMBER)
			ServerRotation = (FQuat(NetAngularVelocityDeg / Spin, FMath::DegreesToRadians(Spin * HandAhead)) * NetRotation).GetNormalized();
		const FVector Scale = GetActorScale3D();
		const FTransform Server(ServerRotation, NetLocation + NetLinearVelocity * HandAhead, Scale);
		FTransform Pose;
		if (SharedCarryPose(*this, *CutMesh, Server, FTransform(GetActorQuat(), Current, Scale), DeltaSeconds, Pose))
		{
			RemoveHandFollow(this);
			Velocity = (Pose.GetLocation() - Current) / DeltaSeconds;
			SetActorLocationAndRotation(Pose.GetLocation(), Pose.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
			return;
		}
	}
	RemoveShareFollow(this);
	const bool bHandFollow = DeltaSeconds > 0.f && CVarTOLCarriedLogHandFollow.GetValueOnGameThread();
	if (const ACharacter* Carrier = bHandFollow ? FindSoleRemoteCarrier(CutMesh) : nullptr)
	{
		// Server state of both: the log's latest replicated pose vs the carrier's latest replicated pose. Rotation not
		// extrapolated, like the carrier's (simulated players are not turned between updates).
		const FTransform CarrierNet(Carrier->GetActorQuat(), Carrier->GetActorLocation());
		const FVector NetHandLocation = NetLocation + NetLinearVelocity * FMath::Min(Ahead, MaxHandAheadSeconds);
		const FTransform NetRelative = FTransform(NetRotation, NetHandLocation).GetRelativeTransform(CarrierNet);
		FHandFollow* Follow = GHandFollow.Find(this);
		if (Follow && Follow->Carrier != Carrier) { RemoveHandFollow(this); Follow = nullptr; } // handed over
		if (!Follow)
		{
			for (auto It = GHandFollow.CreateIterator(); It; ++It)
				if (!It.Key().IsValid()) { EndHandFollow(It.Value()); It.RemoveCurrent(); }
			// Start from where the body and the log are shown now (no pop), then glide to the log's place in the hands.
			const FTransform DrawnNow = DrawnActorTransform(*Carrier);
			FHandFollow Start;
			Start.Carrier = const_cast<ACharacter*>(Carrier);
			Start.Relative = FTransform(GetActorQuat(), Current).GetRelativeTransform(DrawnNow);
			Start.BodyYaw = DrawnNow.Rotator().Yaw;
			Follow = &GHandFollow.Add(this, Start);
		}
		SmoothCarrierTurn(*Carrier, *Follow, DeltaSeconds);
		const FTransform Drawn = DrawnActorTransform(*Carrier);
		const float RelAlpha = 1.f - FMath::Exp(-HandRelativeRate * DeltaSeconds);
		const FVector RelFrom = Follow->Relative.GetLocation();
		const FVector RelStep = (FMath::Lerp(RelFrom, NetRelative.GetLocation(), RelAlpha) - RelFrom).GetClampedToMaxSize(MaxHandRelativeSpeed * DeltaSeconds);
		Follow->Relative.SetLocation(RelFrom + RelStep);
		Follow->Relative.SetRotation(FQuat::Slerp(Follow->Relative.GetRotation(), NetRelative.GetRotation(), RelAlpha).GetNormalized());
		const FTransform Target = Follow->Relative * Drawn;
		if (FVector::DistSquared(Target.GetLocation(), Predicted) <= FMath::Square(MaxHandFollowErrorCm))
		{
			Velocity = (Target.GetLocation() - Current) / DeltaSeconds;
			SetActorLocationAndRotation(Target.GetLocation(), Target.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
			return;
		}
		UE_LOG(LogTemp, Verbose, TEXT("Hand follow skipped: %s is %.0f cm from the server's log."), *GetName(),
			FVector::Dist(Target.GetLocation(), Predicted));
	}
	RemoveHandFollow(this);
	if (FVector::DistSquared(Current, Predicted) > FMath::Square(500.f) || DeltaSeconds <= 0.f)
	{
		Velocity = NetLinearVelocity;
		SetActorLocationAndRotation(Predicted, PredictedRotation, false, nullptr, ETeleportType::TeleportPhysics);
		return;
	}
	// Critically damped spring toward the predicted state, with the server's velocity as the target velocity.
	// Updates arrive unevenly (internet jitter) and every new one shifts the prediction a little: an exponential glide
	// turned each shift into a sudden change of speed (a visible tremble while carried); the spring keeps the speed
	// continuous. Implicit step: stable for any frame time.
	constexpr float Stiffness = 16.f; // 1/s
	const float Dt = DeltaSeconds;
	Velocity = (Velocity + Dt * (FMath::Square(Stiffness) * (Predicted - Current) + 2.f * Stiffness * NetLinearVelocity))
		/ (1.f + 2.f * Stiffness * Dt + FMath::Square(Stiffness * Dt));
	const float Alpha = 1.f - FMath::Exp(-18.f * Dt);
	SetActorLocationAndRotation(Current + Velocity * Dt,
		FQuat::Slerp(GetActorQuat(), PredictedRotation, Alpha).GetNormalized(), false, nullptr, ETeleportType::TeleportPhysics);
}

void ATOLCutFragment::SetLocallyPredicted(bool bPredicted)
{
	if (bLocallyPredicted == bPredicted || HasAuthority() || !CutMesh) return;
	bLocallyPredicted = bPredicted;
	if (bPredicted) { RemoveHandFollow(this); RemoveShareFollow(this); } // carried (alone) here now: the engine draws the others again
	// Released: follow the server from the speed the body has now, without a jolt.
	if (!bPredicted) CutMesh->ComponentVelocity = CutMesh->GetPhysicsLinearVelocity();
	// Carried here: the local handle needs a simulating body. Released: back to following the server (Tick).
	CutMesh->SetSimulatePhysics(bPredicted);
	if (bPredicted)
	{
		CutMesh->SetPhysicsLinearVelocity(NetLinearVelocity);
		CutMesh->WakeAllRigidBodies();
	}
}
