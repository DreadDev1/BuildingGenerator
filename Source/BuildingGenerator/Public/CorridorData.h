#pragma once

#include "CoreMinimal.h"
#include "RoomData.h"
#include "CorridorData.generated.h"

// RoomData for AMasterCorridor. Everything a room uses (FloorData, CeilingData, WallData, DoorData,
// ForcedPlacements) works the same; this adds what only corridors need.
UCLASS(BlueprintType)
class BUILDINGGENERATOR_API UCorridorData : public URoomData
{
	GENERATED_BODY()

public:
	// Wall style for the two short ends of the corridor (e.g. flat end panels or a bulkhead).
	// Empty = the ends use WallData, like the long sides.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CorridorData")
	TObjectPtr<UWallData> EndWallData;

	// Door style for doors on the two short ends, used when a door has no DoorDataOverride.
	// Empty = the ends use DoorData, like the long sides. For a curved-shell door on flat end walls
	// (Pack F) use a UCurvedEndDoorData, which adds the side caps that close the shell's open sides.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CorridorData")
	TObjectPtr<UDoorData> EndDoorData;

	// Ceiling height in cm above the floor for corridors using this data. 0 = the height passed in by
	// FloorManager (or PreviewRoomHeightCm when previewing), like a room.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CorridorData", meta = (ClampMin = "0"))
	int32 CorridorHeightCm = 0;
};
