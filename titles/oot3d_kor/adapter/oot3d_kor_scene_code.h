// What the scene effects (shadows, ambient occlusion, reflections, global
// illumination, grass) read of Ocarina of Time 3D KOR: EUR's own observers
// with this code.bin's addresses. Each was found by aligning the two
// functions' code, and each code address is the start of a translated block.
#pragma once

#include "oot3d_kor_title_contracts.h"
#include "oot3d_native_pica_composition.h"

#include <array>
#include <cstdint>

namespace Oot3dNativeGame {

inline constexpr Oot3dSceneCode kOot3dKorSceneCode{
    .SaveContextDayTime = kOot3dKorSaveContext + 0x0CU,
    .SaveContextNight = kOot3dKorSaveContext + 0x10U,
    .SaveContextSceneLayer = kOot3dKorSaveContext + 0x14E8U,
    .EnvironmentClock = 0x00597578U,
    .ViewMatrices = {0x005BBED0U, 0x005BBF10U},
    .TimeStatePointer = 0x00527514U,
    .DrawbridgeFlameScale = 0x0051F370U,
    .FireflyLensDraw = 0x004145B0U,
    .DodongoBreatheFire = 0x0048B5ACU,
    .SimaFireJet = 0x0048F1D0U,
    .FireArrowCharge = 0x004A2728U,
    .FireArrowHit = 0x001BF914U,
    .LightRingDraw = 0x003D4170U,
};

// FileSelect_Update (EUR 0x0042F9A8), which play calls as well.
inline constexpr uint32_t kOot3dKorFileSelectUpdate = 0x00119674U;
// In the PlayState, as EUR's: the player's actor; in an actor, where it is
// and which way it faces.
inline constexpr uint32_t kOot3dKorPlayPlayer = 0x20ACU;
inline constexpr uint32_t kOot3dKorActorPosition = 0x28U;
inline constexpr uint32_t kOot3dKorActorYaw = 0xBEU;

namespace Oot3dKorSceneDraws {
using Scope = Oot3dNativePicaCompositionCode::Scope;

inline constexpr uint32_t kObjectKankyoDraw = 0x00407B48U;
inline constexpr uint32_t kActorDrawCallbackReturn = 0x002E9638U;
inline constexpr uint32_t kConfiguredModelPass = 0x002EE3C8U;
inline constexpr uint32_t kCommandListExecute = 0x002EE320U;

inline constexpr std::array<uint32_t, 10> kCmbReturns{0x00319438U, 0x00319450U, 0x00319528U, 0x00319540U, 0x0031DAE4U,
                                                      0x0031DAF0U, 0x004ADAA8U, 0x004ADAB4U, 0x004ADAD0U, 0x004ADADCU};
inline constexpr std::array<uint32_t, 3> kPrimitivePacketReturns{0x004AAF60U, 0x004AAF74U, 0x0013A66CU};

// In EUR's order. Those of its TopScreen profile are not among them: the
// adapter marks what it draws on the upper screen itself.
inline constexpr std::array kUiViews{
    Scope{kOot3dKorGameplayHudDraw, kOot3dKorGameplayHudDrawReturn},
    Scope{Oot3dKorPageCode::kInterfaceDraw, 0x001038CCU},
    Scope{0x00108F5CU, 0x001038D8U},
    Scope{0x0010F81CU, 0x001087ACU},
    Scope{0x0031F71CU, 0x001038C0U},
    Scope{0x001050ACU, 0x00103934U},
    Scope{0x0010C67CU, 0x0031FDCCU},
    // The hint movies' two callbacks.
    Scope{0x001548B4U, 0x0031FDC4U},
    Scope{0x00159520U, 0x001038ECU},
    // The message window's four.
    Scope{0x00116840U, 0x0031FDD8U},
    Scope{0x00113EC0U, 0x0031FDE4U},
    Scope{0x00111738U, 0x0031FDF4U},
    Scope{0x001168B8U, 0x0031FE00U},
};

inline constexpr std::array kAtmosphereScopes{
    Scope{kObjectKankyoDraw, kActorDrawCallbackReturn},
    Scope{kConfiguredModelPass, 0x002FC734U},
    Scope{kConfiguredModelPass, 0x002FC5F8U},
    Scope{kConfiguredModelPass, 0x00145254U},
    // The fade layers, the two overlays' models, precipitation, the two
    // projected overlays and the flat colours.
    Scope{0x0014B850U, 0x002FC614U},
    Scope{0x00143FA4U, 0x002FC620U},
    Scope{0x001478D0U, 0x002FC62CU},
    Scope{0x0014AD1CU, 0x002FC788U},
    Scope{0x00141160U, 0x002FC7E0U},
    Scope{0x00147858U, 0x002FC7E8U},
    Scope{0x002EE13CU, 0x002FC828U},
    Scope{0x002EE13CU, 0x002FC850U},
    // The environment's queue, of all the ones this executes.
    Scope{kCommandListExecute, 0x002FC648U},
    Scope{0x004AABA0U, 0x004AB230U},
};
} // namespace Oot3dKorSceneDraws

inline constexpr Oot3dNativePicaCompositionCode kOot3dKorPicaComposition{
    .CommandListCursor = kOot3dKorPicaCommandListCursor,
    .ActorDestroy = 0x002E984CU,
    .ActorInit = 0x00148EA0U,
    .ActorDraw = 0x002E92A0U,
    .ActorDrawCallbackReturn = Oot3dKorSceneDraws::kActorDrawCallbackReturn,
    .GameplayDraw = 0x002FC0A0U,
    .ModelQueueSubmit = 0x002DD7E8U,
    .ModelQueueSetSlot = 0x00305304U,
    .ProjectedShadowReturns = {0x00342708U, 0x002867A8U, 0x00286B6CU},
    .CmbSubmitDrawHandle = 0x00305128U,
    .CmbReturns = Oot3dKorSceneDraws::kCmbReturns,
    .CmbReturnsWithoutArray = {0x0031DAE4U, 0x0031DAF0U},
    // This compilation keeps the array in r6, where EUR's has it in r8.
    .ModelArrayRegister = 6U,
    .MeshPacketSubmit = 0x0014E308U,
    .PrimitivePacketBuilder = 0x002F28D8U,
    .PrimitivePacketReturns = Oot3dKorSceneDraws::kPrimitivePacketReturns,
    .UiViews = Oot3dKorSceneDraws::kUiViews,
    .AtmosphereScopes = Oot3dKorSceneDraws::kAtmosphereScopes,
    .ObjectKankyoDraw = Oot3dKorSceneDraws::kObjectKankyoDraw,
    .ConfiguredModelPass = Oot3dKorSceneDraws::kConfiguredModelPass,
    .CommandListExecute = Oot3dKorSceneDraws::kCommandListExecute,
    .Lighting = {
        // Here the accepted light is in r5 and its record in r4.
        .PointAccepted = 0x00385AACU,
        .PointSourceRegister = 5U,
        .PointRecordRegister = 4U,
        .DirectionalAccepted = 0x003C4E94U,
        .DirectionalSourceRegister = 1U,
        .DirectionalRecordRegister = 2U,
        .LightsReset = 0x002DE03CU,
        .LightsAllocate = 0x002EE384U,
        .BindLights = 0x002E1ED8U,
        .BindAmbient = 0x002EAE68U,
        .StateCopy = 0x002ADFA8U,
        .SetLightColors = 0x00314404U,
        .SetLightDirection = 0x003143E0U,
        .BoundDirectionReturn = 0x002E21ACU,
        .Scene = kOot3dKorSceneCode,
    },
};

} // namespace Oot3dNativeGame
