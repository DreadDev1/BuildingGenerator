#include "FloorManager.h"
#include "BuildingManager.h"
#include "BuildingMathUtils.h"
#include "CorridorData.h"
#include "DoorData.h"
#include "MasterCorridor.h"
#include "MasterRoom.h"
#include "RoomData.h"
#include "BGDevLog.h"

#if WITH_EDITOR
#include "BGVisualizer.h"
#include "Components/TextRenderComponent.h"
#endif

// ============================================================
// Layout helpers (floor-cell maths shared by ResolveLayout and the preview)
// ============================================================

namespace FloorLayout
{
	constexpr float CellSize = 100.f;

	static int32 DoorWidthCells(const UDoorData* DoorData)
	{
		if (!IsValid(DoorData)) return 2;
		switch (DoorData->DoorWidth)
		{
		case EDoorWidth::FourCell:  return 4;
		case EDoorWidth::ThreeCell: return 3;
		default:                    return 2;
		}
	}

	// SizeOverride, or the RoomData's MinRoomSize when it is not set. For a corridor this is the walkable size.
	static FIntPoint PlacementSize(const FRoomPlacement& P)
	{
		if (P.SizeOverride.X > 0 && P.SizeOverride.Y > 0) return P.SizeOverride;
		return IsValid(P.RoomDataAsset) ? P.RoomDataAsset->MinRoomSize : FIntPoint(1, 1);
	}

	// Footprint in floor cells: a corridor's walkable size plus its wall ring; a room's grid, turned by
	// its rotation.
	static FIntPoint FootprintSize(const FRoomPlacement& P, bool bCorridor)
	{
		FIntPoint S = PlacementSize(P);
		if (bCorridor) return FIntPoint(FMath::Max(1, S.X) + 2, FMath::Max(1, S.Y) + 2);
		if (P.RotationDegrees == 90 || P.RotationDegrees == 270) Swap(S.X, S.Y);
		return S;
	}

	// The door style the spawned MasterRoom / MasterCorridor will use for this door
	// (AMasterRoom::GetEffectiveDoorData).
	static UDoorData* DoorDataFor(const FRoomPlacement& P, const FDoorPlacement& Door, bool bCorridor)
	{
		if (IsValid(Door.DoorDataOverride)) return Door.DoorDataOverride.Get();
		const URoomData* RD = P.RoomDataAsset;
		if (!IsValid(RD)) return nullptr;
		if (bCorridor)
		{
			if (const UCorridorData* CD = Cast<UCorridorData>(RD))
			{
				const FIntPoint Walk  = PlacementSize(P);
				const bool      bLongX = Walk.X >= Walk.Y;
				const bool      bEnd   = bLongX ? (Door.Face == ERoomFace::North || Door.Face == ERoomFace::South)
				                                : (Door.Face == ERoomFace::East  || Door.Face == ERoomFace::West);
				if (bEnd && IsValid(CD->EndDoorData)) return CD->EndDoorData.Get();
			}
		}
		return RD->DoorData.Get();
	}

	// Floor cell of the i-th cell of a door on a footprint (its wall-ring cell).
	static FIntPoint DoorCell(FIntPoint Origin, FIntPoint Size, const FDoorPlacement& Door, int32 i)
	{
		// North=+X / South=-X doors run along Y; East=+Y / West=-Y doors run along X.
		switch (Door.Face)
		{
		case ERoomFace::North: return FIntPoint(Origin.X + Size.X - 1,      Origin.Y + Door.CellOffset + i);
		case ERoomFace::South: return FIntPoint(Origin.X,                   Origin.Y + Door.CellOffset + i);
		case ERoomFace::East:  return FIntPoint(Origin.X + Door.CellOffset + i, Origin.Y + Size.Y - 1);
		default:               return FIntPoint(Origin.X + Door.CellOffset + i, Origin.Y);
		}
	}

	static bool Overlaps(FIntPoint AO, FIntPoint AS, FIntPoint BO, FIntPoint BS)
	{
		return AO.X < BO.X + BS.X && AO.X + AS.X > BO.X && AO.Y < BO.Y + BS.Y && AO.Y + AS.Y > BO.Y;
	}

	static const TCHAR* FaceName(ERoomFace Face)
	{
		switch (Face)
		{
		case ERoomFace::North: return TEXT("North");
		case ERoomFace::South: return TEXT("South");
		case ERoomFace::East:  return TEXT("East");
		case ERoomFace::West:  return TEXT("West");
		default:               return TEXT("?");
		}
	}
}

AFloorManager::AFloorManager()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	DevLog = CreateDefaultSubobject<UBGDevLog>(TEXT("DevLog"));

#if WITH_EDITOR
	Visualizer = CreateDefaultSubobject<UBGVisualizer>(TEXT("Visualizer"));
	// Floor-level grid: thin gray lines, on by default (PreviewLayout's main feature).
	Visualizer->GridColor          = FColor(80, 80, 80);
	Visualizer->GridLineThickness  = 1.f;
	Visualizer->bShowGrid          = true;
	Visualizer->bShowCoordinates   = true;
	Visualizer->OnCreateTextComponent.BindUObject(this, &AFloorManager::CreateDebugTextComponent);
	Visualizer->OnDestroyTextComponent.BindUObject(this, &AFloorManager::DestroyDebugTextComponent);
	Visualizer->OnRedrawRequested.BindUObject(this, &AFloorManager::PreviewLayout);
#endif
}

// ============================================================
// Layout
// ============================================================

bool AFloorManager::ResolveLayout(TArray<FRoomPlacement>& OutCorridors, TArray<FRoomPlacement>& OutRooms,
	TArray<FString>& OutErrors, TArray<ELayoutResult>* OutCorridorResults, TArray<ELayoutResult>* OutRoomResults) const
{
	using namespace FloorLayout;

	OutCorridors = CorridorPlacements;
	OutRooms     = RoomPlacements;
	const int32 ErrorsBefore = OutErrors.Num();

	TArray<ELayoutResult> CorridorResults;
	TArray<ELayoutResult> RoomResults;
	CorridorResults.Init(ELayoutResult::Built, OutCorridors.Num());
	RoomResults.Init(ELayoutResult::Built, OutRooms.Num());

	// Cells taken so far, in build order: corridors, then rooms and their passages. A later piece that
	// lands on one of these is not built.
	struct FClaim
	{
		FString   Label;
		FIntPoint Origin;
		FIntPoint Size;
	};
	TArray<FClaim> Claims;

	auto InBounds = [this](FIntPoint O, FIntPoint S)
	{
		return O.X >= 0 && O.Y >= 0 && O.X + S.X <= FloorGridSize.X && O.Y + S.Y <= FloorGridSize.Y;
	};
	auto FindClaim = [&Claims](FIntPoint O, FIntPoint S) -> const FClaim*
	{
		for (const FClaim& C : Claims)
		{
			if (Overlaps(O, S, C.Origin, C.Size)) return &C;
		}
		return nullptr;
	};
	auto OutsideMessage = [this](const FString& Label, FIntPoint O, FIntPoint S)
	{
		return FString::Printf(TEXT("%s at (%d,%d) size %dx%d leaves the floor (FloorGridSize %dx%d) - not built"),
			*Label, O.X, O.Y, S.X, S.Y, FloorGridSize.X, FloorGridSize.Y);
	};

	// ---- Corridors ----
	for (int32 c = 0; c < OutCorridors.Num(); ++c)
	{
		FRoomPlacement& Corridor = OutCorridors[c];
		if (!Corridor.RoomClass) Corridor.RoomClass = AMasterCorridor::StaticClass();

		const FString   Label = FString::Printf(TEXT("C%d"), c);
		const FIntPoint Size  = FootprintSize(Corridor, /*bCorridor*/ true);
		if (!InBounds(Corridor.GridOrigin, Size))
		{
			OutErrors.Add(OutsideMessage(Label, Corridor.GridOrigin, Size));
			CorridorResults[c] = ELayoutResult::Blocked;
			continue;
		}
		if (const FClaim* Hit = FindClaim(Corridor.GridOrigin, Size))
		{
			OutErrors.Add(FString::Printf(TEXT("%s lands on %s - not built"), *Label, *Hit->Label));
			CorridorResults[c] = ELayoutResult::Blocked;
			continue;
		}
		Claims.Add({ Label, Corridor.GridOrigin, Size });
	}

	// ---- Rooms ----
	TSet<FIntPoint> UsedDoorways;   // (corridor index, door index)
	for (int32 r = 0; r < OutRooms.Num(); ++r)
	{
		FRoomPlacement&        Room  = OutRooms[r];
		const FRoomAttachment& A     = Room.Attach;
		const FString          Label = FString::Printf(TEXT("R%d"), r);

		auto Unplaced = [&](const FString& Message)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: %s - not built"), *Label, *Message));
			RoomResults[r] = ELayoutResult::Unplaced;
		};

		// Attached rooms: work out where the room goes. Nothing is committed until it is known to fit.
		FDoorPlacement* CorridorDoor = nullptr;
		FDoorPlacement  RoomDoor;
		FIntPoint       PassageOrigin(0, 0);
		FIntPoint       PassageSize(0, 0);
		const int32     Gap = ConnectorCells;

		if (A.bAttachToCorridor)
		{
			if (!OutCorridors.IsValidIndex(A.CorridorIndex))
			{
				Unplaced(FString::Printf(TEXT("attached to corridor %d, which does not exist"), A.CorridorIndex));
				continue;
			}
			if (CorridorResults[A.CorridorIndex] != ELayoutResult::Built)
			{
				Unplaced(FString::Printf(TEXT("attached to C%d, which is not built"), A.CorridorIndex));
				continue;
			}
			FRoomPlacement& Corridor = OutCorridors[A.CorridorIndex];
			if (!Corridor.Doors.IsValidIndex(A.DoorIndex))
			{
				Unplaced(FString::Printf(TEXT("C%d has no door %d"), A.CorridorIndex, A.DoorIndex));
				continue;
			}
			if (UsedDoorways.Contains(FIntPoint(A.CorridorIndex, A.DoorIndex)))
			{
				Unplaced(FString::Printf(TEXT("C%d door %d already has a room"), A.CorridorIndex, A.DoorIndex));
				continue;
			}

			CorridorDoor = &Corridor.Doors[A.DoorIndex];
			UDoorData*      DoorData     = DoorDataFor(CorridorPlacements[A.CorridorIndex], *CorridorDoor, /*bCorridor*/ true);
			const int32     Width        = DoorWidthCells(DoorData);
			const FIntPoint CorridorSize = FootprintSize(Corridor, /*bCorridor*/ true);
			const FIntPoint RoomSize     = PlacementSize(Room);   // attached rooms are never rotated

			// The room's door sits on its wall facing the corridor, centred (or slid), never on a corner.
			const bool  bDoorAlongY = (CorridorDoor->Face == ERoomFace::North || CorridorDoor->Face == ERoomFace::South);
			const int32 FaceLen     = bDoorAlongY ? RoomSize.Y : RoomSize.X;
			const int32 MaxOffset   = FaceLen - 1 - Width;
			if (MaxOffset < 1)
			{
				Unplaced(FString::Printf(TEXT("is too small (%dx%d) for a %d-cell door"), RoomSize.X, RoomSize.Y, Width));
				continue;
			}
			const int32 RoomDoorOffset = FMath::Clamp((FaceLen - Width) / 2 - A.SlideCells, 1, MaxOffset);

			// The corridor's door cell, then the room Gap cells further out, lined up with it. The passage
			// (if any) is the Width x Gap strip in between.
			const FIntPoint DoorStart = DoorCell(Corridor.GridOrigin, CorridorSize, *CorridorDoor, 0);
			const FIntPoint CO        = Corridor.GridOrigin;
			FIntPoint       Origin;
			switch (CorridorDoor->Face)
			{
			case ERoomFace::North:
				Origin        = FIntPoint(CO.X + CorridorSize.X + Gap, DoorStart.Y - RoomDoorOffset);
				PassageOrigin = FIntPoint(CO.X + CorridorSize.X, DoorStart.Y);
				PassageSize   = FIntPoint(Gap, Width);
				break;
			case ERoomFace::South:
				Origin        = FIntPoint(CO.X - Gap - RoomSize.X, DoorStart.Y - RoomDoorOffset);
				PassageOrigin = FIntPoint(CO.X - Gap, DoorStart.Y);
				PassageSize   = FIntPoint(Gap, Width);
				break;
			case ERoomFace::East:
				Origin        = FIntPoint(DoorStart.X - RoomDoorOffset, CO.Y + CorridorSize.Y + Gap);
				PassageOrigin = FIntPoint(DoorStart.X, CO.Y + CorridorSize.Y);
				PassageSize   = FIntPoint(Width, Gap);
				break;
			default:
				Origin        = FIntPoint(DoorStart.X - RoomDoorOffset, CO.Y - Gap - RoomSize.Y);
				PassageOrigin = FIntPoint(DoorStart.X, CO.Y - Gap);
				PassageSize   = FIntPoint(Width, Gap);
				break;
			}

			Room.GridOrigin      = Origin;
			Room.SizeOverride    = RoomSize;
			Room.RotationDegrees = 0;

			RoomDoor.Face             = FBuildingMath::Opposite(CorridorDoor->Face);
			RoomDoor.CellOffset       = RoomDoorOffset;
			RoomDoor.DoorDataOverride = DoorData;   // same door style both ends, so the widths match
		}

		// Every room, attached or placed by hand: it must stay on the floor and off the pieces before it.
		const FIntPoint Size        = FootprintSize(Room, /*bCorridor*/ false);
		const bool      bHasPassage = CorridorDoor && Gap > 0;
		if (!InBounds(Room.GridOrigin, Size) || (bHasPassage && !InBounds(PassageOrigin, PassageSize)))
		{
			OutErrors.Add(OutsideMessage(Label, Room.GridOrigin, Size));
			RoomResults[r] = ELayoutResult::Blocked;
			continue;
		}
		const FClaim* Hit = FindClaim(Room.GridOrigin, Size);
		if (!Hit && bHasPassage) Hit = FindClaim(PassageOrigin, PassageSize);
		if (Hit)
		{
			OutErrors.Add(FString::Printf(TEXT("%s lands on %s - not built"), *Label, *Hit->Label));
			RoomResults[r] = ELayoutResult::Blocked;
			continue;
		}

		// It fits: commit.
		Claims.Add({ Label, Room.GridOrigin, Size });
		if (CorridorDoor)
		{
			Room.Doors.Add(RoomDoor);
			CorridorDoor->ConnectorCells = Gap;   // the corridor builds the passage (if any), in its own style
			UsedDoorways.Add(FIntPoint(A.CorridorIndex, A.DoorIndex));
			if (bHasPassage)
			{
				Claims.Add({ Label + TEXT(" passage"), PassageOrigin, PassageSize });
			}
		}
	}

	if (OutCorridorResults) *OutCorridorResults = MoveTemp(CorridorResults);
	if (OutRoomResults)     *OutRoomResults     = MoveTemp(RoomResults);
	return OutErrors.Num() == ErrorsBefore;
}

// ============================================================
// Generation
// ============================================================

void AFloorManager::GenerateLayoutWith(ABuildingManager* BuildingManager)
{
	if (!IsValid(BuildingManager))
	{
		DevLog->LogCritical(TEXT("GenerateLayoutWith: BuildingManager is null"));
		return;
	}
	SpawnLayout(BuildingManager, 0);
}

void AFloorManager::SpawnLayout(ABuildingManager* BuildingManager, int32 StandaloneSeed)
{
	UWorld* World = GetWorld();
	if (!World) return;

	ClearLayout();

	TArray<FRoomPlacement> Corridors;
	TArray<FRoomPlacement> Rooms;
	TArray<FString>        Errors;
	TArray<ELayoutResult>  CorridorResults;
	TArray<ELayoutResult>  RoomResults;
	ResolveLayout(Corridors, Rooms, Errors, &CorridorResults, &RoomResults);
	for (const FString& Err : Errors)
	{
		DevLog->LogCritical(Err);
	}

	auto SpawnOne = [&](const FRoomPlacement& P)
	{
		if (!P.RoomClass)
		{
			DevLog->LogImportant(TEXT("SpawnLayout: placement has no RoomClass, skipping"), EBGLogCategory::Generation);
			return;
		}

		// Relative to this floor, so the whole building moves and turns with its BuildingManager.
		const FTransform Local(FRotator(0.f, static_cast<float>(P.RotationDegrees), 0.f),
		                       FVector(P.GridOrigin.X * FloorLayout::CellSize, P.GridOrigin.Y * FloorLayout::CellSize, 0.f));
		const FTransform SpawnTransform = Local * GetActorTransform();

		AMasterRoom* Room = nullptr;
		if (BuildingManager)
		{
			Room = BuildingManager->RequestRoomSpawn(P.RoomClass, SpawnTransform, P, RoomHeightCm);
		}
		else
		{
			FActorSpawnParameters Params;
			Params.Owner = this;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Room = World->SpawnActor<AMasterRoom>(P.RoomClass, SpawnTransform, Params);
			if (IsValid(Room))
			{
				Room->InitializeRoom(P, StandaloneSeed, RoomHeightCm);
			}
		}
		if (!IsValid(Room)) return;

		Room->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
#if WITH_EDITOR
		if (IsTemporarilyHiddenInEditor())
		{
			Room->SetIsTemporarilyHiddenInEditor(true);
		}
#endif
		SpawnedRooms.Add(Room);
	};

	// Only what ResolveLayout marked Built: nothing outside the floor, nothing on top of another piece.
	for (int32 i = 0; i < Corridors.Num(); ++i)
	{
		if (CorridorResults[i] == ELayoutResult::Built)
		{
			SpawnOne(Corridors[i]);
		}
	}
	const int32 CorridorCount = SpawnedRooms.Num();
	for (int32 i = 0; i < Rooms.Num(); ++i)
	{
		if (RoomResults[i] == ELayoutResult::Built)
		{
			SpawnOne(Rooms[i]);
		}
	}

	DevLog->LogImportant(
		FString::Printf(TEXT("SpawnLayout: %d corridor(s) and %d room(s) on FloorIndex %d%s, %d not built%s"),
			CorridorCount, SpawnedRooms.Num() - CorridorCount, FloorIndex,
			BuildingManager ? TEXT("") : TEXT(" (standalone, seed 0)"),
			(Corridors.Num() + Rooms.Num()) - SpawnedRooms.Num(),
			Errors.Num() > 0 ? TEXT(" (see the messages above)") : TEXT("")),
		EBGLogCategory::Generation);
}

void AFloorManager::ClearLayout()
{
	for (TObjectPtr<AMasterRoom>& Room : SpawnedRooms)
	{
		if (IsValid(Room))
		{
			Room->Destroy();
		}
	}
	SpawnedRooms.Empty();
}

// ============================================================
// Editor
// ============================================================

#if WITH_EDITOR

void AFloorManager::PreviewLayout()
{
	ClearPreview();
	DrawPreview();
}

void AFloorManager::DrawPreview()
{
	using namespace FloorLayout;

	if (!GetWorld()) return;

	constexpr float ZDraw = 5.f;
	const FVector FloorOrigin = GetActorLocation();

	// ----------------------------------------------------------------
	// Resolved layout: what GenerateLayout / SpawnBuilding will spawn
	// ----------------------------------------------------------------

	TArray<FRoomPlacement> Corridors;
	TArray<FRoomPlacement> Rooms;
	TArray<FString>        Errors;     // not built (from ResolveLayout)
	TArray<FString>        Warnings;   // built, but a door on a room placed by hand has nothing to meet
	TArray<ELayoutResult>  CorridorResults;
	TArray<ELayoutResult>  RoomResults;
	ResolveLayout(Corridors, Rooms, Errors, &CorridorResults, &RoomResults);

	struct FFootprint
	{
		FString   Label;
		FIntPoint Origin;
		FIntPoint Size;
		bool      bCorridor;
		int32     Index;    // into Corridors or Rooms
		bool      bBuilt;   // false = drawn red where it would have gone
	};

	// Everything that has a position: built pieces, and blocked ones (outside the floor / on another piece).
	// Attached rooms whose doorway could not be used have no position and are only listed in the log.
	TArray<FFootprint> Footprints;
	for (int32 i = 0; i < Corridors.Num(); ++i)
	{
		Footprints.Add({ FString::Printf(TEXT("C%d"), i), Corridors[i].GridOrigin, FootprintSize(Corridors[i], true),
			true, i, CorridorResults[i] == ELayoutResult::Built });
	}
	for (int32 i = 0; i < Rooms.Num(); ++i)
	{
		if (RoomResults[i] == ELayoutResult::Unplaced) continue;
		Footprints.Add({ FString::Printf(TEXT("R%d"), i), Rooms[i].GridOrigin, FootprintSize(Rooms[i], false),
			false, i, RoomResults[i] == ELayoutResult::Built });
	}

	// Doorways of built corridors, and the passage cells in front of those that have a room attached.
	TArray<FIntPoint> ConnectorCellList;
	TArray<FIntPoint> DoorCellList;
	for (int32 c = 0; c < Corridors.Num(); ++c)
	{
		if (CorridorResults[c] != ELayoutResult::Built) continue;
		const FRoomPlacement& P    = Corridors[c];
		const FIntPoint       Size = FootprintSize(P, true);
		for (const FDoorPlacement& Door : P.Doors)
		{
			const int32     Width = DoorWidthCells(DoorDataFor(P, Door, true));
			const FIntPoint Out   = FBuildingMath::ToIntPoint(Door.Face);
			for (int32 i = 0; i < Width; ++i)
			{
				const FIntPoint Cell = DoorCell(P.GridOrigin, Size, Door, i);
				DoorCellList.Add(Cell);
				for (int32 K = 0; K < Door.ConnectorCells; ++K)
				{
					ConnectorCellList.Add(Cell + Out * (K + 1));
				}
			}
		}
	}

	TSet<int32> WarningFootprints;
	auto FlagWarning = [&](int32 FootprintIndex, const FString& Message)
	{
		WarningFootprints.Add(FootprintIndex);
		Warnings.Add(Message);
	};

	// Door checks on built rooms placed by hand (attached rooms get theirs from the corridor). These are
	// warnings: the room is still built.
	auto FindAdjacent = [&](const FFootprint& F, ERoomFace Face) -> int32
	{
		for (int32 b = 0; b < Footprints.Num(); ++b)
		{
			const FFootprint& B = Footprints[b];
			if (!B.bBuilt) continue;
			if (B.bCorridor == F.bCorridor && B.Index == F.Index) continue;
			bool bTouching = false;
			bool bOverlap  = false;
			switch (Face)
			{
			case ERoomFace::North: bTouching = (B.Origin.X == F.Origin.X + F.Size.X); break;
			case ERoomFace::South: bTouching = (B.Origin.X + B.Size.X == F.Origin.X); break;
			case ERoomFace::East:  bTouching = (B.Origin.Y == F.Origin.Y + F.Size.Y); break;
			case ERoomFace::West:  bTouching = (B.Origin.Y + B.Size.Y == F.Origin.Y); break;
			}
			bOverlap = (Face == ERoomFace::North || Face == ERoomFace::South)
				? (B.Origin.Y < F.Origin.Y + F.Size.Y && B.Origin.Y + B.Size.Y > F.Origin.Y)
				: (B.Origin.X < F.Origin.X + F.Size.X && B.Origin.X + B.Size.X > F.Origin.X);
			if (bTouching && bOverlap) return b;
		}
		return -1;
	};

	for (int32 f = 0; f < Footprints.Num(); ++f)
	{
		const FFootprint& F = Footprints[f];
		if (F.bCorridor || !F.bBuilt) continue;
		const FRoomPlacement& P = Rooms[F.Index];
		if (P.Attach.bAttachToCorridor) continue;

		for (const FDoorPlacement& Door : P.Doors)
		{
			const int32 Adj = FindAdjacent(F, Door.Face);

			if (Adj < 0 && !Door.bIsExteriorDoor)
			{
				FlagWarning(f, FString::Printf(TEXT("%s has an orphan door on its %s face (nothing next to it)"), *F.Label, FaceName(Door.Face)));
			}

			if (Door.bIsExteriorDoor)
			{
				bool bOnPerimeter = false;
				switch (Door.Face)
				{
				case ERoomFace::South: bOnPerimeter = (F.Origin.X == 0); break;
				case ERoomFace::North: bOnPerimeter = (F.Origin.X + F.Size.X == FloorGridSize.X); break;
				case ERoomFace::West:  bOnPerimeter = (F.Origin.Y == 0); break;
				case ERoomFace::East:  bOnPerimeter = (F.Origin.Y + F.Size.Y == FloorGridSize.Y); break;
				}
				if (!bOnPerimeter)
				{
					FlagWarning(f, FString::Printf(TEXT("%s has an exterior door on a non-perimeter %s face"), *F.Label, FaceName(Door.Face)));
				}
			}

			if (Adj >= 0)
			{
				const FFootprint&     AdjF    = Footprints[Adj];
				const FRoomPlacement& AdjP    = AdjF.bCorridor ? Corridors[AdjF.Index] : Rooms[AdjF.Index];
				const ERoomFace       OppFace = FBuildingMath::Opposite(Door.Face);
				const int32           MyStart = (Door.Face == ERoomFace::North || Door.Face == ERoomFace::South)
				                              ? F.Origin.Y + Door.CellOffset : F.Origin.X + Door.CellOffset;
				const int32           Width   = DoorWidthCells(DoorDataFor(P, Door, false));
				for (const FDoorPlacement& AdjDoor : AdjP.Doors)
				{
					if (AdjDoor.Face != OppFace) continue;
					const int32 AdjStart = (AdjDoor.Face == ERoomFace::North || AdjDoor.Face == ERoomFace::South)
					                     ? AdjF.Origin.Y + AdjDoor.CellOffset : AdjF.Origin.X + AdjDoor.CellOffset;
					const int32 AdjWidth = DoorWidthCells(DoorDataFor(AdjP, AdjDoor, AdjF.bCorridor));
					if (MyStart != AdjStart || Width != AdjWidth)
					{
						WarningFootprints.Add(Adj);
						FlagWarning(f, FString::Printf(TEXT("%s door (%s, start %d, width %d) misaligned with %s door (start %d, width %d)"),
							*F.Label, FaceName(Door.Face), MyStart, Width, *AdjF.Label, AdjStart, AdjWidth));
					}
				}
			}
		}
	}

	// ----------------------------------------------------------------
	// Draw
	// ----------------------------------------------------------------

	if (!Visualizer) return;

	const FVector DrawOrigin = FloorOrigin + FVector(0.f, 0.f, ZDraw);
	if (Visualizer->bShowGrid)
	{
		Visualizer->DrawBoundaryBox(FloorGridSize, CellSize, FloorOrigin, ZDraw);
		Visualizer->DrawGridLines(FloorGridSize, CellSize, DrawOrigin);
	}
	if (Visualizer->bShowCoordinates)
	{
		Visualizer->DrawGridCoordinates(FloorGridSize, CellSize, DrawOrigin, /*CoordStep*/ 5, /*ZOffset*/ 10.f);
	}

	// Free cells and the gap around corridors, merged into runs along X so big floors stay cheap to draw.
	// 0 = free, 1 = gap around a corridor (rooms attach beyond it), 2 = taken.
	TArray<uint8> Occupancy;
	Occupancy.Init(0, FMath::Max(0, FloorGridSize.X * FloorGridSize.Y));
	auto Mark = [&](FIntPoint O, FIntPoint S, uint8 Value)
	{
		for (int32 Y = FMath::Max(0, O.Y); Y < FMath::Min(FloorGridSize.Y, O.Y + S.Y); ++Y)
		{
			for (int32 X = FMath::Max(0, O.X); X < FMath::Min(FloorGridSize.X, O.X + S.X); ++X)
			{
				uint8& Cell = Occupancy[Y * FloorGridSize.X + X];
				Cell = FMath::Max(Cell, Value);
			}
		}
	};
	for (const FFootprint& F : Footprints)
	{
		if (F.bCorridor && F.bBuilt && ConnectorCells > 0)
		{
			Mark(F.Origin - FIntPoint(ConnectorCells, ConnectorCells), F.Size + FIntPoint(2 * ConnectorCells, 2 * ConnectorCells), 1);
		}
	}
	for (const FFootprint& F : Footprints)
	{
		if (F.bBuilt) Mark(F.Origin, F.Size, 2);
	}
	for (const FIntPoint& C : ConnectorCellList)  Mark(C, FIntPoint(1, 1), 2);

	auto DrawRuns = [&](uint8 Value, const FColor& Color)
	{
		for (int32 Y = 0; Y < FloorGridSize.Y; ++Y)
		{
			int32 X = 0;
			while (X < FloorGridSize.X)
			{
				if (Occupancy[Y * FloorGridSize.X + X] != Value) { ++X; continue; }
				const int32 X0 = X;
				while (X < FloorGridSize.X && Occupancy[Y * FloorGridSize.X + X] == Value) ++X;
				const float Len = (X - X0) * CellSize;
				const FVector Center = FloorOrigin + FVector(X0 * CellSize + Len * 0.5f, (Y + 0.5f) * CellSize, ZDraw + 2.f);
				Visualizer->DrawBox(Center, FVector(Len * 0.5f - 10.f, CellSize * 0.5f - 10.f, 1.f), Color, 1.5f);
			}
		}
	};
	DrawRuns(0, FColor(60, 150, 60));    // free
	DrawRuns(1, FColor(150, 130, 40));   // gap around corridors

	// Footprints: corridors cyan, rooms green; red = not built (where it would have gone); magenta = built,
	// but a door has nothing to meet.
	for (int32 f = 0; f < Footprints.Num(); ++f)
	{
		const FFootprint& F     = Footprints[f];
		const FColor      Color = !F.bBuilt                     ? FColor::Red
		                        : WarningFootprints.Contains(f) ? FColor::Magenta
		                        : (F.bCorridor ? FColor(0, 200, 255) : FColor::Green);
		const float       W      = F.Size.X * CellSize;
		const float       H      = F.Size.Y * CellSize;
		const FVector     Center = FloorOrigin + FVector(F.Origin.X * CellSize + W * 0.5f, F.Origin.Y * CellSize + H * 0.5f, ZDraw + 10.f);

		Visualizer->DrawBox(Center, FVector(W * 0.5f, H * 0.5f, 8.f), Color, 6.f);

		FString Label = FString::Printf(TEXT("[%s] %dx%d"), *F.Label, F.Size.X, F.Size.Y);
		if (!F.bCorridor && Rooms[F.Index].Attach.bAttachToCorridor)
		{
			Label += FString::Printf(TEXT(" > C%d.D%d"), Rooms[F.Index].Attach.CorridorIndex, Rooms[F.Index].Attach.DoorIndex);
		}
		if (!F.bBuilt)
		{
			Label += TEXT(" NOT BUILT");
		}
		Visualizer->CreateLabel(Center + FVector(0.f, 0.f, 15.f), Label, Color);
	}

	// Corridor doorways (yellow) and the passages in front of attached ones (orange).
	for (const FIntPoint& Cell : DoorCellList)
	{
		const FVector C = FloorOrigin + FVector((Cell.X + 0.5f) * CellSize, (Cell.Y + 0.5f) * CellSize, ZDraw + 20.f);
		Visualizer->DrawBox(C, FVector(40.f, 40.f, 12.f), FColor::Yellow, 4.f);
	}
	for (const FIntPoint& Cell : ConnectorCellList)
	{
		const FVector C = FloorOrigin + FVector((Cell.X + 0.5f) * CellSize, (Cell.Y + 0.5f) * CellSize, ZDraw + 20.f);
		Visualizer->DrawBox(C, FVector(40.f, 40.f, 12.f), FColor::Orange, 4.f);
	}

	// ----------------------------------------------------------------
	// Log results
	// ----------------------------------------------------------------

	DevLog->LogSectionHeader(TEXT("PreviewLayout"));
	if (Errors.Num() == 0 && Warnings.Num() == 0)
	{
		DevLog->LogImportant(
			FString::Printf(TEXT("Valid — %d corridor(s), %d room(s), FloorIndex %d"), Corridors.Num(), Rooms.Num(), FloorIndex),
			EBGLogCategory::Generation);
	}
	if (Errors.Num() > 0)
	{
		DevLog->LogCritical(FString::Printf(TEXT("PreviewLayout: %d piece(s) will not be built:"), Errors.Num()));
		for (const FString& Err : Errors)
		{
			DevLog->LogCritical(Err);
		}
	}
	if (Warnings.Num() > 0)
	{
		DevLog->LogImportant(FString::Printf(TEXT("PreviewLayout: %d door warning(s):"), Warnings.Num()), EBGLogCategory::Generation);
		for (const FString& Warning : Warnings)
		{
			DevLog->LogImportant(Warning, EBGLogCategory::Generation);
		}
	}
}

void AFloorManager::GenerateLayout()
{
	// Standalone editor path: spawns directly with seed 0 for layout testing.
	// For full building generation with the correct seed, use ABuildingManager::SpawnBuilding.
	SpawnLayout(nullptr, 0);
}

void AFloorManager::ClearPreview()
{
	if (Visualizer)
	{
		Visualizer->ClearDebugDrawings();
	}
}

void AFloorManager::SetFloorHiddenInEditor(bool bHide)
{
	SetIsTemporarilyHiddenInEditor(bHide);
	for (TObjectPtr<AMasterRoom>& Room : SpawnedRooms)
	{
		if (IsValid(Room))
		{
			Room->SetIsTemporarilyHiddenInEditor(bHide);
		}
	}
}

void AFloorManager::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// A floor's height decides where the floors above it sit.
	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(AFloorManager, RoomHeightCm))
	{
		if (ABuildingManager* Building = Cast<ABuildingManager>(GetAttachParentActor()))
		{
			Building->RestackFloors();
		}
	}
}

UTextRenderComponent* AFloorManager::CreateDebugTextComponent(FVector WorldPosition, FString Text, FColor Color, float Scale)
{
	UTextRenderComponent* TextComp = NewObject<UTextRenderComponent>(this);
	if (!TextComp) return nullptr;

	TextComp->RegisterComponent();
	TextComp->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
	TextComp->SetWorldLocation(WorldPosition);
	TextComp->SetWorldRotation(Visualizer ? Visualizer->CoordinateTextRotation : FRotator(90.f, 180.f, 0.f)); // face up so labels read from above
	TextComp->SetText(FText::FromString(Text));
	TextComp->SetTextRenderColor(Color);
	TextComp->SetWorldSize(Scale * 24.f);
	TextComp->SetHorizontalAlignment(EHTA_Center);
	TextComp->SetVerticalAlignment(EVRTA_TextCenter);
	return TextComp;
}

void AFloorManager::DestroyDebugTextComponent(UTextRenderComponent* TextComp)
{
	if (IsValid(TextComp))
	{
		TextComp->DestroyComponent();
	}
}

#endif // WITH_EDITOR
