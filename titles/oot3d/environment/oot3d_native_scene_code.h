// Where the scene capture finds OoT3D's scene state: the clock and the scene
// layer of the save context, the matrices of the current view, and the actor
// functions whose address tells what an actor is doing. The offsets inside
// PlayState and the actors are the same in every OoT3D code.bin; these
// addresses are not. The defaults are EUR revision 0.
#pragma once

#include <array>
#include <cstdint>

namespace Oot3dNativeGame {

struct Oot3dSceneCode {
  // gSaveContext + 0x0C, + 0x10 and + 0x14E8.
  uint32_t SaveContextDayTime = 0x00587964U;
  uint32_t SaveContextNight = 0x00587968U;
  uint32_t SaveContextSceneLayer = 0x00588E40U;
  // The clock the light setting lookup consumes.
  uint32_t EnvironmentClock = 0x00588F00U;
  // World to view, and the post-view matrix behind it.
  std::array<uint32_t, 2> ViewMatrices{0x005B5018U, 0x005B5058U};
  // The time state's pointer; its frame divisor is at + 0x110.
  uint32_t TimeStatePointer = 0x0051B2F4U;
  // Hyrule Field's drawbridge: the scale of its two torch flames.
  uint32_t DrawbridgeFlameScale = 0x005135B4U;
  // En_Firefly's draw that needs the lens, En_Dodongo's fire breath,
  // Bg_Hidan_Sima's fire jet, Arrow_Fire's charge and hit, and the draw of
  // Demo_Effect's light rings.
  uint32_t FireflyLensDraw = 0x002A3F04U;
  uint32_t DodongoBreatheFire = 0x003DC074U;
  uint32_t SimaFireJet = 0x003DFD44U;
  uint32_t FireArrowCharge = 0x003F2F1CU;
  uint32_t FireArrowHit = 0x0010ECE4U;
  uint32_t LightRingDraw = 0x00262D34U;
};

inline constexpr Oot3dSceneCode kOot3dEurSceneCode{};

} // namespace Oot3dNativeGame
