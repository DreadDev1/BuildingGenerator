#pragma once

#include "CoreMinimal.h"
#include "DoorData.h"
#include "WallData.h"
#include "CurvedEndDoorData.generated.h"

// DoorData for a curved-shell doorway (Pack F's Wall_BA_4m_Door) set into a flat wall, such as the short
// end of a corridor. The door mesh is a piece of the curved shell, so on a flat wall its two curved sides
// are open. SideCapModule closes them: one cap goes in each cell next to the opening, in the SideCapLength
// cm nearest the door, with the door's DoorPlacementOffset. Everything else works like UDoorData.
//
// The cap is authored like a WallData run cap (Pack F: Base Wall_B_End_05m, Top Wall_B_End_05m with
// Pitch -90) for the side where the door is at its local +Y; the generator mirrors it for the other side.
// Doors on a curved wall (a corridor's long sides) do not need caps: use a plain UDoorData there.
UCLASS(BlueprintType)
class BUILDINGGENERATOR_API UCurvedEndDoorData : public UDoorData
{
	GENERATED_BODY()

public:
	// Stacked like a wall module (Base / Middle1 / Middle2 / Top, per-slot adjust, stack heights).
	// CellsWide and Weight are ignored. PlacementOffset is added on top of the door's DoorPlacementOffset,
	// so leave it at zero for caps that line up with the door and use it only to nudge them. Its Y (and
	// each slot's Offset Y) is mirrored for the mirrored cap: a positive Y moves both caps toward the door,
	// a negative Y moves both away from it.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CurvedEndDoorData|SideCaps")
	FWallModule SideCapModule;

	// Width of each cap along the wall, in cm (Pack F: 50). The cap fills this much of the neighbouring
	// cell, on the side touching the door.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CurvedEndDoorData|SideCaps", meta = (ClampMin = "1.0", ClampMax = "100.0"))
	float SideCapLength = 50.f;
};
