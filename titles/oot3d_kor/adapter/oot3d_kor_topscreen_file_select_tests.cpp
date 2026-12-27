// OoT3D KOR's file select on the upper screen: the calls the shared code makes
// at this compilation's places, and where the game goes on after each.
#include "oot3d_kor_title_contracts.h"
#include "oot3d_top_screen_guest_addresses.h"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using namespace Oot3dNativeGame;

namespace {
int failures = 0;
void Check(bool value, const std::string &message) {
  if (!value) {
    std::cerr << "oot3d_kor_topscreen_file_select_tests: " << message << '\n';
    ++failures;
  }
}

constexpr const auto &kCode = kOot3dKorFileSelect;
constexpr uint32_t kBoardState = 0x00511448U;
constexpr uint32_t kRoot = 0x00700000U;
constexpr uint32_t kContext = 0x00710000U;
constexpr uint32_t kPass = 0x00720000U;
constexpr uint32_t kStack = 0x007FF000U;
constexpr uint32_t kCommands = 0x00740000U;
constexpr uint32_t kCaption = 0x00148B50U;

struct Call {
  uint32_t Entry;
  uint32_t Return;
  std::array<uint32_t, 4> Arguments;
};

struct Fixture {
  NativeA32Memory Memory;
  std::vector<std::pair<uint32_t, bool>> Observed;
  TopScreenReframedFileSelect Files{Memory, kCode, [this](uint32_t entry, bool begins) {
                                      if (entry == kCode.GlViewport) return false;
                                      Observed.emplace_back(entry, begins);
                                      return true;
                                    }};
  Fixture() {
    std::string error;
    Check(Memory.MapRegion({"data", 0x00500000U, 0x00300000U, true, false, {}}, &error), error);
    Memory.Write32(kOot3dKorGameMode, kOot3dKorGameModeFiles);
    Memory.Write32(kBoardState, 3U);
    Memory.Write32(kRoot + kCode.CaptionCallback, kCaption);
    Memory.Write32(kContext + 0x890U, 1U);
    Memory.Write32(kCode.PicaCommandCursor, kCommands);
    Memory.Write32(kCode.PicaCommandEnd, kCommands + 0x1000U);
  }
  // The calls made at `pc` until the game goes on, and where it does.
  std::vector<Call> Run(uint32_t pc, uint32_t *next = nullptr, uint32_t view = kCode.UpperViewReturn) {
    oot3d::recomp::a32::GuestState state{};
    state.r[4] = kRoot;
    state.r[11] = kContext;
    state.r[13] = kStack;
    state.r[15] = pc;
    Memory.Write32(kStack + 0x6CU, view);
    Memory.Write32(kStack + 0x40U, kPass);
    std::vector<Call> calls;
    oot3d::recomp::a32::ExecutionResult result;
    while (calls.size() < 40U && Files.Execute(pc, state, &result, nullptr)) {
      Check(result.pc == state.r[15], "a branch and its state differ");
      if (!Files.Pending() && state.r[15] == state.r[14]) {
        if (next != nullptr) *next = state.r[15];
        break;
      }
      calls.push_back({state.r[15], state.r[14], {state.r[0], state.r[1], state.r[2], state.r[3]}});
      if (!Files.Pending()) {
        if (next != nullptr) *next = state.r[14];
        break;
      }
    }
    Check(state.r[4] == kRoot && state.r[11] == kContext && state.r[13] == kStack, "the pass lost its registers");
    return calls;
  }
};

std::vector<uint32_t> Entries(const std::vector<Call> &calls) {
  std::vector<uint32_t> entries;
  for (const auto &call : calls)
    if (call.Entry != kCode.GlViewport) entries.push_back(call.Entry);
  return entries;
}
} // namespace

int main() {
  // What the shared code reads by EUR's addresses.
  SelectTopScreenGuestAddresses(kOot3dKorTopScreenHud.Addresses);
  Check(TopScreenGuestAddress(0x00504FB0U) == kBoardState && TopScreenGuestAddress(0x00504FB8U) == 0x00511450U &&
            TopScreenGuestAddress(0x00504FD4U) == 0x0051146CU && TopScreenGuestAddress(0x0055B548U) == 0x00569BC0U &&
            TopScreenGuestAddress(0x00588E3CU) == kOot3dKorGameMode,
        "the file select's state is at another address");

  const auto pcs = TopScreenReframedFileSelect::HookPcs(kCode);
  Check(pcs.size() == 9U && std::find(pcs.begin(), pcs.end(), 0U) == pcs.end(), "the places of the file select");
  {
    Fixture test;
    test.Memory.Write32(kBoardState, 0U);
    for (const auto pc : pcs)
      if (pc != kCode.AfterSceneReturn) Check(test.Run(pc).empty(), "a place is taken without the file board");
    test.Memory.Write32(kBoardState, 3U);
    test.Memory.Write32(kOot3dKorGameMode, kOot3dKorGameModePlay);
    for (const auto pc : pcs) Check(test.Run(pc).empty(), "a place is taken in play");
    test.Memory.Write32(kOot3dKorGameMode, kOot3dKorGameModeFiles);
    Check(test.Run(kCode.FinishCall, nullptr, 0x00103870U).empty(), "the other eye's view is taken");
  }
  {
    // Each place of the pass, in its order, with the game's own argument.
    Fixture test;
    uint32_t next = 0U;
    auto calls = test.Run(kCode.SceneBlock, &next);
    Check(Entries(calls) == std::vector{kCode.SceneDraw} && calls.back().Arguments[0] == kRoot + 0x184U &&
              next == 0x0031FE44U,
          "the scene");
    calls = test.Run(kCode.TextBlock, &next);
    Check(Entries(calls) == std::vector{kCaption} && calls.back().Arguments[0] == kContext && next == 0x0031FDC4U,
          "the caption's text");
    calls = test.Run(kCode.BoardsBlock, &next);
    Check(Entries(calls) == std::vector{kCode.PassStage3} && calls.back().Arguments[0] == kPass &&
              next == 0x0031FD7CU,
          "the caption's board");
    calls = test.Run(kCode.PresentationBlock, &next);
    Check(Entries(calls) == std::vector{kCode.PresentationDraw} && calls.back().Arguments[0] == kContext,
          "the presentation");
    calls = test.Run(kCode.LogoCall, &next);
    Check(Entries(calls) == std::vector{kCode.PassStage4} && calls[1].Arguments[0] == kPass && next == 0x0031FDCCU,
          "the logo");
  }
  {
    // The lower screen's interface, twice around Back's corner; this game
    // installs no callback after it.
    Fixture test;
    uint32_t next = 0U;
    const auto calls = test.Run(kCode.FinishCall, &next);
    Check(Entries(calls) == std::vector{kCode.PassStage5, kCode.PauseUiDraw, kCode.PauseOverlayDraw, kCode.PauseUiDraw,
                                        kCode.PauseOverlayDraw} &&
              next == 0x0031FE0CU,
          "the interface's calls");
    for (const auto &call : calls)
      if (call.Entry != kCode.GlViewport) Check(call.Return == kCode.FinishCall, "an observed call does not come back");
    Check(test.Observed.size() == 10U, "a draw is told only when it begins");
    for (size_t index = 0; index + 1U < test.Observed.size(); index += 2U)
      Check(test.Observed[index].second && !test.Observed[index + 1U].second &&
                test.Observed[index].first == test.Observed[index + 1U].first,
            "a draw's beginning and end do not belong together");
    uint32_t cursor = 0U;
    test.Memory.Read32(kCode.PicaCommandCursor, &cursor);
    Check(cursor == kCommands + 3U * 24U, "the scissors around Back's corner");
  }
  {
    // The leather under the slots, held in r5 here.
    Fixture test;
    oot3d::recomp::a32::GuestState state{};
    oot3d::recomp::a32::ExecutionResult result;
    state.r[5] = kRoot;
    Check(test.Files.Execute(kCode.LeatherBlock, state, &result, nullptr) && state.r[15] == 0x00108AA4U,
          "the leather is drawn under the slots");
    test.Memory.Write32(kRoot + 0x20U, 1U);
    Check(!test.Files.Execute(kCode.LeatherBlock, state, &result, nullptr), "another board is left out");
  }
  if (failures == 0) std::cout << "oot3d_kor_topscreen_file_select_tests passed\n";
  return failures == 0 ? 0 : 1;
}
