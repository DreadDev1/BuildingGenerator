#include "BuildingManager.h"
#include "FloorManager.h"
#include "MasterRoom.h"
#include "Net/UnrealNetwork.h"

#if WITH_EDITOR
#include "ScopedTransaction.h"
#endif

ABuildingManager::ABuildingManager()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

// ============================================================
// Replication
// ============================================================

void ABuildingManager::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ABuildingManager, GenerationSeed);
}

// ============================================================
// Spawning
// ============================================================

AMasterRoom* ABuildingManager::RequestRoomSpawn(
	TSubclassOf<AMasterRoom> RoomClass,
	const FTransform&        SpawnTransform,
	const FRoomPlacement&    Placement,
	int32                    FloorRoomHeightCm)
{
	if (!HasAuthority()) return nullptr;

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AMasterRoom* Room = GetWorld()->SpawnActor<AMasterRoom>(RoomClass, SpawnTransform, Params);
	if (Room)
	{
		Room->InitializeRoom(Placement, GenerationSeed, FloorRoomHeightCm);
	}
	return Room;
}

// ============================================================
// Floors
// ============================================================

void ABuildingManager::RestackFloors()
{
	Floors.RemoveAll([](const FBuildingFloor& Entry) { return !IsValid(Entry.Floor); });

	float Height = 0.f;
	for (int32 i = 0; i < Floors.Num(); ++i)
	{
		AFloorManager* Floor = Floors[i].Floor;
#if WITH_EDITOR
		Floor->Modify();
#endif
		Floor->FloorIndex    = i;
		Floor->FloorGridSize = FloorGridSize;
		if (Floor->GetAttachParentActor() != this)
		{
			Floor->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
		}
		Floor->SetActorRelativeRotation(FRotator::ZeroRotator);
		Floor->SetActorRelativeLocation(FVector(0.f, 0.f, Height));
		Height += static_cast<float>(Floor->RoomHeightCm);
	}
}

void ABuildingManager::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

#if WITH_EDITOR
	// An editor hide is not saved with the level, so it is re-applied whenever the level loads or this
	// actor is edited.
	if (UWorld* World = GetWorld(); World && !World->IsGameWorld())
	{
		ApplyFloorVisibility();
	}
#endif
}

// ============================================================
// Editor
// ============================================================

#if WITH_EDITOR

void ABuildingManager::AddFloor()
{
	UWorld* World = GetWorld();
	if (!World) return;

	const FScopedTransaction Transaction(NSLOCTEXT("BuildingGenerator", "AddFloor", "Add Floor"));
	Modify();

	FActorSpawnParameters Params;
	Params.Owner         = this;
	Params.OverrideLevel = GetLevel();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	const TSubclassOf<AFloorManager> Class = FloorClass ? FloorClass : TSubclassOf<AFloorManager>(AFloorManager::StaticClass());
	AFloorManager* Floor = World->SpawnActor<AFloorManager>(Class, GetActorTransform(), Params);
	if (!IsValid(Floor)) return;

	const AFloorManager* Below = Floors.Num() > 0 ? Floors.Last().Floor.Get() : nullptr;
	Floor->RoomHeightCm = IsValid(Below) ? Below->RoomHeightCm : DefaultFloorHeightCm;
	Floor->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
	Floor->SetActorLabel(FString::Printf(TEXT("%s_Floor%d"), *GetActorLabel(), Floors.Num()));

	FBuildingFloor& Entry = Floors.AddDefaulted_GetRef();
	Entry.Floor = Floor;
	RestackFloors();
}

void ABuildingManager::RemoveTopFloor()
{
	if (Floors.IsEmpty()) return;

	const FScopedTransaction Transaction(NSLOCTEXT("BuildingGenerator", "RemoveTopFloor", "Remove Top Floor"));
	Modify();

	AFloorManager* Top = Floors.Last().Floor;
	Floors.Pop();
	if (IsValid(Top))
	{
		Top->ClearLayout();
		Top->ClearPreview();
		if (UWorld* World = GetWorld())
		{
			World->EditorDestroyActor(Top, /*bShouldModifyLevel*/ true);
		}
	}
	RestackFloors();
	if (bPreviewShown) RedrawFloorPreviews();
}

void ABuildingManager::GenerateBuilding()
{
	RestackFloors();
	bPreviewShown = true;
	RedrawFloorPreviews();
}

void ABuildingManager::SpawnBuilding()
{
	RestackFloors();
	for (FBuildingFloor& Entry : Floors)
	{
		if (IsValid(Entry.Floor))
		{
			Entry.Floor->GenerateLayoutWith(this);
		}
	}
}

void ABuildingManager::ClearBuilding()
{
	for (FBuildingFloor& Entry : Floors)
	{
		if (IsValid(Entry.Floor))
		{
			Entry.Floor->ClearLayout();
			Entry.Floor->ClearPreview();
		}
	}
	bPreviewShown = false;
}

void ABuildingManager::ApplyFloorVisibility()
{
	for (FBuildingFloor& Entry : Floors)
	{
		if (IsValid(Entry.Floor))
		{
			Entry.Floor->SetFloorHiddenInEditor(Entry.bHiddenInEditor);
		}
	}
	if (bPreviewShown) RedrawFloorPreviews();
}

void ABuildingManager::RedrawFloorPreviews()
{
	// Debug lines are flushed for the whole world, so clear every floor once, then draw the visible ones.
	for (FBuildingFloor& Entry : Floors)
	{
		if (IsValid(Entry.Floor)) Entry.Floor->ClearPreview();
	}
	for (FBuildingFloor& Entry : Floors)
	{
		if (IsValid(Entry.Floor) && !Entry.bHiddenInEditor) Entry.Floor->DrawPreview();
	}
}

void ABuildingManager::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName Member = PropertyChangedEvent.GetMemberPropertyName();
	if (Member == GET_MEMBER_NAME_CHECKED(ABuildingManager, FloorGridSize))
	{
		RestackFloors();
		if (bPreviewShown) RedrawFloorPreviews();
	}
	else if (Member == GET_MEMBER_NAME_CHECKED(ABuildingManager, Floors))
	{
		ApplyFloorVisibility();
	}
}

#endif // WITH_EDITOR
