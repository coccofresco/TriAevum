// Marks what a title adapter draws of the interface itself, outside the
// places the composition tracker knows the game to draw it from.
#pragma once

#include <cstdint>

namespace Oot3dNativeGame {

class Oot3dNativeUiScopes {
public:
  virtual ~Oot3dNativeUiScopes() = default;
  // The command list's write cursor as the draw is entered, and as it has
  // returned; `sourcePc` names the draw.
  virtual void BeginUi(uint32_t cursor) = 0;
  virtual void EndUi(uint32_t cursor, uint32_t sourcePc) = 0;
};

} // namespace Oot3dNativeGame
