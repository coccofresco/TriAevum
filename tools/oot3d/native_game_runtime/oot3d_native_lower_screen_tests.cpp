// A title that keeps its lower screen: where it is shown, and the player's
// name its system keyboard returns.
#include "oot3d_native_lower_screen.h"
#include "oot3d_native_player_name.h"

#include <cmath>
#include <iostream>

using namespace Oot3dNativeGame;

namespace {
int failures = 0;
void Check(bool value, const char* message) {
  if (!value) {
    std::cerr << "oot3d_native_lower_screen_tests: " << message << '\n';
    ++failures;
  }
}
} // namespace

int main() {
  using Content = LowerScreenContent;
  using Size = LowerScreenSize;
  for (const auto [width, height] : {std::pair{1280U, 720U}, {3440U, 1440U}, {960U, 720U}, {800U, 480U}}) {
    for (const auto content : {Content::Hud, Content::Menu}) {
      for (const auto size : {Size::Small, Size::Medium}) {
        const auto placed = PlaceLowerScreen(content, size, width, height);
        const auto [left, top, across, down] = placed.Rect;
        Check(placed.Visible && placed.Operated == (content == Content::Menu), "a corner is not shown as used");
        Check(left >= 0.0F && top >= 0.0F && left + across <= 1.0F && top + down <= 1.0F, "a corner leaves the picture");
        Check(top + down < 0.64F, "a corner covers the upper screen's text box");
        Check(std::fabs(across * width / (down * height) - 4.0F / 3.0F) < 0.001F, "a corner is not 4:3");
      }
    }
  }
  Check(PlaceLowerScreen(Content::Menu, Size::Small, 1280, 720).Rect[0] > 0.6F, "a menu covers its title");
  Check(PlaceLowerScreen(Content::Page, Size::Hidden, 1280, 720).Rect == std::array{0.0F, 0.0F, 1.0F, 1.0F},
        "a page is not the whole height");
  Check(PlaceLowerScreen(Content::Hud, Size::Large, 1280, 720).Operated, "the large screen takes no stylus");
  Check(PlaceLowerScreen(Content::Menu, Size::Hidden, 1280, 720).Visible, "a menu can be hidden");
  Check(!PlaceLowerScreen(Content::Hud, Size::Hidden, 1280, 720).Visible, "the hidden corner is shown");
  Check(!PlaceLowerScreen(Content::None, Size::Large, 1280, 720).Visible, "an empty lower screen is shown");
  Check(!PlaceLowerScreen(Content::Page, Size::Small, 0, 0).Visible, "a window without a picture shows it");
  // The file select's part of the upper screen, (12, 44) to (236, 212) of its
  // 400x240, which is as high as the picture and in its middle.
  for (const auto [width, height] : {std::pair{1280U, 720U}, {3440U, 1440U}, {800U, 480U}}) {
    const auto placed = PlaceLowerScreenInUpper({56, 164, 336, 224}, width, height);
    const float scale = height / 240.0F;
    const float left = (width - 400.0F * scale) / 2.0F;
    Check(!placed.Visible && placed.Operated, "a part of the upper screen is shown again, or not used");
    Check(std::fabs(placed.Rect[0] * width - (left + 12.0F * scale)) < 0.1F &&
              std::fabs(placed.Rect[1] * height - 44.0F * scale) < 0.1F &&
              std::fabs(placed.Rect[2] * width - 224.0F * scale) < 0.1F &&
              std::fabs(placed.Rect[3] * height - 168.0F * scale) < 0.1F,
          "a touch does not meet what is drawn on the upper screen");
  }
  Check(!PlaceLowerScreenInUpper({}, 1280, 720).Operated && !PlaceLowerScreenInUpper({}, 1280, 720).Visible,
        "a screen without its lower one is touched");
  auto size = Size::Small;
  for (const auto next : {Size::Medium, Size::Large, Size::Hidden, Size::Small})
    Check((size = NextLowerScreenSize(size)) == next, "the sizes are not stepped in order");

  Check(DecodePlayerName("Link") == u"Link", "an ASCII name changed");
  Check(DecodePlayerName("\xEF\xBB\xBF \xEB\xA7\x81\xED\x81\xAC \r\nsecond") == u"\uB9C1\uD06C",
        "Notepad's file is not read as its first line");
  Check(DecodePlayerName("\xC3\xA9") == u"\u00E9", "a two-byte character is not read");
  for (const auto* broken : {"", "\r\nLink", "\xEB\xA7", "\xFF", "\xC0\x80", "\xED\xA0\x80", "a\tb", "\xF0\x9F\x98\x80"})
    Check(DecodePlayerName(broken).empty(), "an unusable name is accepted");
  Check(ReadPlayerName("no-such-directory/player_name.txt", u"Link") == u"Link", "a missing file has no default");

  if (failures != 0) return 1;
  std::cout << "oot3d_native_lower_screen_tests: ok\n";
  return 0;
}
