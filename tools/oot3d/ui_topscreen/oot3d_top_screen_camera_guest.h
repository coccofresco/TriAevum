#pragma once

#include "oot3d_top_screen_camera.h"

#include <cstdint>
#include <string>

namespace Oot3dNativeGame {

class NativeA32Memory;

enum class TopScreenCameraGuestPhase : std::uint8_t {
  Idle,
  Water,
  Interface,
  Collision,
  FloorCheck,
  Quake,
  CameraData,
};

struct TopScreenFreeCameraGuestRuntime {
  TopScreenFreeCameraState Camera;
  TopScreenFreeCameraOwnershipInput LastOwnershipInput;
  std::uint32_t LastOwnershipBlockers = TopScreenFreeCameraBlockerNone;
  TopScreenCameraGuestPhase Phase = TopScreenCameraGuestPhase::Idle;
  std::uint16_t DistortionPhase = 0;
  std::uint32_t OutAddress = 0;
  std::uint32_t CameraAddress = 0;
  std::uint32_t GlobalContextAddress = 0;
  std::uint32_t PlayerAddress = 0;
  std::uint32_t OriginalStackAddress = 0;
  std::uint32_t ScratchAddress = 0;
  std::int16_t RightStickX = 0;
  std::int16_t RightStickY = 0;
  bool RelativeInput = false;
};

bool BeginTopScreenFreeCameraGuestUpdate(
    NativeA32Memory &memory, std::uint32_t outAddress,
    std::uint32_t cameraAddress, std::uint32_t stackAddress,
    std::int16_t rightStickX, std::int16_t rightStickY,
    bool relativeInput,
    TopScreenFreeCameraGuestRuntime *runtime, bool *active,
    std::string *error = nullptr);

bool ApplyTopScreenFreeCameraEnvironment(
    NativeA32Memory &memory, TopScreenFreeCameraGuestRuntime *runtime,
    std::string *error = nullptr);
bool PrepareTopScreenFreeCameraCollision(
    NativeA32Memory &memory, TopScreenFreeCameraGuestRuntime *runtime,
    std::string *error = nullptr);
// Camera_BGCheckInfo skips polygons flagged as ignored by the camera, which
// the native camera never puts below (the Forest Temple's grass floors, issue
// #106). The free camera then tests the at-eye line against floors with the
// entity flags, BgCheck_EntityLineTest1, and keeps the eye above a floor hit.
bool PrepareTopScreenFreeCameraFloorCheck(
    NativeA32Memory &memory, TopScreenFreeCameraGuestRuntime *runtime,
    std::string *error = nullptr);
bool ApplyTopScreenFreeCameraFloorCheck(
    NativeA32Memory &memory, TopScreenFreeCameraGuestRuntime *runtime,
    bool floorHit, std::string *error = nullptr);
bool CommitTopScreenFreeCameraCollision(
    NativeA32Memory &memory, TopScreenFreeCameraGuestRuntime *runtime,
    std::string *error = nullptr);
bool ApplyTopScreenFreeCameraQuake(
    NativeA32Memory &memory, TopScreenFreeCameraGuestRuntime *runtime,
    bool quakeActive, std::string *error = nullptr);
bool ApplyTopScreenFreeCameraData(
    NativeA32Memory &memory, TopScreenFreeCameraGuestRuntime *runtime,
    std::int16_t cameraDataIndex, std::string *error = nullptr);

void ResetTopScreenFreeCameraGuestUpdate(
    TopScreenFreeCameraGuestRuntime *runtime) noexcept;

inline constexpr std::uint32_t kTopScreenCameraFloorResultOffset = 0x88U;

// Camera_Update, which the free camera stands in for, and the game's functions
// it calls, as EUR has them.
struct TopScreenCameraCode {
  std::uint32_t Update = 0x002D84C4U;
  std::uint32_t CheckWater = 0x002D06A0U;
  std::uint32_t UpdateInterface = 0x00330D84U;
  std::uint32_t BgCheckInfo = 0x003553FCU;
  std::uint32_t EntityLineTest = 0x00369F9CU;
  std::uint32_t QuakeUpdate = 0x004787E8U;
  std::uint32_t GetDataId = 0x0047BFF8U;
};

} // namespace Oot3dNativeGame
