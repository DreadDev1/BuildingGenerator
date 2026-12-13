#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoomPlacement.h"
#include "FloorManager.h"
#include "BuildingManager.generated.h"

class AMasterRoom;

// One floor of the building, as listed on ABuildingManager.
USTRUCT(BlueprintType)
struct BUILDINGGENERATOR_API FBuildingFloor
{
	GENERATED_BODY()

	// The floor's FloorManager, made by AddFloor and attached to the BuildingManager.
	// Read-only here: use AddFloor / RemoveTopFloor.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Floor")
	TObjectPtr<AFloorManager> Floor = nullptr;

	// Editor only: hides this floor and everything on it, so the floors above or below can be worked on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor")
	bool bHiddenInEditor = false;
};

// Root of a building, placed in the level by a designer. Owns its floors: each is an AFloorManager in the
// level, attached to this actor (so the building moves and turns as one) and stacked on the floors below
// by their RoomHeightCm. Floors are added with AddFloor and edited directly on their FloorManager.
UCLASS(Blueprintable, ClassGroup = "BuildingGenerator")
class BUILDINGGENERATOR_API ABuildingManager : public AActor
{
	GENERATED_BODY()

public:
	ABuildingManager();

	// ----------------------------------------------------------------
	// Layout configuration
	// ----------------------------------------------------------------

	// Building footprint in cells, shared by every floor (pushed to AFloorManager::FloorGridSize).
	// The outer walls follow it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "BuildingManager|Layout", meta = (ClampMin = "1"))
	FIntPoint FloorGridSize = FIntPoint(20, 20);

	// Height in cm of the first floor AddFloor makes. Later floors start with the height of the floor below.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "BuildingManager|Layout", meta = (ClampMin = "100"))
	int32 DefaultFloorHeightCm = 400;

	// FloorManager subclass AddFloor spawns. Empty = AFloorManager.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "BuildingManager|Layout")
	TSubclassOf<AFloorManager> FloorClass;

	// The building's floors, ground floor first. Use AddFloor / RemoveTopFloor to change the list;
	// tick bHiddenInEditor to hide a floor while working on another.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "BuildingManager|Floors", meta = (EditFixedSize))
	TArray<FBuildingFloor> Floors;

	// Seed used for all deterministic generation in this building.
	// Replicated to clients so they regenerate geometry locally from the same seed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "BuildingManager|Generation")
	int32 GenerationSeed = 0;

	// ----------------------------------------------------------------
	// Spawning — server only
	// ----------------------------------------------------------------

	// Spawns a MasterRoom (or MasterCorridor) and calls InitializeRoom on it. Returns null on clients.
	// Called by AFloorManager::GenerateLayoutWith for each resolved placement.
	UFUNCTION(BlueprintCallable, Category = "BuildingManager|Generation")
	AMasterRoom* RequestRoomSpawn(
		TSubclassOf<AMasterRoom> RoomClass,
		const FTransform&        SpawnTransform,
		const FRoomPlacement&    Placement,
		int32                    FloorRoomHeightCm);

	// Drops floors that no longer exist, then sets each floor's FloorIndex, its FloorGridSize (the
	// building footprint) and its height above this actor: the sum of the RoomHeightCm of the floors below.
	UFUNCTION(BlueprintCallable, Category = "BuildingManager|Floors")
	void RestackFloors();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;

#if WITH_EDITOR
	// ----------------------------------------------------------------
	// Editor buttons
	// ----------------------------------------------------------------

	// Adds a floor on top: a FloorManager attached to this actor, as high as the floors below it.
	UFUNCTION(CallInEditor, Category = "BuildingManager|Floors")
	void AddFloor();

	// Removes the top floor and everything it generated.
	UFUNCTION(CallInEditor, Category = "BuildingManager|Floors")
	void RemoveTopFloor();

	// Draws every visible floor's layout preview (grid, corridors, rooms, passages, free cells).
	// No geometry is generated.
	UFUNCTION(CallInEditor, Category = "BuildingManager|Preview")
	void GenerateBuilding();

	// Generates corridors and rooms on every floor.
	UFUNCTION(CallInEditor, Category = "BuildingManager|Preview")
	void SpawnBuilding();

	// Removes everything the floors generated and all previews. The floors themselves stay.
	UFUNCTION(CallInEditor, Category = "BuildingManager|Preview")
	void ClearBuilding();

	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

	// Applies each floor's bHiddenInEditor, and redraws the previews of the visible floors if they are shown.
	void ApplyFloorVisibility();

private:
	// True after GenerateBuilding until ClearBuilding, so hiding a floor can redraw the others' previews.
	bool bPreviewShown = false;

	// Flushes every preview, then draws the visible floors'.
	void RedrawFloorPreviews();
#endif // WITH_EDITOR
};
