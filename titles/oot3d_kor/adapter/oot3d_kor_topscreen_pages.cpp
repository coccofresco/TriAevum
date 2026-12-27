#include "oot3d_kor_topscreen_pages.h"

#include "oot3d_kor_title_contracts.h"
#include "oot3d_top_screen_mod_profile.h"

#include <bit>
#include <cmath>
#include <stdexcept>

namespace Oot3dNativeGame {
namespace {

using namespace Oot3dKorPageCode;

// Below the caller's stack: room for the functions' outgoing arguments, then
// the two matrices the description is drawn with.
constexpr uint32_t kStack = 0xA0U;
constexpr uint32_t kProjectionOffset = 0x20U;
constexpr uint32_t kIdentityOffset = 0x60U;
// The upper screen's 400x240 canvas, turned as its frame buffer is, and no
// movement (TopScreenItemDescriptionRuntime's, word for word).
constexpr std::array<uint32_t, 16> kProjection{
    0x00000000U, 0xBC088889U, 0x00000000U, 0x3F800000U, 0xBBA3D70AU, 0x80000000U, 0x80000000U, 0x3F800000U,
    0x00000000U, 0x00000000U, 0x3F000000U, 0xBF000000U, 0x00000000U, 0x00000000U, 0x00000000U, 0x3F800000U};
constexpr std::array<uint32_t, 16> kIdentity{0x3F800000U, 0U, 0U, 0U, 0U, 0x3F800000U, 0U, 0U,
                                             0U, 0U, 0x3F800000U, 0U, 0U, 0U, 0U, 0x3F800000U};

// The pages are drawn from texture pages whose pictures touch, one texel to a
// pixel of the lower screen. Drawn larger, the filter reaches across a quad's
// edge into the picture beside it and leaves a line there; half a texel in, it
// does not. The game's own coordinates are whole texels, so what has been moved
// tells itself apart until the game writes it anew.
void KeepQuadsInTheirPictures(oot3d::recomp::a32::MemoryBus &memory) {
  const auto whole = [](float value) { return std::abs(value - std::round(value)) < 0.05F; };
  for (const uint32_t owner : kOot3dKorPageQuads) {
    uint32_t quads = 0U, count = 0U, coordinates = 0U;
    std::array<uint32_t, 2> size{};
    if (!memory.Read32(owner, &quads) || quads == 0U || !memory.Read32(quads, &count) ||
        count > kOot3dKorPageQuadsMaximum || !memory.Read32(quads + 4U, &size[0]) ||
        !memory.Read32(quads + 8U, &size[1]) || !memory.Read32(quads + 0x14U, &coordinates) || coordinates == 0U)
      continue;
    for (uint32_t quad = 0U; quad < count; ++quad) {
      // Corners: left top, right top, left bottom, right bottom.
      const uint32_t corners = coordinates + quad * 32U;
      for (uint32_t axis = 0U; axis < 2U; ++axis) {
        const float texels = std::bit_cast<float>(size[axis]);
        const uint32_t farCorner = axis == 0U ? 8U : 16U;
        const uint32_t beside = axis == 0U ? 16U : 8U;
        uint32_t nearWord = 0U, farWord = 0U;
        if (!(texels >= 1.0F) || !memory.Read32(corners + axis * 4U, &nearWord) ||
            !memory.Read32(corners + farCorner + axis * 4U, &farWord))
          break;
        const float nearEdge = std::bit_cast<float>(nearWord) * texels;
        const float farEdge = std::bit_cast<float>(farWord) * texels;
        if (!whole(nearEdge) || !whole(farEdge) || std::abs(farEdge - nearEdge) < 0.5F) continue;
        const float inward = farEdge > nearEdge ? 0.5F : -0.5F;
        const uint32_t nearInset = std::bit_cast<uint32_t>((nearEdge + inward) / texels);
        const uint32_t farInset = std::bit_cast<uint32_t>((farEdge - inward) / texels);
        for (const uint32_t other : {0U, beside}) {
          memory.Write32(corners + other + axis * 4U, nearInset);
          memory.Write32(corners + farCorner + other + axis * 4U, farInset);
        }
      }
    }
  }
}

// How far the game over is; 0 without one.
uint8_t GameOverStep(oot3d::recomp::a32::MemoryBus &memory) {
  uint32_t play = 0U, controller = 0U;
  uint16_t sequence = 0U;
  uint8_t step = 0U;
  return memory.Read32(kOot3dKorPlayStatePointer, &play) && play != 0U &&
                 memory.Read16(play + kOot3dKorGameOverSequence, &sequence) && sequence >= 3U && sequence <= 6U &&
                 memory.Read32(kOot3dKorGameOverController, &controller) && controller != 0U &&
                 memory.Read8(controller + kOot3dKorGameOverStep, &step)
             ? step
             : uint8_t{0U};
}

} // namespace

std::vector<uint32_t> Oot3dKorTopScreenPages::GuestPcs() { return {kHudDraw, kGameOverWordsDraw, kMessageDraw, kUpperDrawn}; }

Oot3dKorTopScreenPage Oot3dKorTopScreenPages::Read(oot3d::recomp::a32::MemoryBus &memory) {
  uint32_t mode = 0U, items = 0U, gear = 0U, map = 0U, system = 0U, name = 0U;
  if (!memory.Read32(kOot3dKorGameMode, &mode)) return Oot3dKorTopScreenPage::None;
  if (mode == kOot3dKorGameModeFiles)
    return memory.Read32(kOot3dKorNamePage, &name) && name != 0U ? Oot3dKorTopScreenPage::Name
                                                                 : Oot3dKorTopScreenPage::None;
  if (!memory.Read32(kOot3dKorItemsPage, &items) ||
      !memory.Read32(kOot3dKorGearPage, &gear) || !memory.Read32(kOot3dKorMapPage, &map) ||
      !memory.Read32(kOot3dKorSystemPage, &system) || mode != kOot3dKorGameModePlay)
    return Oot3dKorTopScreenPage::None;
  if (GameOverStep(memory) >= kOot3dKorGameOverAsks) return Oot3dKorTopScreenPage::GameOver;
  if (system != 0U) return Oot3dKorTopScreenPage::System;
  return items != 0U || gear != 0U || map != 0U ? Oot3dKorTopScreenPage::Full : Oot3dKorTopScreenPage::None;
}

void Oot3dKorTopScreenPages::Reset() noexcept {
  // A restored state holds the game between two frames, never inside a page.
  mCount = 0U;
  mNext = 0U;
  mSuppressed = false;
  mPage = Oot3dKorTopScreenPage::None;
  mDrawn = Oot3dKorTopScreenPage::None;
}

void Oot3dKorTopScreenPages::Begin(Oot3dKorTopScreenPage page, const oot3d::recomp::a32::GuestState &state,
                                   oot3d::recomp::a32::MemoryBus &memory) {
  const uint32_t stack = state.r[13] - kStack;
  mPage = page;
  mDrawn = page;
  mCaller = state;
  mCount = 0U;
  mNext = 0U;
  KeepQuadsInTheirPictures(memory);
  const auto add = [this](uint32_t entry, std::array<uint32_t, 4> arguments) { mCalls[mCount++] = {entry, arguments}; };
  add(kViewport, {0U, 40U, 480U, 320U});  // 320x240 in the middle of 400x240, on its side and twice as fine
  add(kInterfaceDraw, {});
  uint32_t play = 0U, over = 0U;
  if (page == Oot3dKorTopScreenPage::GameOver && memory.Read32(kOot3dKorPlayStatePointer, &play) &&
      memory.Read32(kOot3dKorGameOverController, &over))
    add(kGameOverChoicesDraw, {over, play});
  TopScreenItemDescriptionInputs inputs;
  auto *native = dynamic_cast<NativeA32Memory *>(&memory);
  if ((page == Oot3dKorTopScreenPage::Full || page == Oot3dKorTopScreenPage::System) && mDescription && native != nullptr &&
      ReadTopScreenItemDescriptionInputs(*native, &inputs) &&
      (page == Oot3dKorTopScreenPage::System || TopScreenItemDescriptionDrawEligible(inputs, true))) {
    for (uint32_t word = 0U; word < kProjection.size(); ++word)
      if (!memory.Write32(stack + kProjectionOffset + word * 4U, kProjection[word]) ||
          !memory.Write32(stack + kIdentityOffset + word * 4U, kIdentity[word]))
        throw std::runtime_error("OoT3D KOR: the item description has no stack");
    add(kBindCommandList, {kInterfaceMaterial});
    add(kUploadProjection, {kInterfaceMaterial, stack + kProjectionOffset, stack + kIdentityOffset});
    add(kUploadModel, {kInterfaceMaterial, stack + kIdentityOffset});
    add(kSubmitMaterial, {kInterfaceMaterial});
    add(kViewport, {page == Oot3dKorTopScreenPage::Full ? ResolveTopScreenItemDescriptionOffset(inputs) : 0U, 0U, 480U,
                    400U});
    add(kMessageDraw, {mCaller.r[0]});
  }
  add(kViewport, {0U, 0U, 480U, 400U});
}

bool Oot3dKorTopScreenPages::DrawsInterface(uint32_t entry) noexcept {
  return entry == kInterfaceDraw || entry == kGameOverChoicesDraw;
}

void Oot3dKorTopScreenPages::Suppress(oot3d::recomp::a32::MemoryBus &memory) {
  // What the interface's draw also holds: the ground behind a page, which only
  // the full ones keep, and the touch buttons.
  const std::array<uint32_t, 2> addresses{kOot3dKorInterfaceGround, kOot3dKorTouchButtonsMode};
  for (size_t index = 0; index < addresses.size(); ++index)
    if (!memory.Read32(addresses[index], &mSaved[index])) throw std::runtime_error("OoT3D KOR: no interface to draw");
  mSuppressed = true;
  if (mPage != Oot3dKorTopScreenPage::Full) memory.Write32(kOot3dKorInterfaceGround, 1U);
  memory.Write32(kOot3dKorTouchButtonsMode, 0U);
}

void Oot3dKorTopScreenPages::Restore(oot3d::recomp::a32::MemoryBus &memory) {
  mSuppressed = false;
  memory.Write32(kOot3dKorInterfaceGround, mSaved[0]);
  memory.Write32(kOot3dKorTouchButtonsMode, mSaved[1]);
}

bool Oot3dKorTopScreenPages::Execute(uint32_t pc, oot3d::recomp::a32::GuestState &state,
                                     oot3d::recomp::a32::MemoryBus &memory,
                                     oot3d::recomp::a32::ExecutionResult *result) {
  const auto branch = [&](uint32_t entry) {
    state.r[15] = entry;
    *result = {oot3d::recomp::a32::ExitKind::Branch, entry, oot3d::recomp::a32::FallbackReason::None, pc};
    return true;
  };
  if (!Pending()) {
    const auto page = mShown ? Read(memory) : Oot3dKorTopScreenPage::None;
    if (pc == kHudDraw) {
      // The HUD's draw also writes the page's title; both make way for it.
      if (page == Oot3dKorTopScreenPage::None) mDrawn = page;
      return page != Oot3dKorTopScreenPage::None && page != Oot3dKorTopScreenPage::Name &&
             state.r[14] == kHudDrawReturn && branch(kHudDrawReturn);
    }
    if (pc == kGameOverWordsDraw) {
      if (page != Oot3dKorTopScreenPage::GameOver || state.r[14] != kGameOverWordsDrawReturn) return false;
      state.r[0] = state.r[1] + kOot3dKorFade;
      return branch(kFadeDraw);
    }
    // A page takes the place of the description under it; what the game over
    // asks and a file's name come after everything else.
    const bool last = page == Oot3dKorTopScreenPage::GameOver || page == Oot3dKorTopScreenPage::Name;
    if (pc != (last ? kUpperDrawn : kMessageDraw) ||
        page == Oot3dKorTopScreenPage::None || (pc == kMessageDraw && state.r[14] != kUpperDrawn))
      return false;
    // The game's own fade of the upper screen ends the game over.
    if (page == Oot3dKorTopScreenPage::GameOver && GameOverStep(memory) >= kOot3dKorGameOverAsked) return false;
    Begin(page, state, memory);
  } else if (pc != kUpperDrawn) {
    return false;  // the description, called for the page
  } else if (const uint32_t entry = mCalls[mNext - 1U].Entry; DrawsInterface(entry)) {
    uint32_t cursor = 0U;
    if (mUiScopes != nullptr && memory.Read32(kOot3dKorPicaCommandListCursor, &cursor)) mUiScopes->EndUi(cursor, entry);
    if (mSuppressed) Restore(memory);
  }
  if (mNext < mCount) {
    const auto &call = mCalls[mNext++];
    state = mCaller;
    for (size_t index = 0; index < call.Arguments.size(); ++index) state.r[index] = call.Arguments[index];
    state.r[13] -= kStack;
    state.r[14] = kUpperDrawn;
    if (call.Entry == kInterfaceDraw) Suppress(memory);
    if (DrawsInterface(call.Entry)) {
      uint32_t cursor = 0U;
      if (mUiScopes != nullptr && memory.Read32(kOot3dKorPicaCommandListCursor, &cursor)) mUiScopes->BeginUi(cursor);
    }
    return branch(call.Entry);
  }
  state = mCaller;
  state.r[15] = kUpperDrawn;
  mCount = 0U;
  mNext = 0U;
  return false;
}

} // namespace Oot3dNativeGame
