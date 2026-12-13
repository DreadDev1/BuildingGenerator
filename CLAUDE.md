# Building Manager System — Project Reference

## How to use this file (read first)

This file is the single source of truth for this project's architecture, conventions, and
current status. Before writing or modifying any code, read the relevant section here.

When I give you a task, I will tell you:
- **What** I want done (the goal)
- **Where** it goes (which class/file)
- **Scope** — if I say "just the header" or "stub only", do not write the implementation.
  If I say "implement", write the full body. Do not go beyond the stated scope.

If something is ambiguous or would require a decision not already covered in this file,
stop and ask before writing code. Do not make architectural assumptions.

---

## 1. Project Identity

An open-world, enterable building generation system for Unreal Engine 5 (currently 5.8).
Buildings are placed at arbitrary world locations — never at world origin.
Target: C++ with full Blueprint exposure. Multiplayer baseline: 4-player co-op.
**BuildingManager is an editor-only authoring tool (Kameen, 2026-12-13; the intent from the start).** It does the
heavy lifting of placing a building's meshes; designers then adjust by hand and save the result in the level.
Buildings are never generated at runtime (not a roguelike): the game loads them as ordinary saved level content.
Single-player must also work without code changes.
The project is coded in Rider IDE. C++ is the primary language; Blueprints are for
designer access only, not for core logic.

---

## 2. Class Hierarchy and Responsibilities

```
ABuildingManager          — root actor, placed in world by designer
  └── AFloorManager       — one per floor, manages room layout for that floor
        └── AMasterRoom   — one per room, owns interior geometry
              ├── AHallwayRoom      (C++ subclass)
              ├── AStaircaseRoom    (C++ subclass)
              └── AElevatorRoom     (C++ subclass)
```

### ABuildingManager
- Placed by designer at any world location. Origin = ActorLocation. Never world 0,0,0.
- **Owns its floors in the level (2026-12-13).** `Floors` (TArray<FBuildingFloor>: `Floor` = an
  AFloorManager, read-only; `bHiddenInEditor`) is the only floor list. `AddFloor` (CallInEditor) spawns a
  FloorManager (`FloorClass`, default AFloorManager), attaches it to the BuildingManager and labels it;
  `RemoveTopFloor` clears and destroys the top one. Floors are edited directly on their FloorManager.
- `FloorGridSize` (cells) is the building footprint, pushed to every floor; the outer walls follow it.
  `DefaultFloorHeightCm` is the first floor's height; new floors copy the floor below.
- `RestackFloors()` drops dead entries and sets each floor's FloorIndex, FloorGridSize and relative Z =
  the **cumulative** RoomHeightCm of the floors below. Called by Add/Remove, SpawnBuilding,
  GenerateBuilding, a FloorGridSize edit, and AFloorManager when its RoomHeightCm changes.
- Per-floor hide (`bHiddenInEditor`) uses SetIsTemporarilyHiddenInEditor on the floor and what it spawned;
  re-applied in OnConstruction because it is not saved. Previews of visible floors are redrawn.
- Sole caller of SpawnActor for AMasterRoom instances (RequestRoomSpawn). Only spawns under HasAuthority().
  Clients never call SpawnActor for these classes.
- Holds GenerationSeed (int32, Replicated). All geometry derives from this seed.
- Owns the exterior wall mesh (separate UStaticMesh* from UWallData).
- After all rooms on a floor generate, detects exterior-facing wall cells and:
  1. Calls AMasterRoom::SuppressExteriorWallISM(Face) on those cells
  2. Places the exterior skin mesh ISMC at those positions
- Validates the vertical connection graph (staircases/elevators) before any generation.

### AFloorManager
- Lives in the level, made by ABuildingManager::AddFloor and attached to it (FloorIndex and
  FloorGridSize are set by the BuildingManager).
- `CorridorPlacements` (TArray<FRoomPlacement>) — corridors, built first. RoomClass empty =
  AMasterCorridor; RoomDataAsset a UCorridorData; GridOrigin = footprint origin incl. the wall ring;
  SizeOverride = walkable size (footprint = walkable + 2); Doors = the doorway points.
- `RoomPlacements` — rooms. A room with `Attach.bAttachToCorridor` is placed by FloorManager (see
  ResolveLayout); otherwise by GridOrigin as before.
- `ConnectorCells` (0..4, default 0) — cells between a corridor and the rooms attached to it. 0 = the room
  sits against the corridor and the two doorways meet back to back (designers' choice, 2026-12-13); >0 for
  packs whose walls reach past one cell (Pack F shells), with a passage built across the gap.
- `ResolveLayout(OutCorridors, OutRooms, OutErrors, OutCorridorResults, OutRoomResults)` — what gets
  spawned; one `ELayoutResult` (Built / Unplaced / Blocked) per corridor and room. Corridors first, then
  rooms, in list order: a piece that leaves FloorGridSize or overlaps an earlier claim (corridor, room, or
  an attached room's passage) is Blocked. For each attached room: the corridor door's DoorData (override →
  EndDoorData on ends → DoorData) and width; room size = SizeOverride or MinRoomSize (written into the
  copy; no rotation); room door offset = centred minus `SlideCells`, clamped off the corners; room
  GridOrigin = ConnectorCells beyond the corridor footprint, door lined up. Only when it fits: adds the
  room's door (opposite face, same DoorData), sets `ConnectorCells` on the corridor door, marks the
  doorway used. Unplaced: bad corridor/door index, corridor not built, doorway used twice, room too small.
  Only Built entries are spawned (SpawnLayout) — the preview and the spawn use the same rules.
- Holds RoomHeightCm (int32) — all rooms on this floor share this height; editing it restacks the building.
- Does NOT spawn actors directly in normal use. Routes through ABuildingManager::RequestRoomSpawn().
  `SpawnLayout` spawns corridors then rooms, relative to the floor's transform, and attaches each to the
  floor (hidden too if the floor is hidden).
- GenerateLayoutWith(ABuildingManager*) — non-editor method, called by ABuildingManager::SpawnBuilding.
  Also the server-side entry point for Step 8+ multiplayer generation.
- GenerateLayout() (CallInEditor) — standalone editor test: spawns rooms with seed 0 without
  needing a BuildingManager. For per-floor testing only.
- ClearLayout() — non-editor, BlueprintCallable+CallInEditor. Destroys SpawnedRooms (rooms and corridors).
- Provides WITH_EDITOR PreviewLayout (= ClearPreview + DrawPreview) and ClearPreview buttons.
  `DrawPreview` draws without flushing so BuildingManager can draw several floors; note that
  ClearPreview flushes persistent debug lines for the whole world.
- Runs validation pass in PreviewLayout — see Section 9 for validation rules.

### AMasterRoom
- Owns all ISMCs: FloorISMC, CeilingISMC, FlavorISMC (fixed, created in constructor). WallISMCPool (TArray) populated dynamically during PlaceWallMeshStacks — one ISMC per unique static mesh encountered.
- Receives FRoomPlacement and GenerationSeed via InitializeRoom() after spawn. InitializeRoom also copies
  them (and the height) into the actor's editable **Room Settings** (`PreviewPlacement` / `PreviewSeed` /
  `PreviewRoomHeightCm`, editor-only; Details category "Room", buttons **Rebuild Room** = `PreviewRoom()` and
  **Clear Room** = `ClearPreview()`), so a generated room shows what built it and can be rebuilt alone
  (2026-12-13). C++ names keep "Preview" so saved values load; labels via DisplayName. The category has no
  "|" (with the buttons in "MasterRoom|Debug" the Details panel showed the properties twice). A floor-level
  Spawn / Generate replaces the room with the floor's version.
- Runs 8-step GenerateRoomInterior sequence (see Section 5).
- Door placement is fully manual — declared in FRoomPlacement.Doors array.
- GenerationType (Uniform or BSP) comes from URoomData asset.
- bReplicates = true. Geometry is NOT replicated — regenerated locally from seed.
- Interactive elements (doors, triggers) are replicated components/actors.

### AHallwayRoom
- Thin AMasterRoom subclass. Always Uniform generation regardless of URoomData setting.
- Suppresses flavor meshes (bSuppressFlavor = true).
- Typical width: 1-2 cells (100-200cm). Variable length.

### AStaircaseRoom
- Adds ConnectsFromFloor (int32) and ConnectsToFloor (int32).
- BuildingManager validates vertical graph using these before generation.
- Stair mesh treated as a ForcedPlacement entry.

### AElevatorRoom
- Adds ConnectsFromFloor, ConnectsToFloor, ElevatorTriggerExtent (FVector), TravelTime (float).
- In v1: functions as a locked staircase room with vertical travel trigger.

---

## 3. Data Asset Hierarchy

All designer configuration lives in UDataAsset subclasses. One URoomData = one room style.

```
UBuildingData                    ← one asset per building type
  └── FFloorDefinition[]         ← one entry per floor (FloorClass + layout)
        └── FRoomPlacement[]     ← one entry per room on that floor

URoomData                        ← one asset per room style
  ├── UFloorData        (mesh set for floors)
  ├── UCeilingData      (mesh set for ceilings — same struct as UFloorData)
  ├── UWallData         (4-piece wall stack)
  └── UDoorData         (door mesh + interaction config)
```

### UBuildingData / FFloorDefinition

**PARKED (2026-12-13):** nothing reads it since floors live in the level (ABuildingManager::Floors).
Kept so existing assets load; may return as an optional "save building as preset".
`UBuildingData` was a `UDataAsset` assigned to `ABuildingManager::BuildingDataAsset` (removed). It holds
the full floor/room layout for one building type. `BuildingData.h` includes `FloorManager.h`
(for `TSubclassOf<AFloorManager>`); `FloorManager.h` does NOT include `BuildingData.h` — no
circular dependency.

| FFloorDefinition field | Type | Notes |
|---|---|---|
| FloorClass | TSubclassOf\<AFloorManager\> | Subclass to spawn for this floor. Null = base AFloorManager |
| RoomHeightCm | int32 | Height of all rooms on this floor in cm |
| FloorGridSize | FIntPoint | Bounding cell area; PreviewLayout rejects rooms outside this |
| RoomPlacements | TArray\<FRoomPlacement\> | Room layout — same struct AFloorManager uses directly |

### URoomData fields
| Field | Type | Notes |
|---|---|---|
| FloorData | UFloorData* | |
| CeilingData | UCeilingData* | |
| WallData | UWallData* | |
| DoorData | UDoorData* | default door for this style |
| GenerationType | ERoomGenerationType | Uniform or BSP |
| MinRoomSize | FIntPoint | cells |
| MaxRoomSize | FIntPoint | cells |
| FlavorMeshes | TArray\<UStaticMesh*\> | ISM decoration pool |
| FlavorDensity | float | 0.0–1.0 |
| ForcedPlacements | TArray\<FForcedPlacement\> | floor meshes pinned to cells for every room using this RoomData; placed before the random floor fill (FRoomPlacement has its own per-room list) |

### UFloorData / UCeilingData — asset-level fields
| Field | Type | Notes |
|---|---|---|
| FillMode | EFloorFillMode | `Random`: per-cell weighted pool (default). `Uniform`: one mesh chosen from the weighted pool at generation start; same mesh tiles the entire room. Different seeds → different uniform mesh. |

### UFloorData / UCeilingData — per mesh entry (FFloorMeshEntry)
| Field | Type | Notes |
|---|---|---|
| Mesh | UStaticMesh* | |
| CellsX | int32 | 1=100cm, 2=200cm, 4=400cm |
| CellsY | int32 | |
| AllowRotation | bool | non-square: both orientations always tried; flag only randomizes the starting orientation. Square: permits 0°/90°/180°/270° aesthetic rotation |
| Weight | float | weighted probability. In Uniform mode, weight controls how likely this entry is to be the one mesh chosen for the whole room |
| MeshRotation | FRotator | rotation around the mesh pivot before placement (applied as FTransform(MeshRotation) * cell transform). Roll 180 flips a floor panel so it can be used as a ceiling panel; footprint unchanged. Zero = old behaviour |

### UWallData fields
| Field | Type | Notes |
|---|---|---|
| WallModules | TArray\<FWallModule\> | module pool — bin-packed along each wall face |
| CornerMesh | UStaticMesh* | legacy single-mesh corner, used only when CornerModule.BaseMesh is empty. Pivot: BottomCenter 100×100cm. Rotated 0°/90°/180°/270° per corner. Null = no corner geometry |
| CornerModule | FWallModule | stacked corner (Base/Middle1/Middle2/Top, per-slot adjust, stack heights). Wins over CornerMesh when BaseMesh is set. Single-piece corner = BaseMesh + bUseBaseMeshOnly. Placed at the corner-cell centre with the corner yaw; PlacementOffset is in corner space (SW corner: interior toward +X/+Y). CellsWide/Weight ignored |
| bIsExteriorCapable | bool | signals BuildingManager |

### FWallModule fields (element of UWallData::WallModules)
| Field | Type | Notes |
|---|---|---|
| CellsWide | int32 | face-width in 100cm cells (1, 2, or 4) |
| bUseBaseMeshOnly | bool | single-piece module: only BaseMesh is placed; Top/Middle ignored and not required |
| MiddleMesh1 | UStaticMesh* | optional — null = 2-piece stack |
| MiddleMesh2 | UStaticMesh* | optional — only if MiddleMesh1 set |
| TopMesh | UStaticMesh* | required unless bUseBaseMeshOnly |
| PlacementOffset | FVector | wall-forward space (X=into-room, Y=along-face, Z=up). Corrects for mesh depth ≠ 100cm. Example: mesh 135cm deep → X = -35 |
| BaseMeshStackHeight | float | overrides bounding box height for stacking when > 0. Use when BB ≠ visual top of mesh |
| MiddleMesh1StackHeight | float | same, for MiddleMesh1 |
| MiddleMesh2StackHeight | float | same, for MiddleMesh2 |
| Weight | float | weighted random probability |
| BaseMeshAdjust / MiddleMesh1Adjust / MiddleMesh2Adjust / TopMeshAdjust | FWallMeshAdjust | per-slot Rotation, Scale (negative = mirror), bAutoAlign, Offset. With Rotation/Scale set and bAutoAlign on, the adjusted bounds are re-seated: wall slots back face X=0, centred Y, bottom Z=0; corner slots centred XY, bottom Z=0. Offset is added last. Stack height uses the adjusted bounds unless a StackHeight override is set. Defaults = mesh placed exactly as authored |

### UDoorData fields
| Field | Type | Notes |
|---|---|---|
| DoorMesh | UStaticMesh* | placed spanning DoorWidth cells via MakeWallTransform |
| FrameMesh | UStaticMesh* | optional — placed with the same transform as DoorMesh (author it in the door mesh's space so it sits in the opening) |
| TopMesh | UStaticMesh* | optional — stacked above DoorMesh at TopMeshZ (0 = top of DoorMesh bounds), same width and DoorPlacementOffset; e.g. the wall's top trim |
| TopMeshAdjust | FWallMeshAdjust | rotation / scale / offset for TopMesh, wall auto-align (back face X=0, centred Y, bottom Z=0) |
| TopMeshZ | float | start height of TopMesh; 0 = DoorMesh bounds Max.Z |
| DoorBaseMesh | UStaticMesh* | optional floor piece for the door's own wall-ring cells (the floor fill skips them). Placed in PlaceFloorMeshes like a floor tile: MakeCellTransform over the door cells (DoorWidth x 1) with the face yaw, so it is authored in door space (X = into room, Y = along wall) |
| DoorBaseRotation | FRotator | applied around DoorBaseMesh's pivot before placement |
| bFillFloorUnderDoor | bool | used when DoorBaseMesh is empty: fill the door cells with FloorData 1xN tiles (weighted; Uniform mode uses the room's uniform entry if it fits) |
| ColumnMesh | UStaticMesh* | placed at CellOffset-1 and CellOffset+Width (flanking cells) when bUseColumns=true. Null + bUseColumns=true = flanking cells reserved but left empty |
| DoorWidth | EDoorWidth | TwoCell (200cm), ThreeCell (300cm) or FourCell (400cm). Controls door span and column positions |
| bUseColumns | bool | Default false. When false, flanking cells are not reserved and receive normal wall modules from WallData. When true, flanking cells are reserved for ColumnMesh (cell left empty if ColumnMesh is null) |
| DoorPlacementOffset | FVector | wall-forward space (X=into-room, Y=along-face, Z=up). Corrects for door mesh depth ≠ wall face. Same convention as FWallModule::PlacementOffset |
| ColumnPlacementOffset | FVector | same convention, applied to ColumnMesh only. Set independently from DoorPlacementOffset |
| CollisionBoxExtent | FVector | trigger box size |
| InteractionType | EDoorInteraction | AutoTrigger or RequiresInput |
| bIsExteriorDoor | bool | |
| OpenSound | USoundBase* | |
| CloseSound | USoundBase* | |

---

## 4. Key Structs

### FRoomPlacement
```cpp
USTRUCT(BlueprintType)
struct FRoomPlacement
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    TSubclassOf<AMasterRoom> RoomClass;

    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    URoomData* RoomDataAsset;

    // Position in FloorManager local grid (cell units, not world units)
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    FIntPoint GridOrigin;

    // If (0,0), uses RoomData Min/MaxRoomSize
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    FIntPoint SizeOverride;

    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    int32 RotationDegrees = 0;

    // All doors for this placement — fully manual, no auto-placement
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    TArray<FDoorPlacement> Doors;

    // Marks this room as the building entrance on floor 0.
    // ABuildingManager reads this to locate where to cut the exterior skin opening.
    // Only one placement per building should have this true.
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    bool bIsEntranceRoom = false;
};
```

### FDoorPlacement
```cpp
UENUM(BlueprintType)
enum class ERoomFace : uint8
{
    North   UMETA(DisplayName = "North  (+Y)"),
    South   UMETA(DisplayName = "South  (-Y)"),
    East    UMETA(DisplayName = "East   (+X)"),
    West    UMETA(DisplayName = "West   (-X)")
};

USTRUCT(BlueprintType)
struct FDoorPlacement
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    ERoomFace Face = ERoomFace::North;

    // Start cell of the door span, 0-based from the leftmost cell of that face as seen
    // from inside the room. The span covers [CellOffset, CellOffset + DoorWidth) cells.
    // Column cells (if ColumnMesh set) occupy CellOffset-1 and CellOffset+DoorWidth.
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    int32 CellOffset = 0;

    // Overrides URoomData::DoorData for this specific door if set
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    UDoorData* DoorDataOverride = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    bool bIsExteriorDoor = false;

    // Passage length in cells built outside this door in the room's own style (FloorData / CeilingData
    // 1 x N tiles across the door width, a 1-wide WallData module on each side, facing in). Set by
    // AFloorManager on corridor doors with a room attached. 0 = none.
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    int32 ConnectorCells = 0;
};

// FRoomPlacement::Attach — snaps a room to a corridor doorway (rooms only).
USTRUCT(BlueprintType)
struct FRoomAttachment
{
    bool  bAttachToCorridor = false;
    int32 CorridorIndex = 0;   // into AFloorManager::CorridorPlacements
    int32 DoorIndex = 0;       // into that corridor's Doors
    int32 SlideCells = 0;      // slide the room along the doorway wall; 0 = centred
};
```

### FForcedPlacement
```cpp
USTRUCT(BlueprintType)
struct FForcedPlacement
{
    GENERATED_BODY()

    FIntPoint CellPosition;   // footprint origin cell (lowest X,Y), same as the Visualizer coordinate labels
    UStaticMesh* Mesh;
    int32 CellsX = 0;         // mesh's own size in cells (like FloorData), 0 = from bounds (rounded up)
    int32 CellsY = 0;
    float RotationYaw = 0.f;  // 0/90/180/270; 90/270 swap the footprint; rotated bounds' low corner aligned to the origin cell
};
```
Lists: `URoomData::ForcedPlacements` (every room using the asset) and `FRoomPlacement::ForcedPlacements`
(one room; includes MasterRoom PreviewPlacement). Floors: `PlaceForcedFloorMeshes` runs inside Step 3
before the random fill — per-room entries first, then RoomData entries; each claims its cells and the
fill works around them. An entry is skipped with a DevLog warning if it has no mesh, leaves the floor
cells (wall ring / out of range), or overlaps an earlier forced entry. Wall-module overrides are next
(Step 6 is reserved for them).

---

### AMasterCorridor / UCorridorData (Phase 1: single straight corridor)
- `AMasterCorridor : AMasterRoom` — same 8-step pipeline. Its SizeOverride is the **walkable** area;
  `ResolveRoomGridSize` adds one wall-ring cell per side (grid = walkable + 2), and each WallData's
  PlacementOffset pushes deeper walls further out (Pack F shells: -212.5 so the 312.5 cm shell face
  sits on the walkable edge). Long axis = X when SizeX >= SizeY.
- `UCorridorData : URoomData` adds `EndWallData` (UWallData for the two short ends, empty = WallData),
  `EndDoorData` (UDoorData for doors on the two short ends, empty = DoorData) and `CorridorHeightCm`
  (0 = height passed in).
- `AMasterRoom::GetWallDataForFace(Face)` and `GetDefaultDoorDataForFace(Face)` (virtual) pick the wall and
  door style per face; the corridor returns EndWallData / EndDoorData on its end faces. Door data order:
  FDoorPlacement::DoorDataOverride, then GetDefaultDoorDataForFace. `ResolveRoomGridSize` is virtual.
- `UCurvedEndDoorData : UDoorData` (curved-shell doorway in a flat wall, Pack F end walls): `SideCapModule`
  (FWallModule, stacked like a run cap) + `SideCapLength` (50). PlaceWallMeshStacks puts one cap in each cell
  next to the door, in the SideCapLength cm touching it, offset by DoorPlacementOffset + the module's
  PlacementOffset; authored for the door at local +Y, the other side mirrored (shared `PlaceCapStack` with
  the run caps). A mirrored cap also mirrors its own Y offsets (the module's PlacementOffset.Y and each slot's
  Adjust Offset.Y; BaseOffset/DoorPlacementOffset is not mirrored), so +Y moves both side caps toward the door. A corner cell takes the cap unless WallData has corner geometry; skipped where that cell is a door span, column or run cap. Plain UDoorData is
  unchanged.
- `UMirroredCeilingData : UCeilingData` (no new fields; written for Pack A, kept for any pack whose ceiling halves mirror): PlaceCeilingMeshes turns each tile so
  its local -Y edge faces the centre line across the room's short axis (yaw 0 when the width runs along Y,
  -90 when along X; footprint follows) and mirrors tiles whose centre is on the low half across that axis,
  around the tile centre. Tiles go in pairs (same mesh on the mirrored cells). AllowRotation ignored; MeshRotation applied first. Mirrored ceiling instances use
  `GetOrCreateCeilingISMC(Mesh, bMirrored)` (reversed-culling ISMC, as walls).
- `UWallData::RunCapModule / RunCapFillerModule / RunCapLength`: the first and last cell of each wall run
  get a cap (authored for the local -Y end; the +Y end gets it mirrored in local Y around its own centre,
  Y offsets included, as the Pack F demo does — a 180 turn would flip its depth) plus a filler
  for the rest of the cell. Skipped next to doors / columns. Known limitation (documented for designers, not
  coded): a door in the first or last walkable cell of a run replaces that run cap and opens the shell at the
  end wall, so Pack F side doors use CellOffset 2 .. walkable length - DoorWidth.
- Data: `/Game/BuildingKit/ModularSciFiEnv_A/CorridorDetails`, `/Game/BuildingKit/ModularSciFiEnv_F/CorridorDetails`.
  Test level: `/Game/ClaudeReview/Corridors_Phase1`.
- **Pack A is set aside (2026-12-12).** Its demo corridors are fixed 8 m sections: ceilings that sit on the walls and
  follow the 4 m wall + 1 m column bays, Pereborka bulkheads closing the ends over the corners, and two floor levels
  (pits, raised walkways, stairs). Supporting it would need a separate builder for that pack. Its converted meshes and
  CorridorDetails assets stay for reference; do not build on them unless Pack A is picked up again.
- **FloorManager corridors, Stage 1 (2026-12-13):** corridors lead, rooms snap. Everything sits in whole
  cells on one floor grid and is never nudged. Attached rooms sit against the corridor with the doorways
  back to back (designers' choice, 2026-12-13); an optional ConnectorCells gap is for packs whose walls
  reach past one cell, and the corridor builds the passage across it in its own style
  (FDoorPlacement::ConnectorCells, AMasterRoom::GetConnectorRow / FillCellRunWithTiles, side walls in
  PlaceWallMeshStacks). Pieces outside the floor or on an earlier piece are not built. Test level:
  `/Game/ClaudeReview/Stage1_Test`. Next stages: "Randomize Corridors" (seeded corridor layout written into
  CorridorPlacements) and an optional "Fill Rooms" (rooms fitted to free doorways). **Open: wall overlap at
  0 gap.** Most packs build walls ~25 cm past their cells (B, D: PlacementOffset X -25), so a room against a
  corridor overlaps the corridor's wall by ~50 cm (seen with B, C, D). Tried and **reverted (2026-12-13)**:
  pulling the meeting wall, its corners and door in by their overhang (`MeetingFaces`) — designers rejected it
  because it pushed the corner pieces into the walls they join. Moving the room away was rejected too (half a
  cell off the grid, gap between the doors). Parked: shared walls,
  look switches (column pairs, centred doors, spanning end pieces), corridor-to-corridor openings beyond
  a door with no DoorMesh.
- Pack F WallData pairings copy the demo map: `Wall_B_4m` top = Pitch -90, the other `Wall_B_*` tops = Roll 180;
  `Wall_B_4m` / `Wall_B_1m` are never bases; run cap `Wall_B_End_05m` top = Pitch -90.
  Mirrored wall instances (negative determinant) go to a separate non-Nanite ISMC with reversed culling
  (`GetOrCreateWallISMC(Mesh, bMirrored)`); a plain ISM draws them inside out. `/Game/ClaudeReview/Corridors_F_Compare` = test corridors plus a demo-map
  slice rebuilt from the converted meshes (X 1717..3143, Y -4950..-3650) for side-by-side checks.

## 5. AMasterRoom Generation Sequence

GenerateRoomInterior_Implementation() runs these 8 steps in order.
Subclasses call Super to run the full sequence, then add subclass logic after.
AHallwayRoom skips step 7 (flavor). AStaircaseRoom adds stair mesh in step 6.

1. **BuildGrid()** — allocate FIntPoint cell array sized to resolved RoomGridSize
2. **ClassifyCells()** — edges → WallCell, corners → CornerCell, interior → FloorCell
3. **PlaceFloorMeshes()** — fill FloorCells using URoomData::FloorData weighted random (FRandomStream seeded from GenerationSeed)
4. **PlaceCeilingMeshes()** — mirror floor pass at RoomHeight Z offset
5. **PlaceWallMeshStacks()** — per face, per position: column cell (CellOffset±Width) → place ColumnMesh or leave empty (always suppresses wall module); door start → place DoorMesh spanning DoorWidth cells; else → bin-pack UWallData modules (available run stops at column and door span positions); then place CornerModule (or the legacy CornerMesh) at all four corners
6. **ApplyForcedPlacements()** — reserved for forced wall modules (forced floor meshes are placed in Step 3, before the fill)
7. **PlaceFlavorMeshes()** — fill remaining interior cells from FlavorMeshes pool at FlavorDensity
8. **SpawnDoorTriggers()** — for each door in ActivePlacement.Doors, create replicated UBoxComponent trigger

---

## 6. Room Generation — Uniform vs BSP

Set per room style in URoomData::GenerationType.

**Uniform**: weighted random fill scanning left-to-right, top-to-bottom. For each unclaimed
cell, builds a weighted candidate pool from the full mesh array and tries candidates in
weighted-random order until one fits or the pool is exhausted. For non-square meshes, both
footprint orientations (CellsX×CellsY and CellsY×CellsX) are always tried — AllowRotation
only randomizes which is attempted first. If no pool candidate fits, falls back to a 1×1
entry if one exists, otherwise skips the cell. AHallwayRoom always uses Uniform regardless
of URoomData setting.

**BSP**: recursively subdivides FloorCell bounding rect. Splits on random axis until
nodes fall below MinSubdivisionSize. Fills each leaf with one weighted random mesh.
Used for interior floor variety — not for dungeon layout. Ported from existing
Blueprint dungeon generator project.

Both types place forced floor meshes first and fill around them.

---

## 7. Multiplayer Replication Rules — NEVER VIOLATE THESE

> **Note (2026-12-13):** buildings are authored in the editor and saved in the level (Section 1), so the
> seed replication / client-side regeneration below does not apply to them. What still matters at runtime is
> gameplay on the saved building (door state, triggers). Section to be revised with Kameen.

| Element | Rule |
|---|---|
| ABuildingManager | bReplicates=true, GenerationSeed is UPROPERTY(Replicated) |
| AFloorManager | bReplicates=true, RoomPlacements is UPROPERTY(Replicated) |
| AMasterRoom existence | Server spawns, replicates automatically to clients |
| ISM geometry (walls/floors/ceilings/flavor) | NEVER replicated. Client regenerates locally from seed |
| Door actors / state | bReplicates=true, spawned by BuildingManager under HasAuthority() |
| Door open/close state | UPROPERTY(ReplicatedUsing=OnRep_DoorState) |
| Trigger overlaps | Server RPC from client → Multicast result |

**Do not individually replicate ISM instance transforms under any circumstances.**
Late joiners receive AMasterRoom via actor replication then regenerate geometry locally.

### Door RPC pattern
```cpp
UFUNCTION(Server, Reliable)
void Server_RequestDoorInteraction(int32 DoorIndex);

UFUNCTION(NetMulticast, Reliable)
void Multicast_SetDoorState(int32 DoorIndex, bool bOpen);

UPROPERTY(ReplicatedUsing = OnRep_DoorState)
TArray<bool> DoorStates;
```

### SpawnActor pattern — always use this, never deviate

**Room spawning** — called by `AFloorManager::GenerateLayoutWith`:
```cpp
AMasterRoom* ABuildingManager::RequestRoomSpawn(
    TSubclassOf<AMasterRoom> RoomClass,
    const FTransform& SpawnTransform,
    const FRoomPlacement& Placement,
    int32 FloorRoomHeightCm)
{
    if (!HasAuthority()) return nullptr;

    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.SpawnCollisionHandlingOverride =
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    AMasterRoom* Room = GetWorld()->SpawnActor<AMasterRoom>(
        RoomClass, SpawnTransform, Params);

    if (Room)
    {
        Room->InitializeRoom(Placement, GenerationSeed, FloorRoomHeightCm);
    }
    return Room;
}
```

**Floors** — level actors made in the editor by `ABuildingManager::AddFloor` (FScopedTransaction,
`OverrideLevel = GetLevel()`), attached to the BuildingManager and positioned by `RestackFloors()`
(relative Z = sum of the RoomHeightCm of the floors below). Nothing spawns floors at runtime.

---

## 8. Mesh and Pivot Conventions — HARD REQUIREMENTS

| Mesh type | Pivot position |
|---|---|
| Floor | Bottom-Center |
| Ceiling | Bottom-Center (placed at RoomHeight Z offset) |
| All wall pieces (Base/Middle1/Middle2/Top) | BottomBackCenter |
| Corner piece | Bottom-Center (100×100cm footprint, rotated per corner) |
| Door mesh | BottomCenter of frame opening |
| Stair mesh | Bottom of lowest step, front-center |
| Flavor mesh | Bottom-Center |

**Permitted sizes — 100cm grid discipline:**
- Floor/Ceiling: 100x100, 200x100, 100x200, 200x200, 400x200, 200x400, 400x400
- Wall Y-axis: 100cm, 200cm, 400cm
- Hallway width: 100cm (1 cell) or 200cm (2 cells) only
- Mixed sizes (e.g. 300cm) are NOT supported in v1

All mesh pivot points are set in Blender before import. This is a designer responsibility.
BottomBackCenter on wall pieces enables 90° rotation for all cardinal directions
without any offset calculation in code.

---

## 9. WITH_EDITOR Conventions

All debug visualization is editor-only — nothing in these blocks ships in a packaged build.

### WITH_EDITOR vs WITH_EDITORONLY_DATA — pick the right macro

UHT rejects a reflected `UPROPERTY` wrapped in `#if WITH_EDITOR` with the error
*"Properties should not be wrapped by WITH_EDITOR, use WITH_EDITORONLY_DATA instead."*
The two macros are not interchangeable:

- **`WITH_EDITORONLY_DATA`** — guards editor-only *data*: any `UPROPERTY`, and an entire
  `UCLASS`/`USTRUCT`/`UENUM` whose reflected members should not exist in a packaged build.
  Use this around editor-only fields and around editor-only reflected types.
- **`WITH_EDITOR`** — guards editor-only *code*: function bodies, `UFUNCTION(CallInEditor)`
  logic, and other non-data logic that only runs in the editor.

Rules of thumb:
- A reflected member (`UPROPERTY`) → always `WITH_EDITORONLY_DATA`, never `WITH_EDITOR`.
- An editor-only class that owns reflected properties (e.g. `UBGVisualizer`) → wrap the
  whole class in `WITH_EDITORONLY_DATA`. Its `UFUNCTION`s come along inside that block.
- Match the `.cpp` guard to the header guard exactly. If the class definition compiles in
  under `WITH_EDITORONLY_DATA` but its implementation is under `WITH_EDITOR`, a config where
  the two macros diverge yields unresolved externals. `UBGVisualizer`/`.cpp` both use
  `WITH_EDITORONLY_DATA`.
- Any `.cpp` code that reads an editor-only property must itself be guarded
  (`WITH_EDITORONLY_DATA` or `WITH_EDITOR`) or the packaged build won't compile.

Examples in this project: `AFloorManager::Visualizer` and `AMasterRoom::Visualizer`
(`WITH_EDITORONLY_DATA`), `AMasterRoom::PreviewRoomHeightCm` (`WITH_EDITORONLY_DATA`, shown as "Room Height (cm)"),
the entire `UBGVisualizer` component (`WITH_EDITORONLY_DATA`), and the CallInEditor button
functions below (`WITH_EDITOR` is acceptable for those since they are code, not data).

AFloorManager CallInEditor buttons:
- PreviewLayout — runs validation, draws floor grid and room footprints; no actors spawned
- GenerateLayout — standalone editor test: spawns rooms directly with seed 0 (no BuildingManager required)
- ClearLayout — non-editor (BlueprintCallable+CallInEditor): destroys all SpawnedRooms
- ClearPreview — flushes all persistent debug lines and text components

ABuildingManager CallInEditor buttons:
- AddFloor / RemoveTopFloor — add a floor on top / remove the top floor and what it generated
- GenerateBuilding — RestackFloors + DrawPreview on every visible floor (no geometry)
- SpawnBuilding — RestackFloors + GenerateLayoutWith(this) on every floor (full geometry)
- ClearBuilding — ClearLayout + ClearPreview on every floor (the floors stay)

AFloorManager PreviewLayout draws: floor grid; corridor footprints (cyan) and room footprints (green,
attached rooms where they will go, labelled "> Cn.Dm"); red "NOT BUILT" = Blocked by ResolveLayout (drawn
where it would go); magenta = built, but a door on a hand-placed room has nothing to meet (orphan /
misaligned / exterior off the perimeter — warnings, not blockers); corridor doorways (yellow); the
passage cells in front of attached doorways (orange); the ConnectorCells gap around corridors (dim
yellow, only when > 0) and the free cells (dim green), merged into runs along X.

Debug draw uses DrawDebugBox and DrawDebugString.
TextRenderer coordinate display from the previous grid visualizer project
can be ported directly for cell coordinate labels.

### PreviewLayout validation checks
- Room overlap: two FRoomPlacement footprints intersect
- Out-of-bounds: footprint extends beyond FloorGridSize
- Misaligned shared doors: adjacent rooms have doors on shared face at different CellOffset
- Orphan door: door declared with no adjacent room or hallway
- Exterior door on interior face: bIsExteriorDoor=true but face is not on building perimeter
- Staircase without matching landing on ConnectsToFloor

---

## 10. UPROPERTY / UFUNCTION Macro Conventions

```cpp
// Standard property exposure
UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Room|Layout")
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Room|Meshes")
UPROPERTY(Replicated)
UPROPERTY(ReplicatedUsing = OnRep_FunctionName)

// Function exposure
UFUNCTION(BlueprintCallable, Category = "Room|Generation")
UFUNCTION(BlueprintNativeEvent, Category = "Room|Generation")   // C++ default + BP override
UFUNCTION(BlueprintImplementableEvent, Category = "Room|Events") // BP override only
UFUNCTION(CallInEditor, Category = "Debug")                     // editor button
UFUNCTION(Server, Reliable)
UFUNCTION(NetMulticast, Reliable)
```

Category strings follow "ClassName|Subcategory" format consistently.

---

## 11. Build.cs Dependencies

```csharp
PublicDependencyModuleNames.AddRange(new string[]
{
    "Core",
    "CoreUObject",
    "Engine",
    "InputCore",
    "NetCore",
});

// Add these only if GeometryScript is needed for exterior mesh generation
// "GeometryCore", "GeometryScriptingCore", "ProceduralMeshComponent"

if (Target.bBuildEditor)
{
    PrivateDependencyModuleNames.AddRange(new string[]
    {
        "UnrealEd",
    });
}
```

---

## 12. Open Questions (resolve before implementing affected systems)

- **Runtime or editor?** **DECIDED (Kameen, 2026-12-13): editor-only.** BuildingManager generates floors,
  corridors and rooms in the editor; designers fix things up by hand (e.g. the ~50 cm wall overlap where a
  room meets a corridor) and save the building in the level. No runtime generation. Generated actors are
  ordinary level actors; pressing Spawn / Clear again replaces them, so hand edits come after the last spawn.

- **RoomHeight**: ~~fixed per building (BuildingManager), per floor (FloorManager),
  or per room style (URoomData/MasterRoom)?~~
  **DECIDED: Per floor.** AFloorManager::RoomHeightCm is authoritative. All AMasterRoom
  instances on a floor receive it via InitializeRoom(). Staircase geometry bridges the
  delta between adjacent floor RoomHeightCm values.

- **Exterior door**: ~~does BuildingManager place an exterior-facing door mesh in addition
  to the interior door, or does the interior door serve both directions?~~
  **DECIDED: Interior door serves both.** One room per building is designated as the
  entrance (FRoomPlacement::bIsEntranceRoom = true, floor 0 only). ABuildingManager reads
  that room's exterior door position and cuts an opening in the exterior skin ISMC there.
  No separate exterior door mesh is placed.

- **Wall module required fields**: BaseMesh and TopMesh are required on every FWallModule (TopMesh is not required when bUseBaseMeshOnly is set).
  Generation skips any module missing either. MiddleMesh1 and MiddleMesh2 are optional —
  MiddleMesh1 alone adds one middle layer; both add two. This gives designers direct control
  over room height without code changes. **CONFIRMED during Step 4 testing.**

- **Wall ISMC architecture**: Fixed per-layer ISMCs (WallBaseISMC etc.) were replaced with
  a dynamic `WallISMCPool: TArray<UISMC*>` — one ISMC per unique static mesh. This was
  necessary because different wall modules have different static meshes per layer.
  **DECIDED during Step 4.**

- **World Partition streaming**: ~~one cell per building or proximity-based?~~
  **DECIDED: One ABuildingManager = one streaming cell.** The entire building (all floors,
  all rooms) loads and unloads as a single unit. Players outside that cell's load radius
  have no awareness of the building.

- **Ceiling Z source**: ~~UCeilingData had a per-asset RoomHeightCm field.~~
  **DECIDED: Removed.** Ceiling Z comes from `AMasterRoom::RoomHeightCm`, which is set by
  `InitializeRoom()` from `AFloorManager::RoomHeightCm`. For editor preview, `AMasterRoom`
  exposes `PreviewRoomHeightCm` (`WITH_EDITORONLY_DATA`, in the "Room" Details (label "Room Height (cm)")
  category). Designers set this to match the visual top of their wall stack.

- **Existing UDataAsset files**: ~~confirm whether existing project data assets match the
  schema in Section 3.~~
  **MOOT: Data asset classes were created from scratch in Step 1.** No legacy assets to
  reconcile.

- **Door width encoding**: Width lives on UDoorData (EDoorWidth enum, TwoCell/ThreeCell/FourCell),
  not on FDoorPlacement. FDoorPlacement.CellOffset is the start of the span.
  Multiple doors on one room are handled entirely by the FDoorPlacement array — no
  separate bMultipleDoors flag is needed. **DECIDED during door implementation.**

- **Column mesh behavior**: Controlled by `UDoorData::bUseColumns` (default false).
  When false, flanking cells (CellOffset-1 and CellOffset+DoorWidth) are not reserved —
  the bin-pack run treats them as normal wall cells. When true, flanking cells are reserved:
  ColumnMesh is placed if set, cell is left empty if null.
  Default is false so a door-only setup (no ColumnMesh) fills flanking gaps with wall modules
  automatically. **UPDATED: bUseColumns added after original always-reserve behavior caused
  empty gaps when ColumnMesh was null.**

- **Column per-side yaw**: Left and right column meshes may need independent yaw overrides
  to align with corner pieces on asymmetric wall styles. Deferred — add LeftColumnYaw /
  RightColumnYaw fields to UDoorData when new wall style assets expose the misalignment.
  See DEVDOC.md Section 9.2. **DEFERRED — not blocking any current step.**

- **OwningBuildingManager on AFloorManager**: ~~Should AFloorManager hold a back-reference
  to ABuildingManager so GenerateLayout can call RequestRoomSpawn?~~
  **REMOVED.** The `OwningBuildingManager` UPROPERTY was deleted entirely. AFloorManager now
  has two generation paths: `GenerateLayoutWith(ABuildingManager*)` (non-editor, called by
  BuildingManager directly) and `GenerateLayout()` (CallInEditor standalone, spawns with
  seed 0 directly — no BuildingManager needed). This eliminates the designer requirement to
  set a level-actor reference and removes any potential circular initialization order issues.

- **FloorManager placement strategy (2026-12-13, Kameen):** **floors live in the level**, owned by
  their BuildingManager (`Floors`, AddFloor / RemoveTopFloor, per-floor hide, building footprint), and
  each FloorManager holds its corridors and rooms. UBuildingData is parked. This replaces the decision
  below. ~~Should FloorManagers be placed in the level by
  the designer and referenced by ABuildingManager::FloorManagers array?~~
  **(Superseded) REPLACED with DataAsset-driven spawning.** `ABuildingManager::FloorManagers`
  (level-actor references) was removed. `ABuildingManager::BuildingDataAsset` (a
  `UBuildingData*`) is now the sole designer-set property. `SpawnFloorManagersFromAsset()`
  spawns one AFloorManager per `FFloorDefinition` entry at runtime, positioning each floor
  at the cumulative Z of all floors below it. `FFloorDefinition` mirrors `FRoomPlacement`
  in structure: designers configure everything (FloorClass, RoomHeightCm, RoomPlacements)
  inside the DataAsset. No level-placed FloorManager actors are needed.

---

## 13. Implementation Status

Track progress here. Update this section as steps complete.

- [x] **Step 1** — UDataAsset schema: URoomData, UFloorData, UCeilingData, UWallData, UDoorData
- [x] **Step 2** — AMasterRoom grid + cell classification (no mesh placement, debug draw only)
- [x] **Step 3/3b** — Uniform floor + ceiling fill: exhaustive pool-based weighted random, multi-mesh support, both footprint orientations always tried for non-square meshes (AllowRotation only controls start order), 1×1 fallback recommended; EFloorFillMode (Random/Uniform) on UFloorData/UCeilingData; UCeilingData::RoomHeightCm removed (ceiling Z from AMasterRoom::RoomHeightCm); PreviewRoomHeightCm added for editor preview
- [x] **Step 4** — Wall mesh stack placement + corner pieces + door mesh placement: bin-packed wall modules (BottomBackCenter pivot), CornerMesh on UWallData (BottomCenter, 0°/90°/180°/270° per corner, shares WallISMCPool); EDoorWidth (TwoCell/FourCell) on UDoorData; DoorMesh placed spanning width via MakeWallTransform; ColumnMesh at flanking cells (always suppresses wall module, mesh placed only when set); DoorPlacementOffset + ColumnPlacementOffset; GetEffectiveDoorData + GetDoorWidthCells + FindColumnForPos helpers
- [x] **Step 5** — FRoomPlacement + FDoorPlacement structs + AFloorManager Details panel: AFloorManager class with RoomPlacements, RoomHeightCm, FloorGridSize, FloorIndex; SpawnedRooms runtime array; ClearLayout non-editor (BlueprintCallable+CallInEditor); WITH_EDITOR stubs for PreviewLayout/GenerateLayout/ClearPreview
- [x] **Step 6** — WITH_EDITOR PreviewLayout debug visualization: draws full floor grid (outer boundary, interior lines, coordinate labels every 5 cells); draws each room footprint green/red; runs 5 validation checks (out of bounds, room overlap, orphan door, exterior door on non-perimeter face, misaligned shared doors); staircase landing check deferred to Step 10; persistent debug lines (Duration=-1), ClearPreview button flushes via FlushPersistentDebugLines + FlushDebugStrings
- [x] **Step 7** — ABuildingManager authority + DataAsset-driven generation: RequestRoomSpawn (HasAuthority, AlwaysSpawn, FloorRoomHeightCm param); GenerationSeed (Replicated), GetLifetimeReplicatedProps; UBuildingData + FFloorDefinition (FloorClass, RoomHeightCm, FloorGridSize, RoomPlacements); SpawnFloorManagersFromAsset (cumulative Z, falls back to base AFloorManager class if FloorClass null); three editor buttons: GenerateBuilding (grids only via PreviewLayout), SpawnBuilding (geometry via GenerateLayoutWith), ClearBuilding; AFloorManager::GenerateLayoutWith (non-editor, called by BuildingManager); standalone GenerateLayout (CallInEditor, seed 0, no BuildingManager); OwningBuildingManager removed
- [ ] **Step 8** — Multiplayer replication: seed replication, client-side regen, door RPC *(scope to revisit: buildings are editor-authored and saved, so seed regen does not apply — see Section 1)*
- [ ] **Step 9** — BSP fill pass (port from existing Blueprint dungeon generator)
- [ ] **Step 10** — AHallwayRoom, AStaircaseRoom subclasses
- [ ] **Step 11** — Exterior wall separation (suppress interior ISM on perimeter faces)
- [ ] **Step 12** — ForcedPlacements, FlavorMeshes, weighted random fill
- [ ] **Step 13** — AElevatorRoom

---

## 14. How to Prompt Claude Code Effectively

This section is for you — the developer — not for Claude Code itself.

### The most important rule
**One task at a time, explicit scope.** The more specific the prompt, the better the
output. Vague prompts produce code that compiles but doesn't fit the architecture.

### Prompt templates that work well

**For a new file:**
```
Create the header file for AMasterRoom at Source/[Project]/Public/MasterRoom.h.
Include only the class declaration, UPROPERTY fields from Section 3 of CLAUDE.md,
and the function signatures from Section 5. No implementations yet.
Use the UPROPERTY macros from Section 10. Do not add anything not listed.
```

**For an implementation:**
```
Implement AMasterRoom::BuildGrid() in MasterRoom.cpp.
This is step 1 of the generation sequence in CLAUDE.md Section 5.
It allocates the cell array sized to RoomGridSize. No mesh placement.
The cell type enum is ECellType with values Floor, Wall, Corner.
Match the style of the existing [filename] file already in the project.
```

**For understanding existing code:**
```
Explain what BenPyton's ProceduralDungeon plugin does in RoomData.h,
specifically how it declares door positions and room bounds.
I want to understand it conceptually — do not suggest changes to my project yet.
```

**For debugging:**
```
This function is producing incorrect wall cell classification at room corners.
Here is the current code: [paste]
Here is what it should do: [describe from CLAUDE.md Section 5 step 2]
Here is the symptom: [describe]
Diagnose only — do not rewrite the function unless I ask.
```

### Scope control phrases
- "header only" — write only the .h file
- "stub only" — write the function signature and an empty body or TODO
- "implement only X" — write one specific function, nothing else
- "diagnose only" — explain the problem, do not fix it yet
- "do not modify [filename]" — explicitly protect files you don't want touched
- "match the style of [filename]" — enforce consistency with existing code

### When to reference CLAUDE.md explicitly
For any task involving architecture, replication, mesh conventions, or struct
definitions, include: "Follow the conventions in CLAUDE.md Section [N]."
Claude Code reads CLAUDE.md at session start but a direct reference during a
complex task keeps the relevant section front of mind.

### Updating CLAUDE.md
After any significant decision, architectural change, or completed implementation step:
- Mark the step done in Section 13
- Update the relevant section if the implementation differed from the plan
- Add any new conventions that emerged during implementation
- Record resolved open questions in Section 12 with the decision made

Keeping CLAUDE.md current is what makes the next session productive.
A stale CLAUDE.md is worse than no CLAUDE.md.
