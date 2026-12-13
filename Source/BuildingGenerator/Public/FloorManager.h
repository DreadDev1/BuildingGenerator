#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoomPlacement.h"
#include "FloorManager.generated.h"

class AMasterRoom;
class ABuildingManager;
class UBGDevLog;
class UBGVisualizer;
class UTextRenderComponent;

// What AFloorManager::ResolveLayout decided for one corridor or room.
enum class ELayoutResult : uint8
{
	Built,      // will be spawned
	Unplaced,   // an attached room whose doorway could not be used: it has no position and is not spawned
	Blocked,    // has a position, but it leaves the floor or lands on an earlier corridor or room: not spawned
};

// One floor of a building. Placed in the level by ABuildingManager::AddFloor and attached to it.
// Corridors are laid out first; rooms are either placed by GridOrigin or attached to a corridor doorway
// (FRoomPlacement::Attach), in which case FloorManager places them and builds the passage between them.
UCLASS(Blueprintable, ClassGroup = "BuildingGenerator")
class BUILDINGGENERATOR_API AFloorManager : public AActor
{
	GENERATED_BODY()

public:
	AFloorManager();

	// ----------------------------------------------------------------
	// Layout configuration — set by designer in the Details panel
	// ----------------------------------------------------------------

	// Corridors on this floor, built before the rooms. For each entry:
	//   RoomClass     — an AMasterCorridor subclass (empty = AMasterCorridor)
	//   RoomDataAsset — a UCorridorData
	//   GridOrigin    — the corridor's footprint origin in floor cells, wall ring included
	//   SizeOverride  — the WALKABLE size in cells; the footprint is 2 cells larger (the wall ring)
	//   Doors         — the doorway points rooms attach to (FRoomPlacement::Attach)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FloorManager|Layout")
	TArray<FRoomPlacement> CorridorPlacements;

	// All rooms on this floor. Positions (GridOrigin) are in cell units relative to this FloorManager's
	// local grid origin. A room with Attach.bAttachToCorridor set is placed by FloorManager instead: its
	// GridOrigin and RotationDegrees are ignored and its door on the corridor side is added for it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FloorManager|Layout")
	TArray<FRoomPlacement> RoomPlacements;

	// Cells between a corridor and the rooms attached to it. 0 (default) = the room sits against the
	// corridor and the two doorways meet back to back. Set it for packs whose walls reach further than one
	// cell (they would run into the room); at each attached doorway the corridor fills the gap with a
	// passage in its own style.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FloorManager|Layout", meta = (ClampMin = "0", ClampMax = "4"))
	int32 ConnectorCells = 0;

	// Height of every room on this floor in cm (corridors can override it with CorridorHeightCm).
	// Passed to AMasterRoom::InitializeRoom() as FloorRoomHeightCm. ABuildingManager stacks the floor
	// above at this height.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FloorManager|Layout", meta = (ClampMin = "100"))
	int32 RoomHeightCm = 300;

	// Bounding grid for this floor in cells. PreviewLayout flags anything whose footprint extends beyond
	// these bounds. Set by the owning ABuildingManager (its building footprint).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FloorManager|Layout", meta = (ClampMin = "1"))
	FIntPoint FloorGridSize = FIntPoint(20, 20);

	// Which floor this is (0 = ground). Set by the owning ABuildingManager.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FloorManager|Layout", meta = (ClampMin = "0"))
	int32 FloorIndex = 0;

	// ----------------------------------------------------------------
	// Runtime state
	// ----------------------------------------------------------------

	// Corridors and rooms spawned by GenerateLayout / GenerateLayoutWith, attached to this actor.
	// Cleared by ClearLayout.
	UPROPERTY(BlueprintReadOnly, Category = "FloorManager|Runtime")
	TArray<TObjectPtr<AMasterRoom>> SpawnedRooms;

	// Works out what will actually be spawned. Corridors are placed first, then rooms, each in list order:
	// attached rooms are moved into place (GridOrigin, SizeOverride) and given their door, and a piece that
	// leaves FloorGridSize or lands on an earlier corridor or room (or its passage) is not built. Adds a
	// message to OutErrors for each problem and, if given, one ELayoutResult per corridor / room. Only
	// Built entries are spawned. Returns true when there were no errors.
	bool ResolveLayout(TArray<FRoomPlacement>& OutCorridors, TArray<FRoomPlacement>& OutRooms,
		TArray<FString>& OutErrors, TArray<ELayoutResult>* OutCorridorResults = nullptr,
		TArray<ELayoutResult>* OutRoomResults = nullptr) const;

	// Spawns corridors, then rooms, through ABuildingManager::RequestRoomSpawn (authority-gated).
	// Called by ABuildingManager::SpawnBuilding. Also the runtime entry point for Step 8+ server-side
	// generation — not editor-only.
	void GenerateLayoutWith(ABuildingManager* BuildingManager);

	// Destroys all actors in SpawnedRooms. Not editor-only — used by GenerateLayoutWith and by
	// ABuildingManager::ClearBuilding at runtime.
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "FloorManager|Generation")
	void ClearLayout();

	// ----------------------------------------------------------------
	// Debug components
	// ----------------------------------------------------------------

	// Developer-facing logging — always compiled (survives packaging).
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Debug|Components")
	TObjectPtr<UBGDevLog> DevLog;

#if WITH_EDITORONLY_DATA
	// Designer-facing visualization — editor-only.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Debug|Components")
	TObjectPtr<UBGVisualizer> Visualizer;
#endif // WITH_EDITORONLY_DATA

#if WITH_EDITOR
	// ----------------------------------------------------------------
	// Editor buttons
	// ----------------------------------------------------------------

	// Runs validation and draws the floor: grid, corridors, rooms (attached ones where they will go),
	// doorways, passages, the gap around corridors and the cells still free. Red = will not be built;
	// magenta = built, but a door on a room placed by hand has nothing to meet. No actors are spawned.
	UFUNCTION(CallInEditor, Category = "Debug|Actions")
	void PreviewLayout();

	// Standalone editor test: spawns corridors and rooms directly with seed 0 (no BuildingManager).
	UFUNCTION(CallInEditor, Category = "Debug|Actions")
	void GenerateLayout();

	// Flushes all persistent debug lines (every floor's) and this floor's labels.
	UFUNCTION(CallInEditor, Category = "Debug|Actions")
	void ClearPreview();

	// PreviewLayout without the flush first, so ABuildingManager can draw several floors in one pass.
	void DrawPreview();

	// Editor-only hide used by ABuildingManager's per-floor Hide: this floor and everything it spawned.
	void SetFloorHiddenInEditor(bool bHide);

	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

	// Bound to the visualizer's text-component delegates.
	UTextRenderComponent* CreateDebugTextComponent(FVector WorldPosition, FString Text, FColor Color, float Scale);
	void DestroyDebugTextComponent(UTextRenderComponent* TextComp);
#endif // WITH_EDITOR

private:
	// Resolves the layout and spawns it: corridors first, then rooms, each attached to this actor.
	// With a BuildingManager, spawns go through RequestRoomSpawn (its seed); without one, directly with
	// StandaloneSeed (the editor-only GenerateLayout test).
	void SpawnLayout(ABuildingManager* BuildingManager, int32 StandaloneSeed);
};
