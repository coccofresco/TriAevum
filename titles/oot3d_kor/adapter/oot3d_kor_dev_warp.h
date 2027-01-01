// Where this code.bin has what the developer warps (F1 > Dev Tools) use: the
// EUR warp's own code with these addresses, so its catalog, its writes and its
// arrival are EUR's.
#pragma once

#include "oot3d_dev_warp.h"
#include "oot3d_kor_title_contracts.h"

namespace Oot3dNativeGame {

inline constexpr DevWarpGuestCode kOot3dKorDevWarp{
    .SaveContext = kOot3dKorSaveContext,
    // EUR's rows, then one of its own.
    .EntranceTable = 0x005518F8U,
    // Both are called from the player's exits as EUR's are (0x002C5664, EUR
    // 0x003365B0), and use the same PlayState fields.
    .RequestTransition = 0x002EBC04U,
    .PrepareTransitionEffect = 0x002C227CU};

} // namespace Oot3dNativeGame
