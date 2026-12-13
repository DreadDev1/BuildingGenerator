# Building Generator — Designer Guide

This document is the designer's instruction manual for the Building Generator system.
It is updated at the end of each implementation step to reflect what is currently
available to test and configure in the Unreal Editor.

For the full technical architecture, see DEVDOC.md.
For the implementation roadmap, see CLAUDE.md (Section 13).

---

## Table of Contents

1. [System Overview](#1-system-overview)
2. [Current Status — What Is Available to Test](#2-current-status--what-is-available-to-test)
3. [Step 3 — Testing the Room Grid and Floor Fill](#3-step-3--testing-the-room-grid-and-floor-fill)
   - [Test A: Grid Visualization Only (No Data Assets Required)](#test-a-grid-visualization-only-no-data-assets-required)
   - [Test B: Floor Mesh Instances](#test-b-floor-mesh-instances)
4. [Step 3b — Testing Ceiling Mesh Fill](#4-step-3b--testing-ceiling-mesh-fill)
5. [Step 4 — Testing Wall Mesh Stacks](#5-step-4--testing-wall-mesh-stacks)
6. [Step 5 — Setting Up AFloorManager](#6-step-5--setting-up-afloormanager)
7. [Step 6 — Using PreviewLayout](#7-step-6--using-previewlayout)
8. [Step 7 — Generating a Full Building via ABuildingManager](#8-step-7--generating-a-full-building-via-abuildingmanager)
9. [Tips and Experiments](#9-tips-and-experiments)
10. [Debug Components Reference](#10-debug-components-reference)

---

## 1. System Overview

The Building Generator places fully interior-accessible buildings at any world location.
Each building is composed of floors, and each floor is composed of rooms. All geometry
is generated procedurally from a seed value, meaning the same seed always produces
the same building.

**Key actors you will work with:**

| Actor | Purpose |
|---|---|
| `AMasterRoom` | A single room. Owns all floor, ceiling, wall, and decoration geometry. |
| `AFloorManager` | One per floor. Spawned automatically from the `UBuildingData` asset — you do **not** place these in the level. Configure them by adding entries to the `Floors` array inside `UBuildingData`. |
| `ABuildingManager` | The root actor placed in the world. Assign a `UBuildingData` asset and press **GenerateBuilding** or **SpawnBuilding**. |

**Key data assets you will configure:**

| Asset | Purpose |
|---|---|
| `URoomData` | Defines a room style — references all sub-assets below. |
| `UFloorData` | The set of floor meshes for a room style, with sizes and weights. |
| `UCeilingData` | The set of ceiling meshes. Same format as FloorData. Ceiling height is controlled by **Room Height (cm)** on the `AMasterRoom` actor in the editor; at runtime it is driven by `AFloorManager::RoomHeightCm`. |
| `UWallData` | A pool of wall modules, each with its own mesh stack and footprint. |
| `UDoorData` | Door mesh, interaction type, and sounds. *(Used in a later step)* |

---

## 2. Current Status — What Is Available to Test

| Step | Feature | Status |
|---|---|---|
| Step 1 | Data asset classes (URoomData, UFloorData, UWallData, UDoorData, UCeilingData) | Available — assets can be created |
| Step 2 | Room grid allocation and cell classification | Available — debug visualization works |
| Step 3 | Weighted random floor mesh fill | Available — Random or Uniform fill mode; multi-mesh pool; AllowRotation |
| Step 3b | Weighted random ceiling mesh fill | Available — same modes as floor; configure via UCeilingData |
| Step 4 | Wall mesh stacks + corner pieces + door mesh placement | Available — WallData with BaseMesh/TopMesh required (TopMesh not needed when bUseBaseMeshOnly is set); CornerMesh optional; bUseColumns controls flanking cell reservation |
| Step 5 | AFloorManager Details panel and room layout | Available — place AFloorManager, fill RoomPlacements, use ClearLayout |
| Step 6 | PreviewLayout debug visualization in AFloorManager | Available — draws floor grid, room footprints; 5 validation checks |
| Step 7 | ABuildingManager DataAsset-driven spawning | Available — create `UBuildingData`, assign to `ABuildingManager`; three buttons: GenerateBuilding (grid preview), SpawnBuilding (full geometry), ClearBuilding |

---

## 3. Step 3 — Testing the Room Grid and Floor Fill

`AMasterRoom` has a built-in editor preview that lets you generate and inspect a single
room without running Play In Editor. Two levels of testing are available depending on
whether you have mesh assets ready.

---

### Test A: Grid Visualization Only (No Data Assets Required)

Use this to verify cell classification (Floor, Wall, Corner) and the debug overlay.
No mesh assets are needed.

**Setup:**

1. Place an `AMasterRoom` actor anywhere in the level.
2. Select it and open the **Details** panel.
3. Under **Room**, open **Room Settings**:
   - Set `SizeOverride` to `(6, 6)` (or any non-zero value).
   - Leave `RoomDataAsset` empty.
4. Find the **Visualizer** component in the Details panel (listed under Components).
5. Enable the following:
   - `bShowGrid` — draws green lines at every cell boundary.
   - `bShowCellStates` — draws a colored box inside each cell.
6. Click the **Rebuild Room** button (found under **Room** in Details).

**What you will see:**

| Color | Cell type | Where it appears |
|---|---|---|
| Green lines | Grid boundary | Edges of every cell |
| Blue box | Floor cell | Interior cells — these receive floor and ceiling meshes |
| Black box | Wall cell | Edge cells (non-corner) — these will receive wall mesh stacks in Step 4 |
| Purple/Magenta box | Corner cell | The four corners — corner pieces, no doors allowed here |

A 6×6 room produces a 4×4 interior of Floor cells, a ring of Wall cells, and 4 Corner cells.

**Cell type terminology — important:**
- **Floor cell (blue)** — interior playable space. Not "occupied" in the sense of being
  blocked. These are the cells that receive floor tile meshes and will have ceiling meshes
  above them. Players walk through these cells.
- **Wall cell (black)** — NOT empty. These are reserved perimeter cells that will receive
  wall geometry in Step 4. They appear dark now because wall meshes have not been placed
  yet. Do not confuse "no mesh placed here yet" with "empty cell."
- **Corner cell (purple/magenta)** — the four corners of the room boundary. These receive
  a dedicated corner mesh piece. Doors cannot be placed on corner cells.

> **Expected log — null RoomDataAsset:** If `RoomDataAsset` is left empty, the Output Log
> will show a Critical warning and skip floor mesh placement. The grid visualization still
> draws correctly. This is intentional for Test A.

> **Coordinate labels:** `bShowCoordinates` on `AMasterRoom` requires the text component
> delegate to be bound. On `AFloorManager` this works immediately. On a standalone
> `AMasterRoom`, coordinate labels are displayed when the delegate is wired — this is done
> automatically when rooms are spawned via `AFloorManager::GenerateLayout`.

**To reset:** Click the **Clear Room** button. This removes all debug lines and clears
any placed mesh instances.

---

### Test B: Floor Mesh Instances — Multi-Mesh Weighted Fill

Use this to configure and verify weighted random floor fill with multiple mesh types,
sizes, and optional rotation. This requires static mesh assets and three data assets.

---

#### Pivot Requirement

All floor mesh pivots must be at **Bottom-Center** — set in your DCC tool before import.
A pivot at the wrong position causes the mesh to appear offset from its cell boundary.

---

#### Step 1 — Prepare Your Static Meshes

You need at least two meshes for a meaningful weighted test:

| Mesh | Suggested size | Purpose |
|---|---|---|
| Small tile | 100 × 100 cm | 1×1 entries — required as the fallback mesh |
| Large tile | 100 × 200 cm | 1×2 entry — tests rotation and weighted selection |

> For a quick test using engine content, `Engine/BasicShapes/Plane` works as a 1×1 tile.
> A scaled version (or any flat rectangle) works for the 1×2. Pivot placement may be
> approximate for engine primitives — use real imported assets for final validation.

---

#### Step 2 — Create a UFloorData Asset

1. In the Content Browser → right-click → **Miscellaneous** → **Data Asset** → **FloorData**.
2. Name it `DA_FloorData_Test`.
3. Open the asset. Under **FloorData | Settings**, set `FillMode`:

| FillMode | Behavior |
|---|---|
| `Random` (default) | Every cell independently draws from the mesh pool. Each room looks different and seed variation is maximized. |
| `Uniform` | One mesh is chosen from the pool at generation time (respecting weights). The entire room uses that single tile. Different seeds → different uniform mesh. |

4. Add entries to **FloorMeshes** using the **+** button.

**Recommended starting setup (two entries):**

**Entry 0 — 1×1 tile (required fallback):**

| Field | Value | Notes |
|---|---|---|
| `Mesh` | Your 100×100 cm mesh | |
| `CellsX` | `1` | |
| `CellsY` | `1` | |
| `AllowRotation` | unchecked | No effect on a 1×1 mesh |
| `Weight` | `1.0` | |

**Entry 1 — 1×2 tile:**

| Field | Value | Notes |
|---|---|---|
| `Mesh` | Your 100×200 cm mesh | |
| `CellsX` | `1` | 100 cm on the X axis |
| `CellsY` | `2` | 200 cm on the Y axis |
| `AllowRotation` | checked | Randomizes which orientation (1×2 or 2×1) is tried first. Both are always attempted. |
| `Weight` | `2.0` | Appears roughly twice as often as the 1×1 entry |

> **About `AllowRotation`:** For non-square meshes, the generator **always** tries both
> orientations (1×2 and 2×1) to ensure full coverage. `AllowRotation` controls which is
> tried first — checked means the starting orientation is randomized per-cell (more visual
> variety), unchecked means the natural `CellsX×CellsY` orientation is always tried first.
> In most cases you want this checked on non-square tiles.

> **Why the 1×1 entry is recommended:** The exhaustive pool algorithm tries every candidate
> in every orientation before giving up on a cell, so a room filled with only 1×2 tiles
> will typically cover fully. However, a 1×1 entry guarantees coverage for any edge case
> where no larger tile fits (e.g., isolated single-cell gaps at non-standard room sizes).
> Without a 1×1 entry, those rare cells are left empty and the Output Log notes the count.

4. Save the asset.

---

#### Step 3 — Create or Update the URoomData Asset

1. Open `DA_RoomData_Test` (or create a new **RoomData** asset).
2. Set **FloorData** to `DA_FloorData_Test`.
3. Confirm `MinRoomSize` / `MaxRoomSize` are set (e.g. `(4,4)` / `(8,8)`).
4. Save the asset.

---

#### Step 4 — Configure and Preview the Room

1. Select your `AMasterRoom` actor in the level.
2. Under **MasterRoom | Debug**:
   - Set **Room Settings → SizeOverride** to `(6, 6)` (or any size).
   - Set **Room Settings → RoomDataAsset** to `DA_RoomData_Test`.
3. Click **Rebuild Room** (found under **Room** in Details).

---

**What to verify:**

- The Components panel shows **multiple entries under `FloorISMCPool`** — one per unique
  static mesh. With the two-entry setup above you should see two ISMC entries.
- Mesh instances cover every interior Floor cell with no gaps and no overlapping geometry.
- 1×2 tiles appear in both horizontal and vertical orientations across different seeds
  (change **Seed** and click **Rebuild Room** again to see variation).
- 1×2 tiles never visually bleed into adjacent cells.
- No mesh appears on Wall or Corner cells.

**Reading the Output Log:**

```
[MasterRoom_0] [MESH] Floor instances placed: N
[MasterRoom_0] [MESH] Fallback 1x1 cells: N
[MasterRoom_0] [MESH] Skipped cells (no 1x1 fallback): N   ← only if 1x1 entry is missing
```

- `Floor instances placed` counts every successful placement (any mesh size).
- `Fallback 1x1 cells` counts cells where no multi-cell mesh fit; the 1×1 entry was used.
- `Skipped cells` only appears when no 1×1 entry exists and a cell could not be covered.
  Add a 1×1 entry to eliminate these gaps.
- For most room sizes and a mixed 1×1/1×2 pool, `Fallback 1x1 cells` is zero — the
  exhaustive algorithm covers all cells with the larger tiles first.

---

**Tuning weights:**

Higher `Weight` = more frequent selection. Example ratios:

| Entry | Weight | Approximate share |
|---|---|---|
| 1×1 tile | 1.0 | ~33% of selections |
| 1×2 tile | 2.0 | ~67% of selections |

Weights do not need to sum to any specific value — they are relative. Setting all weights
to the same value gives equal probability.

---

## 4. Step 3b — Testing Ceiling Mesh Fill

Ceiling generation mirrors the floor fill exactly — same algorithm, same rotation logic,
same fallback behavior. The only differences are:
- Meshes come from a `UCeilingData` asset (referenced in `URoomData`).
- Meshes are placed at `AMasterRoom::RoomHeightCm` above the floor (set via **Room Height (cm)** in the editor).

---

### Pivot Requirement

All ceiling mesh pivots must be at **Bottom-Center**, the same as floor meshes. When placed
at `RoomHeightCm`, a BottomCenter-pivoted mesh sits with its bottom face at the ceiling
height — which is the visible underside of the ceiling as seen from the room.

---

### Step 1 — Create a UCeilingData Asset

1. In the Content Browser → right-click → **Miscellaneous** → **Data Asset** → **CeilingData**.
2. Name it `DA_CeilingData_Test`.
3. Open the asset. Under **CeilingData | Settings**, set `FillMode` — same options as FloorData:

| FillMode | Behavior |
|---|---|
| `Random` (default) | Every cell draws independently from the ceiling mesh pool. |
| `Uniform` | One mesh chosen from the pool tiles the entire ceiling. Weights still apply to the selection. |

4. Add entries to **CeilingMeshes** using the **+** button — same format as FloorData:

**Entry 0 — 1×1 tile (required fallback):**

| Field | Value |
|---|---|
| `Mesh` | Your 100×100 cm ceiling mesh |
| `CellsX` | `1` |
| `CellsY` | `1` |
| `AllowRotation` | unchecked |
| `Weight` | `1.0` |

**Entry 1 — optional larger tile:**

| Field | Value | Notes |
|---|---|---|
| `Mesh` | Your 100×200 cm ceiling mesh | |
| `CellsX` | `1` | |
| `CellsY` | `2` | |
| `AllowRotation` | checked | Randomizes which orientation is tried first; both are always attempted |
| `Weight` | `2.0` | |

> **Using floor panels as ceiling panels:** every mesh entry (FloorData and CeilingData) has a
> `MeshRotation`. Set Roll = 180 to flip a floor panel upside down for a ceiling; it keeps its
> footprint, so CellsX / CellsY stay the same. A flipped panel's underside sits at the ceiling height.

> **Why the 1×1 entry is recommended:** Same guidance as FloorData — the exhaustive pool
> algorithm tries all candidates in all orientations before giving up, so a room filled with
> only 1×2 ceiling tiles will typically cover fully. Add a 1×1 entry to guarantee coverage
> for edge cases. Without it, any genuinely unfillable cell is skipped and logged.

4. Save the asset.

---

### Step 2 — Add CeilingData to URoomData

1. Open `DA_RoomData_Test`.
2. Set the `CeilingData` field to `DA_CeilingData_Test`.
3. Save the asset.

---

### Step 3 — Preview

1. Select your `AMasterRoom` actor.
2. Verify **Room Settings → RoomDataAsset** is set to `DA_RoomData_Test` (under **Room**).
3. Set **Room Height (cm)** on the `AMasterRoom` actor to `300`, or whatever matches the
   visual top of your wall stack (Base + Middle + Top mesh heights combined). This field is
   also under **MasterRoom | Debug**.
4. Click **Rebuild Room** (under **Room**).

**What to verify:**

- The Components panel shows one or more entries under `CeilingISMCPool` — one per unique
  ceiling static mesh (same pool pattern as floors and walls).
- Ceiling meshes appear at the correct height (matching **Room Height (cm)** on the actor).
  If they appear at floor level, check that **Room Height (cm)** is non-zero on the actor.
- Coverage: every interior Floor cell has a ceiling mesh directly above it. No gaps
  (unless a cell's fallback was skipped due to a missing 1×1 entry).
- Rotation: with `AllowRotation = true`, 1×2 tiles appear in both orientations.
  Overlapping geometry indicates a missing 1×1 fallback entry — add one to fix it.

**Output Log:**

```
[MasterRoom_0] [MESH] Ceiling instances placed: N
[MasterRoom_0] [MESH] Fallback 1x1 cells: N
[MasterRoom_0] [MESH] Skipped cells (no 1x1 fallback): N   ← only if 1x1 entry is missing
```

- `Ceiling instances placed` counts every successful placement (any mesh size).
- `Fallback 1x1 cells` counts cells where only the 1×1 entry fit after the pool was exhausted.
- `Skipped cells` only appears when no 1×1 entry exists and a cell could not be covered.

With a mixed 1×2/2×2 pool and `AllowRotation = true`, `Fallback 1x1 cells` is typically zero.
Change **Seed** to verify different configurations.

---

## 5. Step 4 — Testing Wall Mesh Stacks

`AMasterRoom` places a wall module stack on every Wall cell. Each module consists of
up to four pieces — **Base → Middle1 → Middle2 → Top** — stacked vertically. BaseMesh
and TopMesh are required; the two Middle pieces are optional and control room height.
For a single-piece module (a full-height pillar such as Pack C `Wall_E`), tick
`bUseBaseMeshOnly`: only BaseMesh is placed and TopMesh/Middle pieces are ignored.

The generator bin-packs modules from your `UWallData` asset along each wall face,
selecting by weight and fitting by `CellsWide`. One `UInstancedStaticMeshComponent`
is created per unique static mesh encountered, stored in the `WallISMCPool` array
visible in the Components panel.

---

### What you need

| Asset | Required | Notes |
|---|---|---|
| `DA_RoomData_Test` | Yes | Created in Step 3 |
| `DA_WallData_Test` | Yes | Create now — see below |
| Wall static meshes | Yes | At minimum: one mesh for Base and one for Top |

---

### Step 1 — Choose or Import Wall Meshes

Any mesh that represents a wall section works. For a quick pivot-validation test,
use a thin box mesh (e.g. 100 × 10 × 100 cm).

> **Pivot convention (critical):** All wall mesh pieces must have a **BottomBackCenter**
> pivot — at the bottom of the mesh, centered left-to-right, flush with the exterior
> (back) face. This is what allows a single yaw rotation to orient the mesh for all four
> wall faces with no position offset correction.
>
> If you see walls floating away from the room edge or pointing inward, the pivot is wrong.
> Fix it in your DCC tool before re-importing.

---

### Step 2 — Create a UWallData Asset

1. Right-click in the Content Browser → **Miscellaneous** → **Data Asset**.
2. Select **WallData**. Name it `DA_WallData_Test`.
3. Open the asset. Under **WallModules**, click **+** to add one entry. Configure it:

**Per-module fields (inside WallModules entry):**

| Field | Value | Notes |
|---|---|---|
| `CellsWide` | `1` | This module covers 1 cell (100 cm) along the wall face |
| `bUseBaseMeshOnly` | `false` | Tick for a single-piece module (full-height pillar). Only BaseMesh is placed; Middle/Top fields are greyed out |
| `BaseMesh` | Your base wall mesh | Required — generation skips modules without this |
| `MiddleMesh1` | Your middle wall mesh | Optional — leave empty for a Base + Top only stack |
| `MiddleMesh2` | Leave empty | Optional — add for a taller wall; requires MiddleMesh1 |
| `TopMesh` | Your top wall mesh | Required unless `bUseBaseMeshOnly` is ticked — generation skips modules without this |
| `PlacementOffset` | `(0, 0, 0)` initially | See depth correction note below |
| `BaseMeshStackHeight` | `0` initially | See gap correction note below |
| `MiddleMesh1StackHeight` | `0` | Same — only set if Middle1 shows a gap above it |
| `MiddleMesh2StackHeight` | `0` | Same — only set if Middle2 shows a gap above it |
| `Weight` | `1.0` | Weighted random selection — irrelevant with only one module |
| `BaseMeshAdjust` … `TopMeshAdjust` | defaults | Optional per-slot Rotation / Scale / Offset. See **Reusing a mesh in another orientation** below |

**Asset-level fields (on the UWallData asset itself, not per module):**

| Field | Value | Notes |
|---|---|---|
| `CornerMesh` | Your corner mesh (optional) | Placed at all four room corners. See pivot note below. Leave empty for no corner geometry. Ignored when `CornerModule` has a BaseMesh. |
| `CornerModule` | empty (optional) | A corner built like a wall module (Base / Middle / Top). Use it for corners made of several pieces, e.g. a trim + panel + trim column. For a one-piece corner set BaseMesh and tick `bUseBaseMeshOnly`. `PlacementOffset` moves the corner within its cell (at the SW corner +X/+Y is toward the room). |
| `bIsExteriorCapable` | unchecked | Not needed until Step 11 |

> **Corner mesh pivot:** The corner mesh must have a **BottomCenter** pivot — the same as
> floor tiles. It occupies one 100×100cm cell (the corner cell) and is rotated automatically
> for each of the four corners:
>
> | Corner | Yaw applied |
> |---|---|
> | SW (bottom-left) | 0° |
> | SE (bottom-right) | 90° |
> | NE (top-right) | 180° |
> | NW (top-left) | 270° |
>
> Design the mesh so that at 0° (SW corner) the interior-facing corner points toward the
> room center (NE direction). The other three corners are automatic rotations of this.
> A symmetric corner piece (e.g. a column or a quarter-circle) looks identical at all
> four rotations.

> **Reusing a mesh in another orientation (per-slot Adjust):**
> Every slot (Base, Middle1, Middle2, Top) on a wall module or the CornerModule has an Adjust
> section, so one mesh can play several roles without duplicating the asset:
>
> | Want | Set on the slot's Adjust |
> |---|---|
> | Stand a floor panel up as a wall panel | `Rotation` Pitch 90 |
> | Use a base trim as the top trim (upside down) | `Rotation` Roll 180 (preferred) or `Scale` Z = -1 |
> | Make a small piece bigger / smaller | `Scale` |
> | Nudge one slot only | `Offset` (X = into the room, Y = along the face, Z = up) |
>
> With `bAutoAlign` on (default), a rotated or scaled mesh is re-seated automatically: wall
> slots get their back face on the room's outer edge, centred along the module, bottom on the
> layer height; corner slots are centred on the corner cell. Stack heights use the rotated
> size (a 25 cm floor tile stood upright stacks as 100 or 200 cm). The `StackHeight` overrides
> still win. Slots left at their defaults are placed exactly as authored.
>
> **Prefer rotations over mirroring.** A negative Scale mirrors the mesh, and mirrored instanced
> meshes can render inside out (holes where the piece should be). Use a Rotation wherever the
> piece's shape allows it. Example: Pack B's corner top is `Panel_L` with Roll 180 + Yaw 90 instead
> of Scale Z = -1 (the piece is symmetric across its diagonal, so the result is the same).

4. Save the asset.

> **Correcting mesh depth with PlacementOffset:**
> `PlacementOffset` is in *wall-forward space* — X points into the room, Y runs along
> the wall face, Z is up. This is independent of which room face the wall is on; the
> system rotates it automatically.
>
> If your wall mesh is deeper than 100cm (one cell), its interior face will overlap the
> adjacent floor cells. To pull it flush, set `PlacementOffset.X` to a negative value:
>
> | Mesh depth | PlacementOffset.X |
> |---|---|
> | 100cm (matches cell) | `0` |
> | 135cm | `-35` |
> | 150cm | `-50` |
> | 200cm | `-100` |
>
> You can fine-tune this in the editor: click **Rebuild Room**, observe the wall overlap,
> then adjust `PlacementOffset.X` on the module and click **Rebuild Room** again.
> No recompile is needed — it reads from the data asset.

> **Closing a gap between stacked pieces (BaseMeshStackHeight):**
> The generator uses each mesh's bounding box to determine how high the next piece
> should start. If a gap appears between pieces, the bounding box is reporting a height
> larger than the mesh's visible geometry.
>
> To fix: set `BaseMeshStackHeight` to the visual height of the BaseMesh (not the bounding
> box value). For example, if the bounding box reports 135 but there is a 10-unit gap,
> the visible height is 125 — set `BaseMeshStackHeight = 125`.
>
> The same fields exist for `MiddleMesh1StackHeight` and `MiddleMesh2StackHeight`.
> Leave any field at `0` to keep using the bounding box for that piece.

---

### Step 3 — Add WallData to URoomData

1. Open `DA_RoomData_Test`.
2. Set the `WallData` field to `DA_WallData_Test`.
3. Save the asset.

---

### Step 4 — Preview

1. Select your `AMasterRoom` actor in the level.
2. Verify **Room Settings → RoomDataAsset** is still set to `DA_RoomData_Test`.
3. Click **Rebuild Room**.

**What to verify:**

- The Components panel shows one or more entries under `WallISMCPool` — one per
  unique static mesh used by your wall modules (BaseMesh, MiddleMesh1, TopMesh, etc.).
- Wall meshes appear along all four room edges, on every Wall cell (black debug boxes).
- **Corner cells** (purple boxes) show a corner mesh if `CornerMesh` is set on the
  `UWallData` asset. If left empty, corners remain open — both are valid.
- If a corner mesh appears at the wrong orientation, the yaw convention assumes the mesh
  at 0° has its interior corner pointing NE. Rotate your source mesh accordingly and
  re-import if all four corners look the same but wrong.
- Wall meshes face **inward** — the exterior (back) face of each mesh is flush with
  the outer edge of the room boundary. If meshes face outward or are misaligned,
  the pivot is wrong.
- Stack pieces are stacked vertically with no gaps: Base at Z=0, Middle1 above it
  (if assigned), Middle2 above that (if assigned), Top at the peak.
- If a gap appears between any two pieces, use the corresponding stack height override
  field on the module to correct it — no recompile needed.

**Confirming instance count via the Output Log:**

For a 6×6 room with no doors, the perimeter has 16 Wall cells (4 edges × 4 cells each,
corners excluded). With a `CornerMesh` assigned you expect:

```
[MasterRoom_0] [WALL] Wall stacks placed: 16
[MasterRoom_0] [WALL] Corner pieces placed: 4
[MasterRoom_0] [WALL] Door cells skipped: 0
```

If `CornerMesh` is null, `Corner pieces placed: 0` is logged and the line is still present.

> **Note — different wall style assets:** Corner fit and orientation have been validated
> with a single mesh style. When introducing new `UWallData` assets with different geometry,
> re-verify corner alignment in the editor — pivot placement and proportions vary per mesh,
> and the `CornerMesh` on each wall asset is independent.

> **Expected log — null WallData:** If `RoomDataAsset` has no WallData assigned, the
> Output Log will show a Critical warning and skip wall placement. Floor meshes are
> unaffected. This is the same early-exit pattern as the floor step.

---

## 6. Step 5 — Setting Up AFloorManager

`AFloorManager` holds the room layout for one floor. You place it in the level, fill in
the `RoomPlacements` array in the Details panel, and it drives spawning for all rooms on
that floor.

---

### Step 1 — Place AFloorManager in the Level

Drag an `AFloorManager` from the Outliner or Place Actors panel into your level.
Its world location becomes the origin for the entire floor grid — place it at the
intended floor height.

---

### Step 2 — Configure Floor Properties

Select the `AFloorManager` actor and open the **Details** panel.

| Property | Category | Default | What to set |
|---|---|---|---|
| `FloorIndex` | FloorManager\|Layout | 0 | Floor number (0 = ground floor, 1 = second floor, etc.) |
| `RoomHeightCm` | FloorManager\|Layout | 300 | Height of all rooms on this floor in centimeters |
| `FloorGridSize` | FloorManager\|Layout | (20, 20) | Total cell area of the floor (X × Y cells) |
| `OwningBuildingManager` | FloorManager\|Layout | nullptr | Reference to the ABuildingManager actor in this level |

---

### Step 3 — Add Room Placements

Under **FloorManager\|Layout**, find the `RoomPlacements` array and click **+** to add entries.
Each entry is an `FRoomPlacement` with these fields:

| Field | Purpose |
|---|---|
| `RoomClass` | The actor class to spawn (e.g. `AMasterRoom`) |
| `RoomDataAsset` | The `URoomData` asset that defines this room's style |
| `GridOrigin` | Top-left corner of the room footprint in cell coordinates |
| `SizeOverride` | Exact room size in cells. If (0,0), uses `RoomDataAsset->MinRoomSize` |
| `RotationDegrees` | Rotate the room layout: 0, 90, 180, or 270 |
| `Doors` | Array of `FDoorPlacement` entries (see below) |
| `bIsEntranceRoom` | Mark this room as the building entrance on floor 0 (one per building) |

**Adding a door to a room:**

Each `FDoorPlacement` in the `Doors` array describes one doorway:

| Field | Purpose |
|---|---|
| `Face` | Which wall the door is on: North (+Y), South (-Y), East (+X), West (-X) |
| `CellOffset` | Start cell of the door span, 0-based from the left as seen from inside |
| `DoorDataOverride` | Optional per-door style override; leave null to use the room's default DoorData |
| `bIsExteriorDoor` | True for doors that face the outside of the building |

---

### Step 4 — Test ClearLayout

Press the **ClearLayout** button (under **FloorManager\|Actions** in Details). This destroys
all `AMasterRoom` actors spawned by this floor manager. Use it to reset before re-generating.

**GenerateLayout** requires `OwningBuildingManager` to be set (Step 7). To test room generation
before the BuildingManager is configured, use the room's **Rebuild Room** button directly (Step 3–4).

---

## 7. Step 6 — Using PreviewLayout

`PreviewLayout` is an editor button on `AFloorManager` that draws the floor grid and every
room footprint in the viewport without spawning any actors. It also runs validation checks
and highlights invalid rooms in red.

---

### How to Use

1. Select your `AFloorManager` actor.
2. Press **PreviewLayout** (under **FloorManager\|Actions** in the Details panel).
3. The viewport immediately shows the floor grid and room footprints.
4. Press **ClearPreview** to remove the debug draw before re-running.

`PreviewLayout` clears the previous draw automatically each time it runs — you do not need
to press **ClearPreview** between previews unless you want to inspect the level without
the overlay.

---

### What You See

| Visual | Meaning |
|---|---|
| Gray grid lines | Floor cell grid — outer boundary and interior subdivisions |
| Coordinate labels (every 5 cells) | Cell (X, Y) coordinates in grid space |
| Green box | Room footprint that passed all validation checks |
| Red box | Room footprint that failed one or more checks |
| `[N] WxH` label on each box | Room index and resolved size |

---

### Validation Checks

Each time `PreviewLayout` runs, five checks fire automatically. Failures turn the room
box red and print `[CRITICAL]` messages to the Output Log.

| Check | What it catches |
|---|---|
| **Out of bounds** | Room footprint extends outside `FloorGridSize` |
| **Room overlap** | Two rooms share one or more cells |
| **Orphan door** | Door is on a face with no adjacent room, and `bIsExteriorDoor = false` |
| **Exterior door on non-perimeter face** | Door marked `bIsExteriorDoor = true` but the face is not on the building edge |
| **Misaligned shared door** | Two adjacent rooms both have doors on the shared face, but the start position or width differs |

All green = layout is valid. Press **SpawnBuilding** on `ABuildingManager` (Step 7) to generate full room geometry, or press **GenerateLayout** directly on an `AFloorManager` for a standalone single-floor test.

---

### Visualizer Toggles

The `Visualizer` component on `AFloorManager` has toggle buttons visible in the Details
panel under **Debug\|Toggle**:

| Button | What it toggles |
|---|---|
| `ToggleGrid` | Show/hide grid lines and boundary box |
| `ToggleCoordinates` | Show/hide cell coordinate labels |

Pressing any toggle button automatically re-fires `PreviewLayout` — the viewport updates
immediately without pressing the button again.

---

## 8. Step 7 — Generating a Full Building via ABuildingManager

`ABuildingManager` is the root actor for the whole building. It owns the building's
floors: each floor is an `AFloorManager` that lives in the level, attached under the
BuildingManager in the Outliner, and you set up each floor's corridors and rooms directly
on it. (The old `UBuildingData` asset is no longer used.)

---

### Step 1 — Place ABuildingManager

Drag an `ABuildingManager` (or your Blueprint of it) into the level at the building's
position. Everything is placed relative to it — move or turn it and the whole building
follows. In **BuildingManager\|Layout** set:

| Field | What to set |
|---|---|
| `FloorGridSize` | The building footprint in cells (e.g. 30×20), shared by every floor. A corridor or room that reaches outside it is not built (red in the preview). The outer walls will follow it. |
| `DefaultFloorHeightCm` | Height of the first floor. Each new floor starts with the height of the floor below. |
| `FloorClass` | Leave empty for `AFloorManager`, or pick your FloorManager Blueprint. |

---

### Step 2 — Add floors

Press **AddFloor** once per floor, ground floor first. Each press adds a FloorManager on
top, named `<Building>_Floor<N>`, stacked at the height of the floors below. Change a
floor's `RoomHeightCm` on its FloorManager and the floors above move with it.
**RemoveTopFloor** removes the top floor and everything on it.

To work on one floor at a time, tick `bHiddenInEditor` on the other floors in the
BuildingManager's **Floors** list. Hiding is editor-only; everything shows in play.

---

### Step 3 — Corridors first

Select a floor's FloorManager. In **CorridorPlacements** add one entry per corridor:

| Field | What to set |
|---|---|
| `RoomClass` | Your corridor Blueprint (e.g. `MyMasterCorridor`), or leave empty for `AMasterCorridor`. |
| `RoomDataAsset` | A **CorridorData** asset. |
| `GridOrigin` | Where the corridor's footprint starts, in floor cells. The footprint includes the wall ring. |
| `SizeOverride` | The **walkable** size in cells. The footprint is 2 cells bigger (one wall cell on each side). |
| `Doors` | The doorway points. Rooms attach to these. Same rules as corridor doors (CellOffset counts from the wall ring, 0 is a corner). |

---

### Step 4 — Rooms snap to the doorways

In **RoomPlacements** add a room, set its `RoomClass`, `RoomDataAsset` and `SizeOverride`,
then open **Attach** and tick `bAttachToCorridor`:

| Field | What to set |
|---|---|
| `CorridorIndex` | Which corridor (its number in CorridorPlacements). |
| `DoorIndex` | Which of that corridor's doors. |
| `SlideCells` | 0 centres the room on the door. Slide it along the corridor wall with + / − values. |

FloorManager places the room for you, right against the corridor, with its door lined up
with the corridor's doorway: the two doorways meet back to back. You don't set the room's
`GridOrigin` or its door on that side — the door is added using the corridor door's style,
so both ends match. Rooms and corridors can use different packs; everything sits on whole
cells, so nothing needs lining up by hand.

**A gap between corridor and room (optional):** some packs have walls that reach further
than one cell outside the corridor (Pack F's curved shells reach about 2 m), and they
would run into the room. For those, set the FloorManager's `ConnectorCells` (0–4, default
0) to leave that many cells between the corridor and its rooms. The corridor then builds
a short passage across the gap in its own style: floor and ceiling tiles across the door's
width and a 1-wide wall module on each side. For the passage the CorridorData needs 1×N
tiles (1×1 at least) in its FloorData and CeilingData, and a 1-wide module in its
WallData; the log says which is missing.

Rooms without `Attach` are still placed by `GridOrigin` as before.

**What gets built:** corridors are placed first, then rooms, each in list order. A
corridor or room that reaches outside `FloorGridSize`, or lands on a corridor or room
placed before it, is **not built**: it shows red in the preview and the log says why.
Rooms attached to a corridor that isn't built are skipped too. To fix one, move it,
shrink it, or slide it along its doorway.

---

### Step 5 — Preview with GenerateBuilding (or PreviewLayout on one floor)

**GenerateBuilding** draws every visible floor without spawning anything:

- **Cyan** — corridors. **Green** — rooms, attached ones where they will go
  (labelled `> C0.D1` = corridor 0, door 1).
- **Red** — will **not be built**, drawn where it would have gone and labelled
  `NOT BUILT` (the log says why).
- **Magenta** — built, but a door on a room placed by hand has nothing to meet (an
  orphan door, a door that doesn't line up with its neighbour's, or an exterior door
  away from the outside wall).
- **Yellow** squares — corridor doorways. **Orange** — the passage in front of an
  attached doorway (only when `ConnectorCells` is above 0).
- **Dim yellow** — the gap around corridors (only when `ConnectorCells` is above 0).
- **Dim green** — free cells, still available for rooms.

Not built: a piece outside the footprint, a piece landing on an earlier one (or on its
passage), an attachment to a corridor or door that doesn't exist or to a corridor that
isn't built, two rooms on one doorway, and a room too small for its door. An attached
room that can't be placed at all is only listed in the log.

---

### Step 6 — Generate with SpawnBuilding

**SpawnBuilding** generates every floor: corridors first, then rooms, each attached
under its FloorManager in the Outliner. Only what the preview shows in cyan, green or
magenta is built.

**Tweaking one room or corridor afterwards:** click it in the Outliner. Under **Room** its
**Room Settings**, **Seed** and **Room Height (cm)** show exactly what built it (for an
attached room: its real size and position and the door FloorManager added). Change what
you need and press **Rebuild Room** to rebuild just that piece; pressing it without changes
gives the same piece again. Grid Origin and Attach in there are only a record — the piece
builds where the actor stands, so move it by dragging.

> The floor's own list is not changed by this. Pressing **SpawnBuilding** (or the floor's
> **GenerateLayout** / **ClearLayout**, or **ClearBuilding**) rebuilds every piece from the
> floor's list and replaces the tweaked ones, so do hand changes after the last spawn. `GenerationSeed` (under
**BuildingManager\|Generation**) drives all randomization; the same seed always gives
the same building.

---

### Step 7 — Clear with ClearBuilding

**ClearBuilding** removes everything the floors generated and all previews. The floors
and their settings stay — press **SpawnBuilding** again to rebuild.

---

### Door Notes — FrameMesh and TopMesh

- **FrameMesh** is placed with exactly the same transform as DoorMesh. Author (or convert) the frame
  in the door mesh's space and it lands seated in the opening. Example: Pack B uses `Panel_I_Door`
  as DoorMesh and `Door_A_Base` as FrameMesh.
- **TopMesh** fills the wall above the door so the wall reads as continuous over the opening. It is
  stacked at `TopMeshZ` (0 = top of the door mesh), uses the door's width and `DoorPlacementOffset`,
  and has its own `TopMeshAdjust` (rotate / flip / scale) like a wall-module slot. Example: Pack B uses
  `Panel_1x1x4m_C` with Roll 180 and Scale Y 0.5 (a 4W top trim squeezed to the 2W door).
- **DoorWidth** is Two Cell (200 cm), Three Cell (300 cm) or Four Cell (400 cm). Example: Pack E uses
  Three Cell with `Wall_Door_3x3m_SM` as DoorMesh, `Door_3x3m_Base_SM` as FrameMesh and
  `Wall_C_1x4m_SM` as TopMesh with Roll 180 and Scale Y 0.75 (the 4W top trim fitted to 3W).
### Door Notes — Floor in the doorway (DoorBaseMesh / bFillFloorUnderDoor)

Doors sit in the wall ring, and the room's floor fill never covers wall-ring cells. When a door is
shallower than the wall band (Pack B's door wall is 35 cm deep in a 125 cm band), bare ground shows
in front of it. Two ways to fill it, set on the DoorData:

- **DoorBaseMesh** — a floor piece laid across the door's cells (DoorWidth x 1 cell) at floor height.
  It is placed in *door space*: X points into the room and Y runs along the wall, so you set it up
  once and it turns with the door on every wall. `DoorBaseRotation` rotates it around its pivot.
  Example: Pack B uses `Panel_ME` (100 x 200), which fits a two-cell door as-is.
- **bFillFloorUnderDoor** — used when DoorBaseMesh is empty: the door's cells get tiles from the
  room's FloorData (any 1 x N tile that fits along the door; keep a 1x1 entry in FloorData).

Leave both empty/unchecked and nothing is placed (the previous behaviour).
### Door Notes — bUseColumns

By default, `UDoorData::bUseColumns` is **false**. This means the wall cells immediately
flanking the door opening (one cell to each side) receive normal wall modules from
`WallData`, exactly like any other wall cell.

Set `bUseColumns = true` on a `UDoorData` asset when you want to use a dedicated column
mesh at the flanking cells. Behavior summary:

| `bUseColumns` | `ColumnMesh` | Result |
|---|---|---|
| `false` | any | Flanking cells receive wall modules normally |
| `true` | set | `ColumnMesh` placed at flanking cells |
| `true` | null | Flanking cells reserved and left empty |

---

### Forced Floor Placements

Pin a specific floor mesh to a cell and the room fills around it.

1. On the MasterRoom, turn on the Visualizer's **bShowGrid**, **bShowCellStates** and **bShowCoordinates**
   and press **Rebuild Room**. Each cell shows its `(X,Y)`.
2. Add an entry to **ForcedPlacements**:
   - On the room's **Room Settings** (or a FloorManager room placement) — this room only.
   - On the **RoomData** — every room that uses that RoomData.
3. Fill in the entry:
   - **CellPosition** — the footprint's lowest `(X,Y)` cell, e.g. `4,8`.
   - **Mesh** — any floor mesh (it does not need to be in the FloorData).
   - **CellsX / CellsY** — the mesh's own size in cells, the same way FloorData entries are entered
     (a 1 x 2 tile is CellsX 1, CellsY 2). Leave them at **0** to take the size from the mesh; a half-cell
     strip (0.5 x 4) counts as 1 x 4.
   - **RotationYaw** — 0 / 90 / 180 / 270. At 90 / 270 the footprint swaps (a 1 x 2 at 90 covers 2 x 1).
     The footprint always grows from the origin cell toward +X / +Y.
4. Press **Rebuild Room** again. The forced cells show yellow and the random fill skips them.

The mesh is lined up by its own edges with the origin cell's low corner, so full-cell tiles fill their
footprint exactly and half-cell strips sit flush against the origin cell's low X / low Y edge. A half-cell
strip still claims whole cells, so the other half of those cells stays empty.

Rules: the footprint must stay on floor cells (inside the wall ring: X 1..SizeX-2, Y 1..SizeY-2).
An entry that leaves the floor, overlaps an earlier forced entry, or has no mesh is skipped and the
DevLog prints why. Room-placement entries are placed before RoomData entries, so they win an overlap.

### Corridors (MasterCorridor)

A MasterCorridor is a straight corridor built like a room (floor, ceiling, walls, doors, forced placements).

1. Place a **MasterCorridor** actor and open **Room Settings** (under **Room**):
   - **RoomDataAsset** — a CorridorData asset, e.g. `DA_Sci-Fi_A_Corridor` or `DA_Sci-Fi_F_Corridor`.
   - **SizeOverride** — the **walkable** size in cells, e.g. `20 x 8` (two 4-wide lanes). The walls are built
     *outside* that area, so 8 means 8 cells to walk in for every pack.
   - **Doors** — like rooms. Grid coordinates include the wall ring, so the walkable cells are 1..SizeX and
     1..SizeY and a door's CellOffset counts from that ring (e.g. cells 3..6 of an 8-wide end).
2. Press **Rebuild Room**.

The long sides use the CorridorData's **WallData** and **DoorData**; the two short ends use its **EndWallData**
and **EndDoorData** (each empty = the long-side one). A door's own **DoorDataOverride** still wins.
**CorridorHeightCm** sets the ceiling height (A 465, F 550); 0 uses Room Height (cm).

**Run caps** (WallData → RunCaps): for shell walls such as Pack F, the cell at each end of a wall run gets a cap
(`RunCapModule`, the first `RunCapLength` cm of the cell, facing out of the run) and `RunCapFillerModule` in the
rest. Author the cap for the run end at local -Y (the start of the run on South and East faces); the other end
gets a mirror image of it automatically, the same way the Pack F demo map mirrors its end pieces.

> **Pack F doors on the long sides (East / West on a corridor that runs along X):** keep the door off the first
> and last walkable cell of the wall. Those cells hold the run caps that close the curved shell where it meets the
> end walls; a door there replaces the cap and leaves an opening at the North or South end. Start at
> **CellOffset 2**, and keep the door's last cell before the final walkable cell: for a 4-wide door on a corridor
> 20 cells long, CellOffset **2 to 16**.

**Pack F shell tops:** each shell wall is two curved pieces, a base and a top turned over to make the ceiling arch.
Copy the pairings from the Pack F demo map, because the pieces are not all modelled the same way:
`Wall_BA_4m` + `Wall_B_4m` with Top adjust **Pitch -90**; `Wall_BA_2m` or `Wall_B_2m` + `Wall_B_2m`, and
`Wall_BA_1m` + `Wall_B_1m`, with Top adjust **Roll 180**. `Wall_B_4m` and `Wall_B_1m` are never used as a base.
The run cap is `Wall_B_End_05m` as both Base and Top, with Top adjust **Pitch -90**.
`/Game/ClaudeReview/Corridors_F_Compare` has a slice of the demo map rebuilt next to the test corridors for comparison.

**Pack A is not supported for corridors (set aside 2026-12-12).** Its pieces are built for one fixed 8 m corridor
section, with ceilings lined up over the wall bays, bulkhead end walls and two floor levels, and the generator can't
build that layout cleanly. Don't build corridors with Pack A for now. The note below is kept because MirroredCeilingData
works for any pack whose ceiling halves mirror each other.

**Mirrored ceilings (MirroredCeilingData), Pack A:** Pack A's ceiling tiles are made to meet as mirror images on
the corridor's centre line: the two 4 m tiles across an 8-wide corridor are a tile and its mirror copy, so the
window pattern joins in the middle. Use a **MirroredCeilingData** asset (create it as a Data Asset of class
MirroredCeilingData) as the CorridorData's **CeilingData**. It has the same fields as CeilingData; the
difference is that every tile is turned to face the centre line and the tiles on one half are mirrored for you.
Tiles are placed in pairs, the same mesh on both sides, so the pattern always matches across the middle.
- Leave **MeshRotation** at 0 for Pack A, and don't rely on **AllowRotation** (it is ignored here).
- The halves only meet cleanly when the tiles split the width evenly, e.g. 4-wide tiles on an 8-wide corridor.
- Keep `Ceiling_UponColumnA` out of the random pool: in the demo map those strips sit only above the wall
  columns, so scattered at random they look out of place.

**Curved doors in flat walls (CurvedEndDoorData):** Pack F's door (`Wall_BA_4m_Door`) is a piece of the curved
shell. On the long sides the shell walls next to it hide its curved sides, so a plain DoorData is enough. On the
flat end walls those sides are open, so use a **CurvedEndDoorData** asset (create it as a Data Asset of class
CurvedEndDoorData) and set it as the CorridorData's **EndDoorData**. It has everything a DoorData has, plus:
- **SideCapModule** — the piece that closes each side, set up like the WallData run cap. Pack F: Base
  `Wall_B_End_05m`, Top `Wall_B_End_05m` with Top adjust **Pitch -90**.
- **SideCapLength** — how much of the neighbouring cell the cap takes, next to the door (Pack F: 50).

The caps line up with the door on their own: they use the door's **DoorPlacementOffset**. Use the module's
**PlacementOffset** only to nudge them. Set the cap up exactly like the run cap; the generator mirrors it for one
of the two sides, and mirrors its sideways nudge with it: **PlacementOffset Y** (and a slot's **Offset Y**) moves
both caps by the same amount, a positive value toward the door and a negative value away from it. X and Z move
both caps the same way. A door against a corner gets its cap in the corner cell, unless the wall style has a corner piece.
No cap is placed where the neighbouring cell is another door, a column or a run cap.

## 9. Tips and Experiments

This section captures non-obvious usage patterns and experiments worth exploring further.

---

### Using MasterRoom SizeOverride for Corridors

**Experiment:** Set **Room Settings → SizeOverride** to `(18, 6)` on a `MasterRoom` actor
and preview it with your existing wall, floor, and ceiling assets.

The result is a narrow corridor — full floor and ceiling coverage, walls on both long sides,
proper corner pieces at all four ends, and door placement working along the long faces. This
can stand in for a hallway immediately without any additional code.

**Practical use right now:**
- Use this to prototype corridor layouts and test how your wall modules tile over long runs.
- Try different widths: `(length, 2)` for a tight 200cm-wide corridor, `(length, 3)` for a
  wider 300cm passage.
- Door placement works normally — add a `FDoorPlacement` to **Room Settings → Doors** to
  cut an opening in one of the long walls.

> **Note for later:** A dedicated `AHallwayRoom` subclass is planned (CLAUDE.md Section 2,
> Step 10). Before that step is implemented, `SizeOverride` is your best tool for corridor
> prototyping. Some `SizeOverride` settings tested now may directly inform the minimum and
> maximum sizes baked into the `AHallwayRoom` subclass.

---

### Column Mesh Alignment at Door-Adjacent Corners

When a 2-cell door with columns is placed immediately next to a corner cell, the column
mesh may not align perfectly with the corner piece because both sides of the door use the
same mesh with the same rotation.

**Workaround for now:** Choose a column mesh that looks acceptable at any rotation, or
position the door at least one wall cell away from the corner so the column does not
directly adjoin the corner piece.

**This will be addressed in a future DoorData update** that adds per-side yaw overrides
for left and right columns. See DEVDOC.md Section 12.2 for the technical plan.

---

## 10. Debug Components Reference

Debug output is split across two components present on both `AMasterRoom` and `AFloorManager`.
Both are visible in the Details panel under the Components list.

---

### DevLog Component — Logging

`DevLog` controls all text output to the Output Log and the on-screen overlay.

| Property | Effect |
|---|---|
| `bEnableDebug` | Master switch — disabling this suppresses all non-critical log output |
| `bEnableScreenLogging` | Shows log messages as on-screen overlays in editor builds |
| `CurrentLogLevel` | Verbosity. `Important` is the default. `Verbose` shows per-cell detail |
| `bEnablePerformanceProfiling` | Logs timing for each generation step in milliseconds |

> `LogCritical` (used for null assets and bad configurations) always fires regardless of
> `bEnableDebug`. You cannot silence critical errors.

---

### Visualizer Component — Editor Visualization

`Visualizer` controls all debug drawing in the viewport. It is an editor-only component —
it does not compile into packaged builds.

**Properties:**

| Property | Effect |
|---|---|
| `bShowGrid` | Grid lines at every cell boundary |
| `bShowCellStates` | Colored box inside each cell showing its type |
| `bShowCoordinates` | `(X,Y)` label at each cell center |
| `GridColor` | Color of grid lines. Default: Green on AMasterRoom, Gray (80,80,80) on AFloorManager |
| `GridLineThickness` | Line thickness. Default: 5 on AMasterRoom, 1 on AFloorManager |

**Cell display colors** (for `bShowCellStates`):

| Color | State | Meaning |
|---|---|---|
| Blue | Empty | Floor cell — no mesh placed yet |
| Red | Occupied | Floor cell with a placed mesh |
| Yellow | Custom | Cell covered by a forced floor placement |
| Teal | Void | Designer-reserved empty region (Step 12) |
| Black | Wall | Structural wall or corner cell |
| Green | Door | Wall cell within a door span |

**Toggle buttons** (under **Debug\|Toggle** in Details):

| Button | What it toggles |
|---|---|
| `ToggleGrid` | `bShowGrid` |
| `ToggleCoordinates` | `bShowCoordinates` |
| `ToggleCellStates` | `bShowCellStates` |

Any toggle automatically re-fires the preview draw on the owning actor — no manual refresh needed.

---

*Last updated: Steps 5–7 complete plus DataAsset refactor. AFloorManager setup and RoomPlacements, PreviewLayout with 5 validation checks and Visualizer toggles, ABuildingManager DataAsset-driven generation. AFloorManager actors no longer placed in level — spawned from UBuildingData automatically. Three editor buttons: GenerateBuilding (wireframe grid preview all floors), SpawnBuilding (full geometry), ClearBuilding. OwningBuildingManager removed from AFloorManager. bUseColumns added to UDoorData (default false). DevLog + Visualizer components replace UDebugLog. UE 5.8.*
