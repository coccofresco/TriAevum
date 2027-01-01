// OoT3D KOR's scene addresses in the observers EUR's scene effects come from:
// which draw is the world's, the atmosphere's, an actor's or the interface's,
// and which light a model has.
#include "oot3d_kor_scene_code.h"

#include "oot3d_native_a32_memory.h"
#include "recomp/a32_runtime.h"

#include <algorithm>
#include <array>
#include <bit>
#include <iostream>
#include <string>
#include <vector>

using namespace Oot3dNativeGame;

namespace {
int failures = 0;
void Check(bool value, const char *message) {
  if (value) return;
  std::cerr << "oot3d_kor_scene_code_tests: " << message << '\n';
  ++failures;
}

// The pages of the guest the tests write.
void Map(NativeA32Memory &memory) {
  for (const uint32_t page : {0x0055A000U, 0x00595000U, 0x00597000U, 0x005BB000U, 0x08100000U, 0x08200000U,
                              0x08300000U, 0x08400000U, 0x08500000U, 0x08600000U}) {
    std::string error;
    Check(memory.MapRegion({"scene-code-test", page, 0x1000U, true, false, {}}, &error), "a page is not mapped");
  }
}

constexpr const auto &kCode = kOot3dKorPicaComposition;
constexpr uint32_t kList = 0x14001000U;
constexpr uint32_t kPacket = 0x08100000U;
constexpr uint32_t kPacketBytes = 0x40U;

struct Fixture {
  NativeA32Memory Memory;
  Oot3dNativePicaCompositionTracker Tracker;
  oot3d::recomp::a32::GuestState State;
  uint32_t Cursor = kList;

  Fixture() {
    Map(Memory);
    Tracker.SetCode(kCode);
    Memory.Write32(kCode.CommandListCursor, Cursor);
    Memory.Write32(kPacket + 0x10U, kPacketBytes);
  }
  void At(uint32_t pc) { Tracker.ObserveBlockEntry(pc, State, Memory); }
  void Call(uint32_t entry, uint32_t from) {
    State.r[14] = from;
    At(entry);
  }
  // A packet of a model's meshes, appended to the list.
  void Mesh() {
    const uint32_t kept = State.r[0];
    State.r[0] = kPacket;
    At(kCode.MeshPacketSubmit);
    State.r[0] = kept;
    Advance();
  }
  void Advance() {
    Cursor += kPacketBytes;
    Memory.Write32(kCode.CommandListCursor, Cursor);
  }
  std::vector<Oot3dPicaCommandListCompositionSpan> Take() {
    std::vector<Oot3dPicaCommandListCompositionSpan> spans;
    std::string error;
    Check(Tracker.TakeCommandListCompositionSpans(0x14000000U, 0x100000U, spans, &error), "a list is refused");
    return spans;
  }
};

void TestHooks() {
  const auto hooks = kCode.HookPcs();
  Check(std::is_sorted(hooks.begin(), hooks.end()) &&
            std::adjacent_find(hooks.begin(), hooks.end()) == hooks.end() &&
            std::all_of(hooks.begin(), hooks.end(), [](uint32_t pc) { return pc >= 0x00100000U && (pc & 3U) == 0U; }),
        "the observed addresses");
  const auto &eur = Oot3dEurPicaCompositionCode();
  Check(kCode.CmbReturns.size() == eur.CmbReturns.size() &&
            kCode.AtmosphereScopes.size() == eur.AtmosphereScopes.size() &&
            kCode.PrimitivePacketReturns.size() == eur.PrimitivePacketReturns.size(),
        "a draw EUR's composition tells apart is missing");
  for (const auto &scopes : {kCode.UiViews, kCode.AtmosphereScopes})
    for (const auto &scope : scopes)
      Check(std::count(scopes.begin(), scopes.end(), scope) == 1, "a draw is there twice");
}

void TestInterface() {
  for (const auto &view : kCode.UiViews) {
    Fixture test;
    test.Call(view.Entry, view.Return);
    test.Advance();
    test.At(view.Return);
    test.Advance();
    const auto spans = test.Take();
    Check(spans.size() == 1U && spans[0].BeginAddress == kList && spans[0].EndAddress == kList + kPacketBytes &&
              spans[0].Attribution.Layer == Oot3dPicaCompositionLayer::Ui &&
              spans[0].Attribution.SourcePc == view.Entry,
          "a part of the interface is not marked");
    test.Call(view.Entry, 0x00200000U);
    test.Advance();
    test.At(view.Return);
    Check(test.Take().empty(), "another caller's draw is marked");
  }
  // What the adapter draws itself.
  Fixture test;
  test.Tracker.EndUi(test.Cursor, 0x001088DCU);
  Check(test.Take().empty(), "a draw that never began is marked");
  test.Tracker.BeginUi(test.Cursor);
  test.Advance();
  test.Call(kCode.UiViews[0].Entry, kCode.UiViews[0].Return);
  test.At(kCode.UiViews[0].Return);
  test.Advance();
  test.Tracker.EndUi(test.Cursor, 0x001088DCU);
  auto spans = test.Take();
  Check(spans.size() == 1U && spans[0].BeginAddress == kList && spans[0].EndAddress == kList + 2U * kPacketBytes &&
            spans[0].Attribution.SourcePc == 0x001088DCU,
        "a page is not one part of the interface");
  test.Call(kCode.UiViews[0].Entry, kCode.UiViews[0].Return);
  test.Tracker.BeginUi(test.Cursor);
  test.Advance();
  test.Tracker.EndUi(test.Cursor, 0x001088DCU);
  test.At(kCode.UiViews[0].Return);
  spans = test.Take();
  Check(spans.size() == 1U && spans[0].Attribution.SourcePc == kCode.UiViews[0].Entry,
        "the game's own part of the interface is ended by another");
  test.Tracker.BeginUi(test.Cursor);
  test.Tracker.Reset();
  test.Advance();
  test.Tracker.EndUi(test.Cursor, 0x001088DCU);
  Check(test.Take().empty(), "a forgotten draw is marked");
}

void TestWorld() {
  // An actor's model, queued while it is drawn and rendered from the queue: its
  // place is found by the array this compilation keeps in r6.
  constexpr uint32_t kActor = 0x08200000U, kArray = 0x08300000U, kIndex = 3U;
  Fixture test;
  test.Memory.Write16(kActor, 0x0015U);
  test.State.r[0] = 0x08400000U;
  test.At(kCode.GameplayDraw);
  test.State.r[1] = kActor;
  test.At(kCode.ActorDraw);
  test.State.r[1] = kArray + kIndex * 8U;
  test.State.r[2] = 0x08500000U;
  test.At(kCode.ModelQueueSetSlot);
  test.At(kCode.ActorDrawCallbackReturn);
  const auto draw = [&test](uint32_t index, uint32_t pass, uint32_t from) {
    test.State.r[0] = 0x08600000U;
    test.State.r[1] = pass;
    test.State.r[4] = index;
    test.State.r[6] = kArray;
    test.State.r[8] = 0xDEAD0000U;
    test.Call(kCode.CmbSubmitDrawHandle, from);
    test.Mesh();
    test.At(from);
  };
  draw(kIndex, 0U, kCode.CmbReturns[0]);
  draw(kIndex + 1U, 0U, kCode.CmbReturns[0]);
  draw(kIndex + 1U, 1U, kCode.CmbReturns[1]);
  const auto spans = test.Take();
  Check(spans.size() == 3U, "three models are not three parts");
  if (spans.size() != 3U) return;
  Check(spans[0].Attribution.Layer == Oot3dPicaCompositionLayer::OpaqueWorld &&
            spans[0].Attribution.NativeActorGeometry &&
            spans[0].Attribution.NativeActorIdentity == ((uint64_t{0x15U} << 32U) | kActor),
        "an actor's model is not its own");
  Check(spans[1].Attribution.Layer == Oot3dPicaCompositionLayer::OpaqueWorld &&
            !spans[1].Attribution.NativeActorGeometry,
        "the scene's model is an actor's");
  Check(spans[2].Attribution.Layer == Oot3dPicaCompositionLayer::TransparentWorld, "a transparent pass");
}

void TestAtmosphere() {
  for (const auto &scope : kCode.AtmosphereScopes) {
    Fixture test;
    test.Memory.Write16(0x08400000U + 0x1CU, 4U);
    test.State.r[0] = 0x08400000U;
    test.State.r[2] = 7U;
    test.Call(scope.Entry, scope.Return);
    test.Advance();
    test.At(scope.Return);
    const auto spans = test.Take();
    const uint32_t value = scope.Entry == kCode.ObjectKankyoDraw ? 4U : scope.Entry == kCode.ConfiguredModelPass ? 7U : 0U;
    Check(spans.size() == 1U && spans[0].Attribution.Layer == Oot3dPicaCompositionLayer::Atmosphere &&
              spans[0].Attribution.SourcePc == scope.Entry && spans[0].Attribution.NativeValue == value,
          "a part of the atmosphere is not marked");
  }
}

void TestSceneCode() {
  // EUR's save context, clock and night at this compilation's place.
  NativeA32Memory guest;
  Map(guest);
  guest.Write32(kOot3dKorSceneCode.SaveContextNight, 1U);
  guest.Write16(kOot3dKorSceneCode.EnvironmentClock, 0x4000U);
  constexpr Oot3dSceneCode eur{};
  Check(kOot3dKorSceneCode.SaveContextDayTime - kOot3dKorSaveContext == eur.SaveContextDayTime - 0x00587958U &&
            kOot3dKorSceneCode.SaveContextNight - kOot3dKorSaveContext == eur.SaveContextNight - 0x00587958U &&
            kOot3dKorSceneCode.SaveContextSceneLayer - kOot3dKorSaveContext == eur.SaveContextSceneLayer - 0x00587958U &&
            kOot3dKorSceneCode.EnvironmentClock - kOot3dKorSaveContext == eur.EnvironmentClock - 0x00587958U,
        "the save context is laid out as EUR's");
  // The matrix of the current view, looking from (1, 2, 3).
  constexpr std::array<float, 12> view{1, 0, 0, -1, 0, 1, 0, -2, 0, 0, 1, -3};
  constexpr std::array<float, 12> identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  for (uint32_t word = 0; word < 12U; ++word) {
    guest.Write32(kOot3dKorSceneCode.ViewMatrices[0] + word * 4U, std::bit_cast<uint32_t>(view[word]));
    guest.Write32(kOot3dKorSceneCode.ViewMatrices[1] + word * 4U, std::bit_cast<uint32_t>(identity[word]));
  }
  Check(NativeA32LightingProbe::CaptureWorldToView(guest, kOot3dKorSceneCode).has_value(), "the scene's view is not read");
}
} // namespace

int main() {
  TestHooks();
  TestInterface();
  TestWorld();
  TestAtmosphere();
  TestSceneCode();
  if (failures == 0) std::cout << "oot3d_kor_scene_code_tests passed\n";
  return failures == 0 ? 0 : 1;
}
