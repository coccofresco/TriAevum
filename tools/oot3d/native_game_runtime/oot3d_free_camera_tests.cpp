// Photo mode's free camera in OoT3D's Camera_Update: the main camera alone
// takes the view, written where the game reads its camera and its PlayState's
// view, and nothing is written while it is off.
#include "oot3d_dev_free_camera_guest.h"
#include "oot3d_native_a32_memory.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace Oot3dNativeGame;

namespace {
int failures = 0;
void Check(bool value, const char *message) {
  if (value) return;
  std::cerr << "oot3d_free_camera_tests: " << message << '\n';
  ++failures;
}

constexpr uint32_t kPage = 0x08100000U, kPageSize = 0x1000U;
constexpr uint32_t kPlay = kPage + 0x100U;
constexpr uint32_t kCamera = kPlay + 0x364U;
constexpr uint32_t kOther = kCamera + 0x1B8U;
constexpr uint32_t kOut = kPage + 0xF00U;

struct Fixture {
  NativeA32Memory Memory;
  DevFreeCamera Camera;

  Fixture() {
    std::string error;
    Check(Memory.MapRegion({"free-camera-test", kPage, kPageSize, true, false, {}}, &error), "a page is not mapped");
    for (const uint32_t camera : {kCamera, kOther}) {
      Memory.Write32(camera + 0xD4U, kPlay);
      Put(camera + 0x80U, {0.0F, 50.0F, 100.0F});  // at
      Put(camera + 0x8CU, {0.0F, 50.0F, 0.0F});    // eye
    }
  }
  void Put(uint32_t address, const std::array<float, 3> &value) {
    for (uint32_t axis = 0; axis < 3U; ++axis) Memory.Write32(address + axis * 4U, std::bit_cast<uint32_t>(value[axis]));
  }
  std::array<float, 3> Get(uint32_t address) {
    std::array<float, 3> value{};
    for (uint32_t axis = 0; axis < 3U; ++axis) {
      uint32_t bits = 0;
      Check(Memory.Read32(address + axis * 4U, &bits), "a vector is not readable");
      value[axis] = std::bit_cast<float>(bits);
    }
    return value;
  }
  std::vector<uint8_t> Bytes() {
    std::vector<uint8_t> bytes(kPageSize);
    Check(Memory.ReadBytes(kPage, bytes), "the page is not readable");
    return bytes;
  }
};

bool Near(const std::array<float, 3> &a, const std::array<float, 3> &b) {
  for (size_t axis = 0; axis < 3; ++axis)
    if (std::abs(a[axis] - b[axis]) > 0.01F) return false;
  return true;
}
} // namespace

int main() {
  Fixture game;
  const auto before = game.Bytes();
  Check(!ApplyOot3dFreeCameraView(game.Camera, game.Memory, kOut, kCamera) && game.Bytes() == before,
        "the camera is replaced while it is off");
  game.Camera.SetActive(true);
  Check(!ApplyOot3dFreeCameraView(game.Camera, game.Memory, kOut, kOther) && game.Bytes() == before,
        "a camera other than the main one is replaced");
  // It starts from the game's own view.
  Check(ApplyOot3dFreeCameraView(game.Camera, game.Memory, kOut, kCamera) && game.Camera.AppliedCount() == 1U,
        "the main camera is not replaced");
  Check(Near(game.Get(kCamera + 0x8CU), {0.0F, 50.0F, 0.0F}) && Near(game.Get(kPlay + 0x1B8U), {0.0F, 50.0F, 0.0F}) &&
            Near(game.Get(kPlay + 0x1C4U), {0.0F, 50.0F, 100.0F}) && Near(game.Get(kPlay + 0x1D0U), {0.0F, 1.0F, 0.0F}),
        "the free view does not start from the game's");
  // Then where it is moved: turned to +X, 10 units forward.
  game.Camera.SetPose({10.0F, 60.0F, 20.0F}, 90.0F, 0.0F);
  Check(ApplyOot3dFreeCameraView(game.Camera, game.Memory, kOut, kCamera), "the posed view is not applied");
  for (const uint32_t eye : {kCamera + 0x8CU, kCamera + 0xA4U, kPlay + 0x1B8U})
    Check(Near(game.Get(eye), {10.0F, 60.0F, 20.0F}), "an eye is not the free view's");
  for (const uint32_t at : {kCamera + 0x80U, kPlay + 0x1C4U})
    Check(Near(game.Get(at), {110.0F, 60.0F, 20.0F}), "a look-at point is not the free view's");
  uint16_t pitch = 1, yaw = 0, roll = 1;
  Check(game.Memory.Read16(kOut, &pitch) && game.Memory.Read16(kOut + 2U, &yaw) &&
            game.Memory.Read16(kOut + 4U, &roll) && pitch == 0U && yaw == 0x4000U && roll == 0U,
        "the angles returned to the caller are not the free view's");
  if (failures == 0) std::cout << "oot3d_free_camera_tests passed\n";
  return failures == 0 ? 0 : 1;
}
