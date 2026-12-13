#pragma once

#include "CoreMinimal.h"
#include "CeilingData.h"
#include "MirroredCeilingData.generated.h"

// CeilingData for tiles that meet as mirror images along a corridor's centre line (Pack A: Ceiling_A,
// Ceiling_Win_A, Ceiling_Win_B). Each tile is authored with the edge that sits on the centre line on its
// local -Y side. The ceiling fill turns every tile so that edge faces the centre line across the room's
// short axis, and mirrors the tiles on the low half, so the two halves join the way the Pack A demo map
// lays them out. Tiles are placed in pairs: the same mesh on both sides of the centre line. AllowRotation is ignored; MeshRotation still applies first, to correct a pack whose
// tiles face another way. Everything else works like UCeilingData.
//
// The two halves meet cleanly when the tiles split the width evenly (e.g. 4-wide tiles in an 8-wide
// corridor). A tile centred on the centre line is placed as authored.
UCLASS(BlueprintType)
class BUILDINGGENERATOR_API UMirroredCeilingData : public UCeilingData
{
	GENERATED_BODY()
};
