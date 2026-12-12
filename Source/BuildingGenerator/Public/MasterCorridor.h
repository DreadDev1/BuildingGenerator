#pragma once

#include "CoreMinimal.h"
#include "MasterRoom.h"
#include "MasterCorridor.generated.h"

class UCorridorData;

// A straight corridor built with the room pipeline (floor, ceiling, walls, doors, forced placements).
//
// Size: PreviewPlacement.SizeOverride (or a placement's SizeOverride) is the WALKABLE area in cells.
// The grid gets one extra wall-ring cell on every side for the walls, and each WallData's
// PlacementOffset pushes deeper walls further out, so a 20 x 8 corridor always has 8 cells to walk in
// whatever pack it uses. Grid coordinates (Visualizer labels, doors, forced placements) include that
// ring: the walkable cells are 1..SizeX and 1..SizeY.
//
// Long axis: X when SizeX >= SizeY. The two short ends (South / North, or West / East) use
// UCorridorData::EndWallData and EndDoorData when they are set; the long sides use WallData and DoorData.
UCLASS(Blueprintable, ClassGroup = "BuildingGenerator")
class BUILDINGGENERATOR_API AMasterCorridor : public AMasterRoom
{
	GENERATED_BODY()

public:
	// True when the corridor runs along X (its ends are the South and North faces).
	UFUNCTION(BlueprintPure, Category = "MasterCorridor")
	bool IsLongAxisX() const;

	// Walkable size in cells (the grid without its wall ring).
	UFUNCTION(BlueprintPure, Category = "MasterCorridor")
	FIntPoint GetWalkableSize() const { return RoomGridSize - FIntPoint(2, 2); }

	// True for the two short end faces.
	UFUNCTION(BlueprintPure, Category = "MasterCorridor")
	bool IsEndFace(ERoomFace Face) const;

protected:
	virtual FIntPoint ResolveRoomGridSize(FRandomStream& Stream) const override;
	virtual const UWallData* GetWallDataForFace(ERoomFace Face) const override;
	virtual const UDoorData* GetDefaultDoorDataForFace(ERoomFace Face) const override;
	virtual void PlaceCeilingMeshes_Implementation() override;

private:
	const UCorridorData* GetCorridorData() const;
};
