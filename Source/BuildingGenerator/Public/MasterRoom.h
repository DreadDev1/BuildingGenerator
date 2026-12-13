#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CellTypes.h"
#include "RoomPlacement.h"
#include "MasterRoom.generated.h"

class UBGDevLog;
class UBGVisualizer;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UTextRenderComponent;

UCLASS(Blueprintable, ClassGroup = "BuildingGenerator")
class BUILDINGGENERATOR_API AMasterRoom : public AActor
{
	GENERATED_BODY()

public:
	AMasterRoom();

	// ----------------------------------------------------------------
	// Initialization
	// ----------------------------------------------------------------

	// Called by ABuildingManager immediately after spawn.
	UFUNCTION(BlueprintCallable, Category = "MasterRoom|Generation")
	void InitializeRoom(const FRoomPlacement& Placement, int32 Seed, int32 FloorRoomHeightCm);

	// ----------------------------------------------------------------
	// ISMCs — owned geometry components
	// ----------------------------------------------------------------

	// One ISMC per unique static mesh encountered during floor generation.
	// Populated dynamically by PlaceFloorMeshes — empty until first generation.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MasterRoom|Meshes")
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> FloorISMCPool;

	// One ISMC per unique static mesh encountered during ceiling generation.
	// Populated dynamically by PlaceCeilingMeshes — empty until first generation.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MasterRoom|Meshes")
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> CeilingISMCPool;

	// One ISMC per unique static mesh encountered during wall generation.
	// Populated dynamically by PlaceWallMeshStacks — empty until first generation.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MasterRoom|Meshes")
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> WallISMCPool;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MasterRoom|Meshes")
	TObjectPtr<UInstancedStaticMeshComponent> FlavorISMC;

	// ----------------------------------------------------------------
	// Runtime state (set by InitializeRoom)
	// ----------------------------------------------------------------

	UPROPERTY(BlueprintReadOnly, Category = "MasterRoom|Layout")
	FRoomPlacement ActivePlacement;

	UPROPERTY(BlueprintReadOnly, Category = "MasterRoom|Layout")
	int32 GenerationSeed = 0;

	// Height of this room in cm — driven by AFloorManager::RoomHeightCm.
	UPROPERTY(BlueprintReadOnly, Category = "MasterRoom|Layout")
	int32 RoomHeightCm = 300;

	// Resolved grid size in cells: SizeOverride if set, otherwise random from RoomData Min/Max.
	UPROPERTY(BlueprintReadOnly, Category = "MasterRoom|Layout")
	FIntPoint RoomGridSize = FIntPoint(4, 4);

	// Flat cell array, row-major: Index = Y * RoomGridSize.X + X
	UPROPERTY(BlueprintReadOnly, Category = "MasterRoom|Layout")
	TArray<ECellType> CellGrid;

	// ----------------------------------------------------------------
	// Debug components
	// ----------------------------------------------------------------

	// Developer-facing logging — always compiled (survives packaging).
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MasterRoom|Debug")
	TObjectPtr<UBGDevLog> DevLog;

#if WITH_EDITORONLY_DATA
	// Designer-facing visualization — editor-only.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MasterRoom|Debug")
	TObjectPtr<UBGVisualizer> Visualizer;
#endif // WITH_EDITORONLY_DATA

	// ----------------------------------------------------------------
	// Exterior wall suppression (called by ABuildingManager)
	// ----------------------------------------------------------------

	UFUNCTION(BlueprintCallable, Category = "MasterRoom|Generation")
	void SuppressExteriorWallISM(ERoomFace Face);

protected:
	// ----------------------------------------------------------------
	// 8-step generation sequence
	// ----------------------------------------------------------------

	// Step 1 — allocate CellGrid sized to RoomGridSize
	UFUNCTION(BlueprintNativeEvent, Category = "MasterRoom|Generation")
	void BuildGrid();
	virtual void BuildGrid_Implementation();

	// Step 2 — edges → Wall, corners → Corner, interior → Floor
	UFUNCTION(BlueprintNativeEvent, Category = "MasterRoom|Generation")
	void ClassifyCells();
	virtual void ClassifyCells_Implementation();

	// Step 3 — weighted random floor mesh fill
	UFUNCTION(BlueprintNativeEvent, Category = "MasterRoom|Generation")
	void PlaceFloorMeshes();
	virtual void PlaceFloorMeshes_Implementation();

	// Step 4 — mirror floor pass at RoomHeightCm Z offset
	UFUNCTION(BlueprintNativeEvent, Category = "MasterRoom|Generation")
	void PlaceCeilingMeshes();
	virtual void PlaceCeilingMeshes_Implementation();

	// Step 5 — wall stack per WallCell; door mesh at door cells
	UFUNCTION(BlueprintNativeEvent, Category = "MasterRoom|Generation")
	void PlaceWallMeshStacks();
	virtual void PlaceWallMeshStacks_Implementation();

	// Step 6 — reserved for forced wall-module overrides. Forced floor meshes are placed in Step 3,
	// before the random fill (see PlaceForcedFloorMeshes).
	UFUNCTION(BlueprintNativeEvent, Category = "MasterRoom|Generation")
	void ApplyForcedPlacements();
	virtual void ApplyForcedPlacements_Implementation();

	// Step 7 — scatter flavor meshes at FlavorDensity
	UFUNCTION(BlueprintNativeEvent, Category = "MasterRoom|Generation")
	void PlaceFlavorMeshes();
	virtual void PlaceFlavorMeshes_Implementation();

	// Step 8 — spawn replicated UBoxComponent door triggers
	UFUNCTION(BlueprintNativeEvent, Category = "MasterRoom|Generation")
	void SpawnDoorTriggers();
	virtual void SpawnDoorTriggers_Implementation();

	// ----------------------------------------------------------------
	// Helpers
	// ----------------------------------------------------------------

	// Returns the resolved grid size from SizeOverride or RoomData bounds.
	// Virtual so AMasterCorridor can treat SizeOverride as the walkable area.
	virtual FIntPoint ResolveRoomGridSize(FRandomStream& Stream) const;

	// Wall style for one face. Rooms use RoomData->WallData everywhere; AMasterCorridor returns its
	// end-wall data for the two short faces.
	virtual const class UWallData* GetWallDataForFace(ERoomFace Face) const;

	// Door style for a door on one face that has no DoorDataOverride. Rooms use RoomData->DoorData
	// everywhere; AMasterCorridor returns its EndDoorData for the two short faces.
	virtual const UDoorData* GetDefaultDoorDataForFace(ERoomFace Face) const;

	// Returns true if the cell at (X, Y) is declared as a door cell in ActivePlacement.
	bool IsDoorCell(int32 X, int32 Y) const;

	// Safe index into CellGrid.
	int32 CellIndex(int32 X, int32 Y) const { return Y * RoomGridSize.X + X; }

	// Returns which room face a Wall cell sits on. Used by SuppressExteriorWallISM (Step 11).
	ERoomFace GetFaceForWallCell(int32 X, int32 Y) const;

	// Component-local FTransform for a BottomBackCenter-pivoted wall module.
	// FacePos   — start position along the face (Y for N/S faces, X for E/W faces), in cell units.
	// CellsWide — module width along the face in cell units.
	// PlacementOffset — in wall-forward space (X=into-room, Y=along-face, Z=up); rotated by face yaw.
	FTransform MakeWallTransform(int32 FacePos, ERoomFace Face, int32 CellsWide, float Z, const FVector& PlacementOffset) const;

private:
	void GenerateRoomInterior();

	// Destroys every generated ISMC (floor / ceiling / wall pools and any stray ones from earlier runs)
	// and empties the pools, so each generation starts from fresh components. Re-using components with
	// ClearInstances + AddInstance in the same frame can leave stale instances drawn in the editor.
	void ResetGeneratedMeshes();

	// ----------------------------------------------------------------
	// Seed offsets — XOR with GenerationSeed per step so each step's
	// FRandomStream is independent regardless of how many values the
	// previous step consumed.
	// ----------------------------------------------------------------
	static constexpr int32 SeedOffset_BuildGrid   = 0x1000;
	static constexpr int32 SeedOffset_FloorFill   = 0x2000;
	static constexpr int32 SeedOffset_CeilingFill = 0x3000;
	static constexpr int32 SeedOffset_WallFill    = 0x4000;
	static constexpr int32 SeedOffset_FlavorFill  = 0x5000;

	// ----------------------------------------------------------------
	// Mesh fill helpers — shared by floor, ceiling, and future steps
	// ----------------------------------------------------------------

	// Returns true if a mesh footprint (CellsX × CellsY) fits at (X, Y):
	// every covered cell must be ECellType::Floor and unclaimed.
	bool CanPlaceMesh(int32 X, int32 Y, int32 CellsX, int32 CellsY, const TArray<bool>& Claimed) const;

	// Places ActivePlacement.ForcedPlacements, then RoomData->ForcedPlacements, into floor cells and
	// claims them so the random fill works around them. Entries that are out of range, off the floor
	// cells, or overlap an earlier forced placement are skipped with a DevLog warning.
	void PlaceForcedFloorMeshes(TArray<bool>& Claimed);

	// Footprint in room cells (after RotationYaw) and the instance transform for one forced placement.
	// Returns false if the entry has no mesh.
	bool GetForcedFloorPlacement(const struct FForcedPlacement& FP, int32& OutCellsX, int32& OutCellsY, FTransform& OutXform) const;

	// Per-room entries first, then RoomData entries.
	void GatherForcedPlacements(TArray<const struct FForcedPlacement*>& Out) const;

	// Marks all cells in the (CellsX × CellsY) footprint at (X, Y) as claimed.
	void ClaimCells(int32 X, int32 Y, int32 CellsX, int32 CellsY, TArray<bool>& Claimed);

	// Connector passage in front of a door (FDoorPlacement::ConnectorCells): the first cell of row K
	// (0 = the row next to the wall ring) and whether the row runs along Y. The rows lie outside the
	// grid, so the coordinates can be negative or past RoomGridSize.
	void GetConnectorRow(const FDoorPlacement& Door, int32 K, FIntPoint& OutStart, bool& bOutAlongY) const;

	// Covers Length cells from Start (along Y if bAlongY, else along X) with 1 x N tiles picked by weight
	// from Entries, or UniformEntry when it fits, at height Z, into the floor or ceiling ISMCs.
	// Returns the number of cells covered (less than Length when no tile fits the rest).
	int32 FillCellRunWithTiles(const TArray<FFloorMeshEntry>& Entries, const FFloorMeshEntry* UniformEntry,
		FIntPoint Start, bool bAlongY, int32 Length, float Z, bool bCeiling, FRandomStream& Stream);

	// Returns a component-local FTransform for a mesh with a BottomCenter pivot
	// covering a (CellsX × CellsY) footprint whose origin cell is (X, Y).
	// Z defaults to 0 (floor). Pass RoomHeightCm for ceiling placement.
	FTransform MakeCellTransform(int32 X, int32 Y, int32 CellsX, int32 CellsY, float Yaw = 0.f, float Z = 0.f) const;

	// Returns an existing ISMC from FloorISMCPool whose static mesh matches Mesh,
	// or creates, attaches, and registers a new one if none exists.
	UInstancedStaticMeshComponent* GetOrCreateFloorISMC(UStaticMesh* Mesh);

	// Returns an existing ISMC from CeilingISMCPool whose static mesh matches Mesh,
	// or creates, attaches, and registers a new one if none exists.
	// bMirrored: as GetOrCreateWallISMC — mirrored non-Nanite instances get their own reversed-culling ISMC.
	UInstancedStaticMeshComponent* GetOrCreateCeilingISMC(UStaticMesh* Mesh, bool bMirrored = false);

	// Returns an existing ISMC from WallISMCPool whose static mesh matches Mesh,
	// or creates, attaches, and registers a new one if none exists.
	// bMirrored: the instance's transform has a negative determinant (a mirror). Non-Nanite meshes then
	// get their own ISMC with reversed culling, because an ISM does not flip culling per instance and
	// would draw mirrored instances inside out. Nanite flips per instance, so it shares the normal ISMC.
	UInstancedStaticMeshComponent* GetOrCreateWallISMC(UStaticMesh* Mesh, bool bMirrored = false);

	// Returns Door.DoorDataOverride if set; otherwise GetDefaultDoorDataForFace(Door.Face)
	// (RoomData's DoorData, or a corridor's EndDoorData on its ends).
	// May return null if neither is set — callers must guard with IsValid().
	const UDoorData* GetEffectiveDoorData(const FDoorPlacement& Door) const;

#if WITH_EDITORONLY_DATA
	// ----------------------------------------------------------------
	// Room Settings — what this room is built from, shown on the actor.
	// FloorManager fills these in when it builds the room (InitializeRoom copies the placement, seed and
	// height here), so a generated room shows exactly what built it; edit them and press Rebuild Room to
	// rebuild just this room. A room placed by hand is set up here directly. Pressing Spawn / Generate on the
	// floor again replaces the room with the floor's version.
	// GridOrigin and Attach are a record of where the floor put it: the room builds where the actor stands.
	// The C++ names keep the old "Preview" prefix so values saved in existing levels still load; only the
	// labels and the category changed. One plain category ("Room"): with these and the buttons in
	// "MasterRoom|Debug" the Details panel showed the properties twice.
	// ----------------------------------------------------------------

	UPROPERTY(EditAnywhere, Category = "Room", meta = (DisplayName = "Room Settings"))
	FRoomPlacement PreviewPlacement;

	UPROPERTY(EditAnywhere, Category = "Room", meta = (DisplayName = "Seed"))
	int32 PreviewSeed = 12345;

	// Height of this room in cm (ceiling height). Filled in from AFloorManager::RoomHeightCm when the floor
	// builds the room; set it to match the wall stack for a room placed by hand.
	UPROPERTY(EditAnywhere, Category = "Room", meta = (DisplayName = "Room Height (cm)"))
	int32 PreviewRoomHeightCm = 300;
#endif // WITH_EDITORONLY_DATA

#if WITH_EDITOR
	// Flushes the previous overlay and redraws with current data + toggles.
	// Bound to UBGVisualizer::OnRedrawRequested so the Toggle* buttons work.
	void RedrawDebug();
	void DrawDebugGrid() const;

	// Builds the editor-only overlay cell lists derived from current state.
	void BuildDoorCells(TArray<FIntPoint>& OutCells) const;    // -> Door (green)
	void BuildCustomCells(TArray<FIntPoint>& OutCells) const;  // -> Custom (yellow), from RoomData ForcedPlacements

	// Bound to the visualizer's text-component delegates.
	UTextRenderComponent* CreateDebugTextComponent(FVector WorldPosition, FString Text, FColor Color, float Scale);
	void DestroyDebugTextComponent(UTextRenderComponent* TextComp);

	// Rebuilds this room from its Room Settings (see above).
	UFUNCTION(CallInEditor, Category = "Room", meta = (DisplayName = "Rebuild Room", DisplayPriority = "1"))
	void PreviewRoom();

	// Removes this room's meshes and debug drawing (the Room Settings stay).
	UFUNCTION(CallInEditor, Category = "Room", meta = (DisplayName = "Clear Room", DisplayPriority = "1"))
	void ClearPreview();
#endif // WITH_EDITOR
};
