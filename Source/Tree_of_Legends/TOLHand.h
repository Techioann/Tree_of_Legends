#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"

// Hand state lives on B_Character: the axe is the static mesh in the right-hand socket (component "Axe"), and
// B_Character's IA_ToggleAxe shows/hides it. Visible axe = axe in hand; hidden = empty hand.
/** B_Character's hand-held axe mesh (component "Axe"), or null. */
inline UStaticMeshComponent* TOLFindAxeComponent(const AActor* Owner)
{
	static const FName AxeComponentName(TEXT("Axe"));
	if (!Owner) return nullptr;
	TInlineComponentArray<UStaticMeshComponent*> Meshes(Owner);
	for (UStaticMeshComponent* Mesh : Meshes)
		if (Mesh && Mesh->GetFName() == AxeComponentName) return Mesh;
	return nullptr;
}

inline bool TOLIsAxeInHand(const AActor* Owner)
{
	static const FName AxeComponentName(TEXT("Axe"));
	static const FName HandSocketName(TEXT("RightHand_Socket"));
	if (!Owner) return false;
	TInlineComponentArray<UStaticMeshComponent*> Meshes(Owner);
	for (const UStaticMeshComponent* Mesh : Meshes)
		if (Mesh && (Mesh->GetFName() == AxeComponentName || Mesh->GetAttachSocketName() == HandSocketName))
			if (Mesh->IsVisible() && Mesh->GetStaticMesh()) return true;
	return false;
}
