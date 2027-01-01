// OoT3D KOR's pages (items, gear, map, save and a new file's name) on the upper
// screen. The game
// draws them on the lower one, after the upper one is done. While the TopScreen
// interface is shown, its own draw of them is run once more as the last draw of
// the upper screen, at the whole height, as the EUR profile does with the save
// page (TopScreenSystemPageRuntime).
#pragma once

#include "oot3d_native_a32_memory.h"
#include "oot3d_native_ui_scopes.h"
#include "recomp/a32_runtime.h"

#include <array>
#include <cstdint>
#include <vector>

namespace Oot3dNativeGame {

enum class Oot3dKorTopScreenPage : std::uint8_t {
  None,
  Full,    // items, gear, map: the page covers what is behind it
  System,  // save and its options: over the game's picture, without the page's ground
  GameOver,  // what the game over asks, in the place of its words; without the ground as well
  Name,      // a new file's name, over the file select's sky
};

class Oot3dKorTopScreenPages {
public:
  // Who is told which draws are the interface's.
  void SetUiScopes(Oot3dNativeUiScopes *scopes) noexcept { mUiScopes = scopes; }

  // The code the pages are drawn from, each the start of a translated block.
  static std::vector<uint32_t> GuestPcs();
  // The page open.
  static Oot3dKorTopScreenPage Read(oot3d::recomp::a32::MemoryBus &memory);

  // Whether the TopScreen interface is the one shown, and whether the items
  // and gear pages and the options have their description over them.
  void SetShown(bool shown, bool description) noexcept {
    mShown = shown;
    mDescription = description;
  }
  // The page the upper screen's last draw ended with.
  [[nodiscard]] Oot3dKorTopScreenPage Drawn() const noexcept { return mDrawn; }
  // Between two of the game's functions called for a page.
  [[nodiscard]] bool Pending() const noexcept { return mNext != 0U; }
  // At one of GuestPcs(): true with the branch to take, false to go on with the
  // game's own code.
  bool Execute(uint32_t pc, oot3d::recomp::a32::GuestState &state, oot3d::recomp::a32::MemoryBus &memory,
               oot3d::recomp::a32::ExecutionResult *result);
  void Reset() noexcept;

private:
  struct Call {
    uint32_t Entry = 0U;
    std::array<uint32_t, 4> Arguments{};
  };
  void Begin(Oot3dKorTopScreenPage page, const oot3d::recomp::a32::GuestState &state,
             oot3d::recomp::a32::MemoryBus &memory);
  // Whether what a call draws is the interface's, on its own 5:3 canvas.
  static bool DrawsInterface(uint32_t entry) noexcept;
  void Suppress(oot3d::recomp::a32::MemoryBus &memory);
  void Restore(oot3d::recomp::a32::MemoryBus &memory);

  Oot3dNativeUiScopes *mUiScopes = nullptr;
  bool mShown = false;
  bool mDescription = false;
  Oot3dKorTopScreenPage mDrawn = Oot3dKorTopScreenPage::None;
  // The page being drawn: the calls it takes, the next of them, and the
  // registers of the upper screen's draw it was started in.
  Oot3dKorTopScreenPage mPage = Oot3dKorTopScreenPage::None;
  std::array<Call, 9> mCalls{};
  uint32_t mCount = 0U;
  uint32_t mNext = 0U;
  bool mSuppressed = false;
  std::array<uint32_t, 2> mSaved{};
  oot3d::recomp::a32::GuestState mCaller{};
};

} // namespace Oot3dNativeGame
