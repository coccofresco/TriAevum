// The TopScreen HUD's place in OoT3D KOR: the address table, the actions of the
// D-pad it can carry out, and the atlas the package carries.
#include "oot3d_kor_title_contracts.h"
#include "oot3d_top_screen_items_shortcuts.h"
#include "oot3d_top_screen_texture_overrides.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

using namespace Oot3dNativeGame;

namespace {
int failures = 0;
void Check(bool value, const char *message) {
  if (!value) {
    std::cerr << "oot3d_kor_topscreen_hud_tests: " << message << '\n';
    ++failures;
  }
}

void Put32(std::vector<std::uint8_t> &bytes, std::size_t offset, std::uint32_t value) {
  for (unsigned index = 0; index < 4U; ++index) bytes[offset + index] = static_cast<std::uint8_t>(value >> (index * 8U));
}

bool Write(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes) {
  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return stream.good();
}
} // namespace

int main() {
  Check(TopScreenGuestAddress(0x00587958U) == 0x00587958U && TopScreenGuestAddress(0x12345678U) == 0x12345678U,
        "EUR's addresses are not its own");

  SelectTopScreenGuestAddresses(kOot3dKorTopScreenHud.Addresses);
  Check(TopScreenGuestAddress(0x00587958U) == kOot3dKorSaveContext, "the save context");
  Check(TopScreenGuestAddress(0x00588E3CU) == kOot3dKorGameMode, "game_mode");
  Check(TopScreenGuestAddress(0x005043E0U) == kOot3dKorPlayStatePointer, "the PlayState pointer");
  Check(TopScreenGuestAddress(0x0050AF68U) == 0x0051609CU, "the touch buttons' mode");
  Check(TopScreenGuestAddress(0x004FC688U) == 0x00508A70U, "the Quest renderer");
  Check(TopScreenGuestAddress(0x004FDA84U) == 0x00509EA8U && TopScreenGuestAddress(0x004FDABCU) == 0x00509EE0U,
        "the minimap");
  Check(TopScreenGuestAddress(0x0050A530U) == 0x00515630U, "the system page");
  Check(TopScreenGuestAddress(0x005093F8U) == kOot3dKorOcarinaPage, "the ocarina's page");
  Check(TopScreenGuestAddress(0x0053CBD4U) == 0x0054A8F0U && TopScreenGuestAddress(0x0053CB20U) == 0x0054A828U,
        "the wallet's mask and shift");
  Check(TopScreenGuestAddress(0x0050944CU) == 0x00514548U && TopScreenGuestAddress(0x0050A3B0U) == 0x005154ACU &&
            TopScreenGuestAddress(0x004D53C8U) == 0x004DD33CU && TopScreenGuestAddress(0x0053C9D4U) == 0x0054A6F0U,
        "the ocarina's pictures, songs and what has been learned");
  Check(TopScreenGuestAddress(0x00506C58U + 0x3DU) == 0x00513110U + 0x3DU &&
            TopScreenGuestAddress(0x004DBD9AU + 0x0FU) == 0x004E42BEU + 0x0FU &&
            TopScreenGuestAddress(0x0053CC00U) == 0x0054A91CU && TopScreenGuestAddress(0x00587A0EU) == 0x00596086U &&
            TopScreenGuestAddress(0x00588ECAU) == 0x00597542U,
        "the items' ages, actions and slots, and what Link owns");
  Check(TopScreenGuestAddress(0x005C1878U) == 0U && TopScreenGuestAddress(0x004FC647U) == 0U &&
            TopScreenGuestAddress(0U) == 0U,
        "an address the table does not list is not refused");
  auto ranges = std::vector(kOot3dKorTopScreenAddresses.begin(), kOot3dKorTopScreenAddresses.end());
  for (const auto member : {&TopScreenGuestAddressRange::Eur, &TopScreenGuestAddressRange::Title}) {
    std::sort(ranges.begin(), ranges.end(), [&](const auto &a, const auto &b) { return a.*member < b.*member; });
    for (std::size_t index = 1; index < ranges.size(); ++index)
      Check(ranges[index - 1U].*member + ranges[index - 1U].Size <= ranges[index].*member, "two ranges overlap");
  }
  SelectTopScreenGuestAddresses({});

  TopScreenUiConfig config;
  config.TouchLayout = true;
  config.ChildDpad = {TopScreenDpadAction::MinimapToggle, TopScreenDpadAction::Boomerang, TopScreenDpadAction::None,
                      TopScreenDpadAction::Ocarina};
  const auto resolved = ResolveTitleTopScreenHudConfig(config);
  Check(resolved.AdultDpad == config.AdultDpad && resolved.ChildDpad == config.ChildDpad,
        "the player's shortcuts are not kept");
  Check(!resolved.TouchLayout && resolved.HudScale == config.HudScale, "the rest of the configuration");

  // One uncompressed 512x256 level, as custom_ui01.ctxb holds it.
  std::vector<std::uint8_t> ctxb(0x48U + 512U * 256U, 0x5AU);
  std::fill(ctxb.begin(), ctxb.begin() + 0x48, std::uint8_t{0});
  std::copy_n("ctxb", 4, ctxb.begin());
  std::copy_n("tex ", 4, ctxb.begin() + 0x18);
  Put32(ctxb, 0x14U, 0x48U);
  Put32(ctxb, 0x24U, 512U * 256U);
  Put32(ctxb, 0x2CU, 512U | (256U << 16U));
  Put32(ctxb, 0x30U, 0x675BU);
  const auto path = std::filesystem::temp_directory_path() / "oot3d_kor_topscreen_hud_tests.ctxb";
  std::string error;
  TopScreenTextureOverridePack pack;
  Check(Write(path, ctxb) && pack.LoadUiAtlas(path, &error), "the atlas is refused");
  const auto *atlas = pack.FindProfileTexture(kTopScreen30UiAtlasSemantic);
  Check(atlas != nullptr && atlas->Width == 512U && atlas->Height == 256U && atlas->NativePicaFormat == 0x0DU &&
            atlas->EncodedPayload.size() == 512U * 256U && atlas->EncodedPayload.front() == 0x5AU,
        "the atlas is not the one drawn");
  Put32(ctxb, 0x30U, 0x6752U);
  TopScreenTextureOverridePack refused;
  Check(Write(path, ctxb) && !refused.LoadUiAtlas(path, &error) && !error.empty(), "another format is taken");
  ctxb.resize(0x1000U);
  Put32(ctxb, 0x30U, 0x675BU);
  Check(Write(path, ctxb) && !refused.LoadUiAtlas(path, &error), "a cut atlas is taken");
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
  Check(!refused.LoadUiAtlas(path, &error), "a missing atlas is taken");

  if (failures == 0) std::cout << "oot3d_kor_topscreen_hud_tests passed\n";
  return failures == 0 ? 0 : 1;
}
