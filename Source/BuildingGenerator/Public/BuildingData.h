#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "FloorManager.h"
#include "RoomPlacement.h"
#include "BuildingData.generated.h"

// PARKED (2026-12-13): floors now live in the level as AFloorManager actors owned by ABuildingManager
// (AddFloor), so nothing reads UBuildingData any more. Kept so existing assets still load; it may come
// back as an optional "save building as preset".
//
// Per-floor configuration stored in UBuildingData.
USTRUCT(BlueprintType)
struct BUILDINGGENERATOR_API FFloorDefinition
{
	GENERATED_BODY()

	// Which AFloorManager subclass to spawn for this floor.
	// Leave null to use the base AFloorManager class.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor")
	TSubclassOf<AFloorManager> FloorClass;

	// Height of every room on this floor in cm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor", meta = (ClampMin = "100"))
	int32 RoomHeightCm = 300;

	// Bounding grid for this floor in cells. Validation rejects any room whose
	// footprint extends beyond these bounds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor", meta = (ClampMin = "1"))
	FIntPoint FloorGridSize = FIntPoint(20, 20);

	// All rooms on this floor. Positions (GridOrigin) are in cell units
	// relative to this floor's local grid origin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor")
	TArray<FRoomPlacement> RoomPlacements;
};

// Designer-authored building configuration. One asset = one building type. Parked — see above.
UCLASS(BlueprintType)
class BUILDINGGENERATOR_API UBuildingData : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "BuildingData|Floors")
	TArray<FFloorDefinition> Floors;
};
