#pragma once

#include "CoreMinimal.h"
#include "RoomData.h"
#include "DoorData.h"
#include "RoomPlacement.generated.h"

class AMasterRoom;

UENUM(BlueprintType)
enum class ERoomFace : uint8
{
	North	UMETA(DisplayName = "North  (+X)"),
	South	UMETA(DisplayName = "South  (-X)"),
	East	UMETA(DisplayName = "East   (+Y)"),
	West	UMETA(DisplayName = "West   (-Y)")
};

USTRUCT(BlueprintType)
struct BUILDINGGENERATOR_API FDoorPlacement
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	ERoomFace Face = ERoomFace::North;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 CellOffset = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UDoorData> DoorDataOverride = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bIsExteriorDoor = false;

	// Length in cells of a passage built outside this door in this room's own style: floor and ceiling
	// tiles across the door's width, and a 1-wide wall module on each side. AFloorManager sets it on a
	// corridor door when a room is attached there (FRoomPlacement::Attach), to bridge the gap between the
	// corridor and the room. 0 = no passage.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0"))
	int32 ConnectorCells = 0;
};

// Snaps a room to one of its floor's corridor doorways (AFloorManager::CorridorPlacements).
// FloorManager then places the room itself: against the corridor (or AFloorManager::ConnectorCells out
// from it, with a passage between), with the room's matching door added on the facing wall and lined up
// with the doorway. GridOrigin and RotationDegrees are ignored for an attached room. Like any room, it is
// not built if it leaves the floor or lands on an earlier corridor or room.
USTRUCT(BlueprintType)
struct BUILDINGGENERATOR_API FRoomAttachment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bAttachToCorridor = false;

	// Index into the floor's CorridorPlacements.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "bAttachToCorridor", ClampMin = "0"))
	int32 CorridorIndex = 0;

	// Index into that corridor's Doors.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "bAttachToCorridor", ClampMin = "0"))
	int32 DoorIndex = 0;

	// Slides the room along the doorway's wall, in cells (+ toward +X for doors on East / West walls,
	// toward +Y for doors on North / South walls). 0 = the room is centred on the door. The room's door
	// always stays off its corners.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "bAttachToCorridor"))
	int32 SlideCells = 0;
};

USTRUCT(BlueprintType)
struct BUILDINGGENERATOR_API FRoomPlacement
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TSubclassOf<AMasterRoom> RoomClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<URoomData> RoomDataAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint GridOrigin = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint SizeOverride = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 RotationDegrees = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FDoorPlacement> Doors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bIsEntranceRoom = false;

	// Forced floor placements for this room only. They win over RoomData's list where they overlap.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FForcedPlacement> ForcedPlacements;

	// Rooms only: snap this room to a corridor doorway instead of placing it by GridOrigin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FRoomAttachment Attach;
};
