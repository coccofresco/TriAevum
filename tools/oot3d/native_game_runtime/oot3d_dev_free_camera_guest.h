#pragma once

// DevFreeCamera's guest side in OoT3D: Camera_Update(out, camera) answered
// with the free view for the main camera (no Link follow, no collision). The
// camera and PlayState layouts are the game's in every region.

#include "oot3d_dev_free_camera.h"
#include "recomp/a32_runtime.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>

namespace Oot3dNativeGame {

// True when the view was written: the caller returns `out` to the function's
// caller. False for another camera, or while the free camera is off.
[[nodiscard]] inline bool ApplyOot3dFreeCameraView(DevFreeCamera &freeCamera,
                                                   oot3d::recomp::a32::MemoryBus &memory, uint32_t out,
                                                   uint32_t camera) {
  if (!freeCamera.Active()) return false;
  const auto readVec = [&](uint32_t address, std::array<float, 3> &value) {
    for (uint32_t axis = 0; axis < 3U; ++axis) {
      uint32_t bits = 0U;
      if (!memory.Read32(address + axis * 4U, &bits)) return false;
      value[axis] = std::bit_cast<float>(bits);
    }
    return true;
  };
  const auto writeVec = [&](uint32_t address, const std::array<float, 3> &value) {
    for (uint32_t axis = 0; axis < 3U; ++axis)
      if (!memory.Write32(address + axis * 4U, std::bit_cast<uint32_t>(value[axis]))) return false;
    return true;
  };
  uint32_t play = 0U;
  std::array<float, 3> gameEye{}, gameAt{};
  // Camera +0xD4 is its PlayState; the main camera is PlayState +0x364.
  if (!memory.Read32(camera + 0xD4U, &play) || play == 0U || camera != play + 0x364U ||
      !readVec(camera + 0x8CU, gameEye) || !readVec(camera + 0x80U, gameAt))
    return false;
  const auto view = freeCamera.ResolveView(gameEye, gameAt);
  // Camera at/eye (+0x80/+0x8C/+0xA4) and the PlayState view (eye +0x1B8,
  // at +0x1C4, up +0x1D0), as the TopScreen camera writes.
  const bool written =
      view && writeVec(camera + 0x80U, view->At) && writeVec(camera + 0x8CU, view->Eye) &&
      writeVec(camera + 0xA4U, view->Eye) && writeVec(play + 0x1C4U, view->At) &&
      writeVec(play + 0x1B8U, view->Eye) && writeVec(play + 0x1D0U, {0.0F, 1.0F, 0.0F}) &&
      memory.Write16(out, static_cast<uint16_t>(view->Pitch)) &&
      memory.Write16(out + 2U, static_cast<uint16_t>(view->Yaw)) && memory.Write16(out + 4U, 0U);
  if (written && freeCamera.AppliedCount() == 1U)
    std::fprintf(stderr, "TRIAEVUM_DEV_FREECAM applied camera=0x%08X eye=%.1f,%.1f,%.1f\n", camera, view->Eye[0],
                 view->Eye[1], view->Eye[2]);
  return written;
}

} // namespace Oot3dNativeGame
