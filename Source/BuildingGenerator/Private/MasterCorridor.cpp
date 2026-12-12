#include "MasterCorridor.h"
#include "CorridorData.h"
#include "WallData.h"
#include "DoorData.h"

const UCorridorData* AMasterCorridor::GetCorridorData() const
{
	return Cast<UCorridorData>(ActivePlacement.RoomDataAsset);
}

bool AMasterCorridor::IsLongAxisX() const
{
	const FIntPoint Walk = GetWalkableSize();
	return Walk.X >= Walk.Y;
}

bool AMasterCorridor::IsEndFace(ERoomFace Face) const
{
	return IsLongAxisX()
		? (Face == ERoomFace::South || Face == ERoomFace::North)
		: (Face == ERoomFace::West  || Face == ERoomFace::East);
}

FIntPoint AMasterCorridor::ResolveRoomGridSize(FRandomStream& Stream) const
{
	// SizeOverride (or RoomData Min/Max) is the walkable area; add the wall ring on every side.
	const FIntPoint Walk = Super::ResolveRoomGridSize(Stream);
	return FIntPoint(FMath::Max(1, Walk.X) + 2, FMath::Max(1, Walk.Y) + 2);
}

const UWallData* AMasterCorridor::GetWallDataForFace(ERoomFace Face) const
{
	const UCorridorData* CD = GetCorridorData();
	if (CD && IsValid(CD->EndWallData) && IsEndFace(Face))
	{
		return CD->EndWallData;
	}
	return Super::GetWallDataForFace(Face);
}

const UDoorData* AMasterCorridor::GetDefaultDoorDataForFace(ERoomFace Face) const
{
	const UCorridorData* CD = GetCorridorData();
	if (CD && IsValid(CD->EndDoorData) && IsEndFace(Face))
	{
		return CD->EndDoorData;
	}
	return Super::GetDefaultDoorDataForFace(Face);
}

void AMasterCorridor::PlaceCeilingMeshes_Implementation()
{
	// A corridor can have its own height (Pack F halls are taller than the rooms next to them).
	const UCorridorData* CD = GetCorridorData();
	if (CD && CD->CorridorHeightCm > 0)
	{
		RoomHeightCm = CD->CorridorHeightCm;
	}
	Super::PlaceCeilingMeshes_Implementation();
}
