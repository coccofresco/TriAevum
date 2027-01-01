// OoT3D KOR's pages on the upper screen: which one is open, what of the game's
// upper screen makes way for it, and the calls that draw it.
#include "oot3d_kor_title_contracts.h"
#include "oot3d_kor_topscreen_pages.h"
#include "oot3d_native_pica_composition.h"

#include <bit>
#include <iostream>
#include <string>
#include <vector>

using namespace Oot3dNativeGame;
using namespace Oot3dNativeGame::Oot3dKorPageCode;
using Page = Oot3dKorTopScreenPage;

namespace {
int failures = 0;
void Check(bool value, const std::string &message) {
  if (!value) {
    std::cerr << "oot3d_kor_topscreen_pages_tests: " << message << '\n';
    ++failures;
  }
}

constexpr uint32_t kPlay = 0x08800000U;
constexpr uint32_t kController = 0x08808000U;
constexpr uint32_t kStackTop = 0x0FFFF000U;
constexpr uint32_t kList = 0x14001000U;

struct Fixture {
  NativeA32Memory Memory;
  Oot3dNativePicaCompositionTracker Composition;
  Oot3dKorTopScreenPages Pages;
  uint32_t Cursor = kList;

  Fixture() {
    Pages.SetUiScopes(&Composition);
    std::string error;
    Check(Memory.MapRegion({"data", 0x00500000U, 0x000D0000U, true, false, {}}, &error) &&
              Memory.MapRegion({"heap", kPlay, 0x00010000U, true, false, {}}, &error) &&
              Memory.MapRegion({"stack", 0x0FFF0000U, 0x00010000U, true, false, {}}, &error),
          error);
    Memory.Write32(kOot3dKorGameMode, kOot3dKorGameModePlay);
    Memory.Write32(kOot3dKorPlayStatePointer, kPlay);
    Memory.Write32(kOot3dKorGameOverController, kController);
    Memory.Write32(kOot3dKorTouchButtonsMode, 2U);
    Memory.Write32(kOot3dKorPicaCommandListCursor, Cursor);
    Pages.SetShown(true, false);
  }

  struct Step {
    bool Taken = false;
    oot3d::recomp::a32::GuestState State;
    oot3d::recomp::a32::ExecutionResult Result{};
  };
  Step At(uint32_t pc, uint32_t link, uint32_t r0 = 0U, uint32_t r1 = 0U) {
    Step step;
    step.State.r[0] = r0;
    step.State.r[1] = r1;
    step.State.r[13] = kStackTop;
    step.State.r[14] = link;
    step.State.r[15] = pc;
    step.Taken = Pages.Execute(pc, step.State, Memory, &step.Result);
    return step;
  }
  uint32_t Read(uint32_t address) {
    uint32_t value = 0U;
    Memory.Read32(address, &value);
    return value;
  }
  // The functions called for a page begun at `pc`, each writing 0x100 of the
  // command list, until the game goes on with its own code.
  std::vector<uint32_t> Draw(uint32_t pc, uint32_t link, bool *ground = nullptr) {
    std::vector<uint32_t> entries;
    auto step = At(pc, link, 0x005C8D68U);
    while (step.Taken && entries.size() < 20U) {
      const uint32_t entry = step.State.r[15];
      entries.push_back(entry);
      Check(step.State.r[14] == kUpperDrawn && step.State.r[13] < kStackTop && step.Result.pc == entry,
            "a call does not come back to where the next one starts");
      Check(Pages.Pending(), "a state could be saved between two of a page's calls");
      if (entry == kInterfaceDraw) {
        if (ground != nullptr) *ground = Read(kOot3dKorInterfaceGround) == 0U;
        Check(Read(kOot3dKorTouchButtonsMode) == 0U, "the touch buttons are drawn over a page");
      }
      if (entry == kGameOverChoicesDraw)
        Check(step.State.r[0] == kController && step.State.r[1] == kPlay, "what the game over asks is another's");
      Cursor += 0x100U;
      Memory.Write32(kOot3dKorPicaCommandListCursor, Cursor);
      // What a function leaves behind must not reach the game.
      step.State.r[4] = 0xDEADBEEFU;
      step.Taken = Pages.Execute(kUpperDrawn, step.State, Memory, &step.Result);
    }
    Check(!Pages.Pending() && step.State.r[13] == kStackTop && step.State.r[4] == 0U &&
              step.State.r[0] == 0x005C8D68U,
          "the game's registers are not its own after a page");
    Check(Read(kOot3dKorTouchButtonsMode) == 2U && Read(kOot3dKorInterfaceGround) == 0U,
          "the interface's state is not put back");
    return entries;
  }
};
} // namespace

int main() {
  {
    Fixture test;
    Check(Oot3dKorTopScreenPages::Read(test.Memory) == Page::None, "a page is open in play");
    for (const uint32_t pc : Oot3dKorTopScreenPages::GuestPcs())
      Check(!test.At(pc, pc == kHudDraw ? kHudDrawReturn : kUpperDrawn).Taken, "play without a page is changed");
  }
  for (const uint32_t gate : {kOot3dKorItemsPage, kOot3dKorGearPage, kOot3dKorMapPage}) {
    Fixture test;
    for (const uint32_t state : {1U, 2U, 3U}) {
      test.Memory.Write32(gate, state);
      Check(Oot3dKorTopScreenPages::Read(test.Memory) == Page::Full, "a page opening, used or closing is not read");
    }
    const auto hud = test.At(kHudDraw, kHudDrawReturn);
    Check(hud.Taken && hud.State.r[15] == kHudDrawReturn, "the HUD is drawn under a page");
    Check(!test.At(kHudDraw, 0x00200000U).Taken, "another caller's HUD is left out");
    Check(!test.At(kMessageDraw, 0x00200000U).Taken, "a page is drawn for another caller");
    bool ground = false;
    Check(test.Draw(kMessageDraw, kUpperDrawn, &ground) == std::vector{kViewport, kInterfaceDraw, kViewport} && ground,
          "the calls of a full page");
    Check(test.Pages.Drawn() == Page::Full, "a full page's sides are not covered");
    std::vector<Oot3dPicaCommandListCompositionSpan> spans;
    std::string error;
    Check(test.Composition.TakeCommandListCompositionSpans(0x14000000U, 0x10000U, spans, &error) && spans.size() == 1U &&
              spans[0].BeginAddress == kList + 0x100U && spans[0].EndAddress == kList + 0x200U,
          "the page's part of the command list");
    test.Memory.Write32(gate, 0U);
    test.At(kHudDraw, kHudDrawReturn);
    Check(test.Pages.Drawn() == Page::None, "a closed page is still the drawn one");
  }
  {
    Fixture test;
    test.Memory.Write32(kOot3dKorSystemPage, 2U);
    Check(!test.At(kUpperDrawn, 0U).Taken, "the save page is drawn over the options' description");
    bool ground = true;
    Check(test.Draw(kMessageDraw, kUpperDrawn, &ground) == std::vector{kViewport, kInterfaceDraw, kViewport} && !ground,
          "the save page over the game's picture");
    Check(test.Pages.Drawn() == Page::System, "the save page is not the drawn one");
    test.Pages.SetShown(false, false);
    Check(!test.At(kMessageDraw, kUpperDrawn).Taken && !test.At(kHudDraw, kHudDrawReturn).Taken,
          "a page is drawn with the lower screen shown");
    // The description over the page, when it is asked for.
    SelectTopScreenGuestAddresses(kOot3dKorTopScreenHud.Addresses);
    test.Pages.SetShown(true, true);
    Check(test.Draw(kMessageDraw, kUpperDrawn) ==
              std::vector{kViewport, kInterfaceDraw, kBindCommandList, kUploadProjection, kUploadModel, kSubmitMaterial,
                          kViewport, kMessageDraw, kViewport},
          "the calls of the options with their description");
    SelectTopScreenGuestAddresses({});
    test.Pages.SetShown(true, false);
    test.Memory.Write32(kOot3dKorGameMode, kOot3dKorGameModePlay + 1U);
    Check(Oot3dKorTopScreenPages::Read(test.Memory) == Page::None, "a page is read out of play");
  }
  {
    // A new file's name, over the file select's own picture.
    Fixture test;
    test.Memory.Write32(kOot3dKorNamePage, 4U);
    Check(Oot3dKorTopScreenPages::Read(test.Memory) == Page::None, "a name is asked for in play");
    test.Memory.Write32(kOot3dKorGameMode, kOot3dKorGameModeFiles);
    Check(Oot3dKorTopScreenPages::Read(test.Memory) == Page::Name, "a new file's name is not read");
    Check(!test.At(kHudDraw, kHudDrawReturn).Taken && !test.At(kMessageDraw, kUpperDrawn).Taken,
          "the file select's own draws make way for the name");
    bool ground = true;
    Check(test.Draw(kUpperDrawn, 0U, &ground) == std::vector{kViewport, kInterfaceDraw, kViewport} && !ground,
          "the name over the file select's picture");
    test.Memory.Write32(kOot3dKorNamePage, 0U);
    test.Memory.Write32(kOot3dKorItemsPage, 2U);
    Check(Oot3dKorTopScreenPages::Read(test.Memory) == Page::None, "a page of play is read in the file select");
  }
  {
    // The game over: its words alone, what it asks, and its end.
    Fixture test;
    const auto step = [&](uint16_t sequence, uint8_t value) {
      test.Memory.Write16(kPlay + kOot3dKorGameOverSequence, sequence);
      test.Memory.Write8(kController + kOot3dKorGameOverStep, value);
      return Oot3dKorTopScreenPages::Read(test.Memory);
    };
    Check(step(0U, 5U) == Page::None && step(2U, 5U) == Page::None && step(7U, 5U) == Page::None,
          "a game over is read without one");
    Check(step(5U, 1U) == Page::None && !test.At(kGameOverWordsDraw, kGameOverWordsDrawReturn, kController, kPlay).Taken,
          "the game over's words are left out while they are alone");
    for (const uint8_t value : {2, 4, 10, 15}) {
      Check(step(5U, value) == Page::GameOver, "what the game over asks is not read");
      const auto words = test.At(kGameOverWordsDraw, kGameOverWordsDrawReturn, kController, kPlay);
      Check(words.Taken && words.State.r[15] == kFadeDraw && words.State.r[0] == kPlay + kOot3dKorFade &&
                words.State.r[14] == kGameOverWordsDrawReturn,
            "the upper screen's fade goes with the words");
      bool ground = true;
      Check(test.Draw(kUpperDrawn, 0U, &ground) ==
                    std::vector{kViewport, kInterfaceDraw, kGameOverChoicesDraw, kViewport} &&
                !ground,
            "the calls of the game over");
    }
    for (const uint8_t value : {16, 17}) {
      Check(step(6U, value) == Page::GameOver && !test.At(kUpperDrawn, 0U).Taken &&
                test.At(kGameOverWordsDraw, kGameOverWordsDrawReturn, kController, kPlay).Taken,
            "the lower screen's fade is drawn over the upper one's");
    }
  }
  {
    // Half a texel in, once; a quad of nothing and a page that is not loaded
    // are left alone.
    Fixture test;
    constexpr uint32_t quads = kPlay + 0xC000U, coordinates = quads + 0x100U;
    test.Memory.Write32(kOot3dKorItemsPage, 2U);
    test.Memory.Write32(kOot3dKorPageQuads[0], quads);
    test.Memory.Write32(quads, 2U);
    test.Memory.Write32(quads + 4U, std::bit_cast<uint32_t>(256.0F));
    test.Memory.Write32(quads + 8U, std::bit_cast<uint32_t>(128.0F));
    test.Memory.Write32(quads + 0x14U, coordinates);
    const std::vector<float> corners{16.0F / 256.0F, 64.0F / 128.0F, 48.0F / 256.0F, 64.0F / 128.0F,
                                     16.0F / 256.0F, 32.0F / 128.0F, 48.0F / 256.0F, 32.0F / 128.0F};
    const std::vector<float> inset{16.5F / 256.0F, 63.5F / 128.0F, 47.5F / 256.0F, 63.5F / 128.0F,
                                   16.5F / 256.0F, 32.5F / 128.0F, 47.5F / 256.0F, 32.5F / 128.0F};
    for (uint32_t word = 0U; word < corners.size(); ++word)
      test.Memory.Write32(coordinates + word * 4U, std::bit_cast<uint32_t>(corners[word]));
    for (int draw = 0; draw < 2; ++draw) {
      test.Draw(kMessageDraw, kUpperDrawn);
      for (uint32_t word = 0U; word < inset.size(); ++word) {
        Check(test.Read(coordinates + word * 4U) == std::bit_cast<uint32_t>(inset[word]), "a quad's coordinates");
        Check(test.Read(coordinates + 32U + word * 4U) == 0U, "a quad of nothing is moved");
      }
    }
    // A state restored in the middle of nothing.
    test.At(kMessageDraw, kUpperDrawn);
    Check(test.Pages.Pending(), "a page has not begun");
    test.Pages.Reset();
    Check(!test.Pages.Pending() && test.Pages.Drawn() == Page::None, "a page outlives its state");
  }
  if (failures == 0) std::cout << "oot3d_kor_topscreen_pages_tests passed\n";
  return failures == 0 ? 0 : 1;
}
