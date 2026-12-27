#pragma once

#include <array>
#include <cstdint>

// Where a title that keeps its lower screen shows it over the upper one: the
// upper right corner, clear of the text box and the A action at the foot, in a
// size the player steps through; larger while a menu lives on it. A title whose interface is composed on the upper screen
// (TopScreen, MM3D's single screen) does not use it.
namespace Oot3dNativeGame {

enum class LowerScreenSize : std::uint8_t { Small, Medium, Large, Hidden, Count };

constexpr LowerScreenSize NextLowerScreenSize(LowerScreenSize size) noexcept {
  return static_cast<LowerScreenSize>((static_cast<std::uint8_t>(size) + 1U) %
                                      static_cast<std::uint8_t>(LowerScreenSize::Count));
}

// What the title's lower screen holds now.
enum class LowerScreenContent : std::uint8_t {
  None,  // nothing to show: the upper screen alone
  Hud,   // read at a glance: the chosen corner
  Menu,  // operated beside what the upper screen says about it: the corner, at least Medium
  Page,  // operated alone, the upper screen a backdrop: the whole height
};

struct LowerScreenPlacement {
  // Left, top, width, height as fractions of the presentation picture.
  std::array<float, 4> Rect{};
  bool Visible = false;
  // The player works on it now, so the pointer is its stylus.
  bool Operated = false;
};

// The title draws the open page on the upper screen itself, at the whole
// height: the lower screen's own picture is not shown, and the pointer is the
// stylus on the page.
inline constexpr LowerScreenPlacement kLowerScreenOnUpper{{0.0F, 0.0F, 1.0F, 1.0F}, false, true};

// The same for a part of the upper screen: `viewport` is that screen's own (x,
// y, width, height of 480x400, on its side), whose 5:3 canvas is in the middle
// of the picture. Without a size there is nothing to touch.
inline LowerScreenPlacement PlaceLowerScreenInUpper(const std::array<std::int32_t, 4> &viewport,
                                                    std::uint32_t pictureWidth, std::uint32_t pictureHeight) noexcept {
  if (viewport[2] <= 0 || viewport[3] <= 0 || pictureWidth == 0U || pictureHeight == 0U) return {};
  const float canvas = static_cast<float>(pictureHeight) * 400.0F / 240.0F / static_cast<float>(pictureWidth);
  const auto across = [](std::int32_t value) { return static_cast<float>(value) / 400.0F; };
  const auto down = [](std::int32_t value) { return static_cast<float>(value) / 480.0F; };
  return {{0.5F + (across(400 - viewport[1] - viewport[3]) - 0.5F) * canvas, down(480 - viewport[0] - viewport[2]),
           across(viewport[3]) * canvas, down(viewport[2])},
          false,
          true};
}

inline LowerScreenPlacement PlaceLowerScreen(LowerScreenContent content, LowerScreenSize size,
                                             std::uint32_t pictureWidth, std::uint32_t pictureHeight) noexcept {
  constexpr float kMargin = 0.02F;  // of the picture's height
  constexpr float kAspect = 320.0F / 240.0F;
  if (content == LowerScreenContent::None || pictureWidth == 0U || pictureHeight == 0U) return {};
  if (content == LowerScreenContent::Page || size == LowerScreenSize::Large) return {{0.0F, 0.0F, 1.0F, 1.0F}, true, true};
  const bool menu = content == LowerScreenContent::Menu;
  if (!menu && size == LowerScreenSize::Hidden) return {};
  // A menu's half height keeps clear, at 16:9, of what the upper screen says
  // about it: the title and the item in the middle, the text box below.
  const float height = menu || size == LowerScreenSize::Medium ? 0.5F : 0.34F;
  const float perWidth = static_cast<float>(pictureHeight) / static_cast<float>(pictureWidth);
  const float width = height * kAspect * perWidth;
  return {{1.0F - width - kMargin * perWidth, kMargin, width, height}, true, menu};
}

}  // namespace Oot3dNativeGame
