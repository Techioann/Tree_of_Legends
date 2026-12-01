#include "TOLCutFragment.h"

#include "ProceduralMeshComponent.h"
#include "TOLCutMeshData.h"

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
