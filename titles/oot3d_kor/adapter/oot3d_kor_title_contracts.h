#pragma once

#include "oot3d_top_screen_gameplay_runtime.h"
#include "oot3d_top_screen_rain_adapter.h"
#include "oot3d_top_screen_reframed_file_select.h"
#include "triaevum_title_topscreen_hud.h"

#include <array>
#include <cstdint>

namespace Oot3dNativeGame {

// Ocarina of Time 3D KOR (CTR-P-AQEK, code.bin d3c92811...): code addresses its
// adapter uses. The Korean card is a later compilation of the game than EUR's:
// functions are ordered, scheduled and inlined differently, so no EUR address
// carries over. Each address was recovered from this binary and is checked at
// its use.

// Builds a 4x4 perspective frustum matrix: r0 = output matrix, s0..s5 =
// left, right, bottom, top, near, far (hard-float), stores -1 at [r0+0x38].
// The counterpart of EUR's 0x002FDE9C without its rotation argument, word for
// word MM3D's 0x00122FE8: a separate routine (0x00320514, r1 = pivot) rotates
// the matrix in place for the portrait LCD. Its only callers are the two eyes
// of the stereo camera (0x00320660, called from the game's draw 0x00102880;
// EUR 0x00300C58 and 0x00418B88). First instruction: vldr s6, [pc, #0x8c].
inline constexpr uint32_t kOot3dKorMtx44Frustum = 0x0031CF54U;
inline constexpr uint32_t kOot3dKorMtx44FrustumFirstWord = 0xED9F3A23U;

// gSaveContext, laid out as EUR's (0x00587958): the entrance at +0, the age at
// +4, the equipped items from +0x80, game_mode at +0x14E4. Read from a saved
// title (1) and file select (2); ordinary play is 0.
inline constexpr uint32_t kOot3dKorSaveContext = 0x00595FD0U;
inline constexpr uint32_t kOot3dKorGameMode = kOot3dKorSaveContext + 0x14E4U;
inline constexpr uint32_t kOot3dKorGameModePlay = 0U;
inline constexpr uint32_t kOot3dKorGameModeTitle = 1U;
inline constexpr uint32_t kOot3dKorGameModeFiles = 2U;

// What the lower screen is used for, each read from saved states of play with
// and without it. A page the player operates is open there (written through
// 0x003117EC): items, gear, map, save, and the file select.
inline constexpr uint32_t kOot3dKorMenuOpen = 0x0051081CU;
// The ocarina's page (12 while it is played, 0 otherwise), which has a flag of
// its own; the message window counts as shown behind it.
inline constexpr uint32_t kOot3dKorOcarinaPage = 0x005144E4U;
// The PlayState, and in it csCtx.state (EUR's offset): 0 outside a cutscene.
inline constexpr uint32_t kOot3dKorPlayStatePointer = 0x00510814U;
// What it plays (EUR's IsTopScreenVisionsMenu): 7 the hint movies, whose lists
// are its first two steps.
inline constexpr uint32_t kOot3dKorPlayScene = 0x100U;
inline constexpr uint8_t kOot3dKorPlaySceneVisions = 7U;
inline constexpr uint32_t kOot3dKorPlaySceneStep = 0x104U;
inline constexpr uint32_t kOot3dKorPlayVisionsLists = 1U;
inline constexpr uint32_t kOot3dKorPlayCutsceneState = 0x22A0U;
// The message window's text layer, and in it whether it is drawn: narration,
// dialogue and the descriptions the gear page shows.
inline constexpr uint32_t kOot3dKorMessageTextPointer = 0x005C92DCU;
inline constexpr uint32_t kOot3dKorMessageTextShown = 0x12CU;

// Where this compilation keeps what the TopScreen HUD reads. Each object was
// found from the code that uses it in both binaries and compared, field by
// field, in saved states of the same scenes: the layouts are EUR's.
inline constexpr std::array kOot3dKorTopScreenAddresses{
    // The Quest renderer and what it draws with; the minimap's owner.
    TopScreenGuestAddressRange{0x004FC648U, 0x90U, 0x00508A30U},
    TopScreenGuestAddressRange{0x004FDA6CU, 0x58U, 0x00509E90U},
    // The interface's root, then its pages: gear, file select, items, name
    // entry, map, songs, system.
    TopScreenGuestAddressRange{0x005043D4U, 0x40U, 0x00510808U},
    TopScreenGuestAddressRange{0x0050446CU, 0x40U, 0x005108E8U},
    // (Of the file select its state on: two words more come before it here.)
    TopScreenGuestAddressRange{0x00504FACU, 0x44U, 0x00511444U},
    TopScreenGuestAddressRange{0x005066F8U, 0xC0U, 0x00512BA0U},
    // Which age may use each item, and the Player's action for each.
    TopScreenGuestAddressRange{0x00506C58U, 0x3EU, 0x00513110U},
    TopScreenGuestAddressRange{0x004DBD9AU, 0x5AU, 0x004E42BEU},
    TopScreenGuestAddressRange{0x00506CB0U, 0x40U, 0x00513168U},
    TopScreenGuestAddressRange{0x005077F0U, 0x60U, 0x00513CB8U},
    TopScreenGuestAddressRange{0x005093E4U, 0x40U, 0x005144D0U},
    // Of the songs also the quads and their tables, which 16 more bytes of the
    // page's state come before; how many notes a song has, which, and its name;
    // the bits of the songs learned.
    TopScreenGuestAddressRange{0x0050944CU, 0xF94U, 0x00514548U},
    TopScreenGuestAddressRange{0x004D53C8U, 0xE8U, 0x004DD33CU},
    TopScreenGuestAddressRange{0x0053C9D4U, 0x04U, 0x0054A6F0U},
    TopScreenGuestAddressRange{0x0050A508U, 0x2CU, 0x00515608U},
    // Repeated input, the touch buttons (their mode at +0x34), the stylus.
    TopScreenGuestAddressRange{0x0050AF0CU, 0x28U, 0x00516020U},
    TopScreenGuestAddressRange{0x0050AF34U, 0x60U, 0x00516068U},
    TopScreenGuestAddressRange{0x0050BB38U, 0x40U, 0x00516C80U},
    TopScreenGuestAddressRange{0x0051B2F4U, 0x04U, 0x00527514U},
    // The upgrades' bit positions; their masks, the wallets' capacities and
    // the item slots.
    TopScreenGuestAddressRange{0x0053CB20U, 0x10U, 0x0054A828U},
    TopScreenGuestAddressRange{0x0053CBC4U, 0xE0U, 0x0054A8E0U},
    // The textures the renderer loads at boot; the file select's saves.
    TopScreenGuestAddressRange{0x0055B490U, 0x100U, 0x00569B08U},
    TopScreenGuestAddressRange{0x0055BE4CU, 0x40U, 0x0056A4C4U},
    TopScreenGuestAddressRange{0x0055BEA8U, 0x40U, 0x0056A520U},
    TopScreenGuestAddressRange{0x005655A0U, 0x04U, 0x00573C18U},
    // gSaveContext and the state behind it.
    TopScreenGuestAddressRange{0x00587958U, 0x1600U, kOot3dKorSaveContext},
};

// The code the HUD hooks: the same instructions as at EUR's addresses, each
// the start of a translated block. The touch points are the centres of the
// lower screen's own buttons in play: Navi's view and the ocarina on the left,
// the items I and II on the right, the pages' tabs at the bottom.
inline constexpr TitleTopScreenHud kOot3dKorTopScreenHud{
    .Addresses = kOot3dKorTopScreenAddresses,
    .QuestSubmitModels = 0x00115360U,
    .QuestMaterialized = 0x00115378U,
    .QuestDraw = 0x001154B0U,
    .MinimapPrepare = 0x0031A63CU,
    .MinimapPrepareReturn = 0x001087C4U,
    .MessageContext = 0x005C8D68U,
    .MessageContextInserted = 0x10U,
    .SongText = {.Allocate = 0x00301CACU,
                 .Create = 0x00312A2CU,
                 .Destroy = 0x00313B7CU,
                 .Free = 0x00301C68U,
                 .Update = 0x00108658U,
                 .LanguageOwner = 0U},
    .PlaySound = 0x0031C700U,
    .SoundGain = 0x00558B38U,
    .SoundReverb = 0x00558B3CU,
    // As the gear page changes what Link wears (0x0011E1A8..0x0011E1C8). The
    // Player has one word more than EUR's before the slot being used.
    .Actions = {.ChangeEquipment = 0x00306F70U,
                .PlayerSetEquipmentData = 0x00306E34U,
                .PlayerPlaySfx = 0x002CDC4CU,
                .PlayerUsedSlot = 0x29E8U,
                .PlayerUsesSlot = 0x29ECU},
    .SlotItem = 0x002C6BE8U,
    .Camera = {.Update = 0x002ED1C4U,
               .CheckWater = 0x002E28D4U,
               .UpdateInterface = 0x002E266CU,
               .BgCheckInfo = 0x00295C90U,
               .EntityLineTest = 0x002B8AA4U,
               .QuakeUpdate = 0x00159EE8U,
               .GetDataId = 0x0015D880U},
    .CameraDistance = 0x003AB86CU,
    .CameraDistanceStack = 0x2CU,
    .CameraDistanceFollow = 0x003AB888U,
    .CameraDistanceKeep = 0x003AB8B0U,
    .ViewAngle = 0x0015A8F4U,
    .ViewAngleRead = 0x0015A954U,
    .View = {28U, 28U},
    .Ocarina = {28U, 212U},
    .ItemZr = {292U, 28U},
    .ItemZl = {292U, 212U},
    .Items = {224U, 222U},
    .Gear = {96U, 222U},
    .Map = {160U, 222U}};

// The draw of the gameplay HUD's view (r0 = the PlayState; EUR 0x0042B9F4) and
// where its only call returns (EUR 0x003004E0), in the game's draw of the upper
// screen; and the command list's write cursor (EUR 0x0054CC4C).
inline constexpr uint32_t kOot3dKorGameplayHudDraw = kOot3dKorTopScreenHud.QuestDraw;
inline constexpr uint32_t kOot3dKorGameplayHudDrawReturn = 0x0031FD88U;
inline constexpr uint32_t kOot3dKorPicaCommandListCursor = 0x0055ACD0U;

// The interface's pages: 1 while one opens, 2 while it is used, 3 while it
// closes (EUR 0x0050672C, 0x00504484, 0x00506CE8, 0x0050A530); whether the
// ground behind them is left out (EUR 0x005043F4), and what the touch buttons
// are for (EUR 0x0050AF68; 0 with a page open).
inline constexpr uint32_t kOot3dKorItemsPage = 0x00512BD4U;
inline constexpr uint32_t kOot3dKorGearPage = 0x00510900U;
inline constexpr uint32_t kOot3dKorMapPage = 0x005131A0U;
inline constexpr uint32_t kOot3dKorSystemPage = 0x00515630U;
// And of a new file's name, during the file select (EUR 0x005077F4).
inline constexpr uint32_t kOot3dKorNamePage = 0x00513CD0U;
inline constexpr uint32_t kOot3dKorInterfaceGround = 0x00510828U;
inline constexpr uint32_t kOot3dKorTouchButtonsMode = 0x0051609CU;

// The game over: its part of the PlayState and its controller (EUR
// 0x005C588C), which part of the game over the first is in, 3 to 6 while it
// lasts, and what the second shows: 1 the words alone, more once it asks
// whether to save and to go on, 16 and 17 its lower screen turning black.
inline constexpr uint32_t kOot3dKorGameOverSequence = 0x318CU;
inline constexpr uint32_t kOot3dKorFade = 0x601CU;  // in the PlayState
inline constexpr uint32_t kOot3dKorGameOverController = 0x005CCDA4U;
inline constexpr uint32_t kOot3dKorGameOverStep = 0x08U;
inline constexpr uint8_t kOot3dKorGameOverAsks = 2U;
inline constexpr uint8_t kOot3dKorGameOverAsked = 16U;

// What holds the quads of the pages' own pictures, tabs and buttons (EUR
// 0x005066F8 + 0x24, 0x0050446C + 0x0C, 0x00506CB0 + 0x14 and 0x10, 0x0050A508
// + 0x08, as in RebindTopScreenVerifiedRuntimeGeometry): count, texture width
// and height, and at 0x14 the texture coordinates.
inline constexpr std::array<uint32_t, 5> kOot3dKorPageQuads{0x00512BC4U, 0x005108F4U, 0x0051317CU, 0x00513178U,
                                                            0x00515610U};
inline constexpr uint32_t kOot3dKorPageQuadsMaximum = 78U;

// The code the pages are drawn with on the upper screen, each the start of a
// translated block and compared with its EUR counterpart.
namespace Oot3dKorPageCode {
inline constexpr uint32_t kHudDraw = kOot3dKorGameplayHudDraw;
inline constexpr uint32_t kHudDrawReturn = kOot3dKorGameplayHudDrawReturn;
// The interface's own draw (EUR 0x0041EC50), called for the lower screen.
inline constexpr uint32_t kInterfaceDraw = 0x001088DCU;
// The last two draws of the upper screen: the message window (EUR 0x0042CBCC,
// r0 = the MessageContext) and what follows it (EUR 0x00300554).
inline constexpr uint32_t kMessageDraw = 0x001168B8U;
inline constexpr uint32_t kUpperDrawn = 0x0031FE00U;
// glViewport (EUR 0x002FEABC), and what sets up the interface's material: bind,
// projection, model, submit (EUR 0x0032471C, 0x003246EC, 0x003246BC,
// 0x002F9C74, with 0x005C58D8).
inline constexpr uint32_t kViewport = 0x0031DBE4U;
inline constexpr uint32_t kBindCommandList = 0x0031DBBCU;
inline constexpr uint32_t kUploadProjection = 0x0031DB7CU;
inline constexpr uint32_t kUploadModel = 0x0031DB38U;
inline constexpr uint32_t kSubmitMaterial = 0x003176D0U;
// The game over (r0 = its controller, r1 = the PlayState): its words on the
// upper screen (EUR 0x00427A3C) with where their only call returns, and what it
// asks on the lower one. Both begin with their screen's part of the fade to and
// from black (r0 = the fade; the upper one's, EUR 0x00441658).
inline constexpr uint32_t kGameOverWordsDraw = 0x00111738U;
inline constexpr uint32_t kGameOverWordsDrawReturn = 0x0031FDF4U;
inline constexpr uint32_t kGameOverChoicesDraw = 0x00106260U;
inline constexpr uint32_t kFadeDraw = 0x0012875CU;
inline constexpr uint32_t kInterfaceMaterial = 0x005CCDF0U;
} // namespace Oot3dKorPageCode

// The file select on the upper screen, drawn by the EUR profile's own code
// (TopScreenReframedFileSelect). The upper view's pass is EUR's 0x00300328: the
// same calls in the same order and the same stack frame. Its GlobalContext is
// in r11, the scene and the callbacks sit a little further, and the message is
// drawn inside the late overlay's viewport by the game itself, as it is there.
inline constexpr TopScreenReframedFileSelectCode kOot3dKorFileSelect{
    .SceneBlock = 0x0031FE38U,
    .AfterSceneReturn = 0x0031FD14U,
    .BoardsBlock = 0x0031FD70U,
    .PresentationBlock = 0x0031FD7CU,
    .TextBlock = 0x0031FDB0U,
    .LogoCall = 0x0031FDC4U,
    .MessageBackdropCall = 0U,
    .MessageDrawCall = 0U,
    .FinishCall = Oot3dKorPageCode::kUpperDrawn,
    .LeatherBlock = 0x00108A88U,
    .BoardReturn = 0x0011D4C4U,
    .SceneContinue = 0x0031FE44U,
    .PresentationContinue = kOot3dKorGameplayHudDrawReturn,
    .TextContinue = 0x0031FDC4U,
    .LogoContinue = 0x0031FDCCU,
    .FinishContinue = 0x0031FE0CU,
    .LeatherContinue = 0x00108AA4U,
    .GlViewport = Oot3dKorPageCode::kViewport,
    .SceneDraw = 0x0010C23CU,
    .PassStage3 = 0x0010C674U,
    .PresentationDraw = kOot3dKorGameplayHudDraw,
    .PassStage4 = 0x0010C67CU,
    .PassStage5 = 0x0010C66CU,
    .PauseUiDraw = Oot3dKorPageCode::kInterfaceDraw,
    .PauseOverlayDraw = 0x00108F5CU,
    .UpperViewReturn = 0x001034F4U,
    .ContextRegister = 11U,
    .SceneOffset = 0x184U,
    .CaptionCallback = 0x746CU,
    .InterfaceCallback = 0x7470U,
    .CaptionBlockSetsBase = false,
    .LeatherRegister = 5U,
    .BoardRegister = 6U,
    .BoardOffset = 0x38U,
    .BoardVtable = 0x004F431CU,
    .PicaCommandCursor = kOot3dKorPicaCommandListCursor,
    .PicaCommandEnd = kOot3dKorPicaCommandListCursor + 4U,
};

// COmoteUraSelector (EUR's 0x0050BB50, laid out the same), the choice between
// the game and its Master Quest, which the lower screen has during the title:
// its lane of the interface, its owner, and in that its phase and variant.
inline constexpr uint32_t kOot3dKorVersionChoice = 0x00516CB8U;
inline constexpr uint32_t kOot3dKorVersionChoicePhase = 0x04U;
inline constexpr uint32_t kOot3dKorVersionChoiceVariant = 0x06U;

// SingleScreen's quick put away, landing roll, roll dash and aiming reticle:
// each block and function read beside its EUR counterpart, each hook and return the start of a translated
// block. The structures and Link's 0x246 animations are EUR's (compared in
// saved states); the blocks keep their values in other registers.
inline constexpr TopScreenGameplayCode kOot3dKorGameplay{
    .QuickPutAwayDelay = 0x00474804U,
    .LandingRollSite = 0x001A5978U,
    .LandingRollWebSite = 0x00249E00U,
    .DashStateEntry = 0x003532C4U,
    .DashNaviSite = 0x001DA0A4U,
    .DashTurnSpeedSite = 0x003C2D6CU,
    .DashMoveSpeedSite = 0x003C2D2CU,
    .DashRollSpeedSite = 0x002BB158U,
    .LinkCsabQuery = 0x002CCDC4U,
    .ReticleEntry = 0x0015C9C8U,
    .ReticleScaleBlock = 0x0015D0C0U,
    .QuickPutAwayContinue = 0x00474808U,
    // The return other paths of the same function take, the same as the one
    // after the timer.
    .LandingRollContinue = 0x001A5890U,
    .LandingRollWebBreak = 0x00249E50U,
    .TurnSpeedNear = 0x003C2DACU,
    .TurnSpeedFar = 0x003C2D90U,
    .MoveSpeedReturn = 0x003C2D44U,
    .RollSpeedReturn = 0x002BB164U,
    .NaviInHat = 0x001DA0C0U,
    .ReticleScaleReturn = 0x0015D164U,
    .AnimationChange = 0x002F3EA4U,
    .MoveSpeedCall = 0x002AC7A8U,
    .RollSpeedCall = 0x002F31A0U,
    .DashBlockedQuery = 0x0031BE24U,
    .AnimationContextAdd = 0x002C96F8U,
    .AnimationDecodeFrame = 0x002B9884U,
    .AnimationInterpolate = 0x002C96D0U,
    .LineTest = 0x002B8AA4U,
    .ZarGetCmab = 0x002F2F30U,
    .MaterialAnimationInit = 0x002F2DB8U,
    .ReticleScaleCall = 0x00314310U,
    .PlayStatePointer = kOot3dKorPlayStatePointer,
    .SaveContext = kOot3dKorSaveContext,
    .LandingRollTable = 0x00548434U,
    .RollActionTable = 0x00548464U,
    .DashIdleObject = 0x00527514U,
    .SineTable = 0x004E79ACU,
    .LandingTimerRegister = 5U,
    .LandingPlayRegister = 11U,
    .LandingWebCopyRegister = 2U,
    .MoveInputRegister = 5U,
    .MoveTargetRegister = 8U,
    .MoveYawRegister = 7U,
    .MoveSpeedVfp = 17U,
    .CsabAnswerRegister = 2U,
    .ReticleRegister = 5U,
    .ReticleScaleRegister = 9U,
    .ReticleIndexRegister = 4U,
    .ReticleMinimumVfp = 21U,
    .ReticleMatrixStack = 0x08U,
    .ReticleScaleGlobal = 0U};

// And its 3D rain. This compilation has EUR's floor query (0x00358410) in its
// callers alone: the one that keeps the actor to itself (EUR 0x003586A4) finds
// the same floor.
inline constexpr TopScreenRainCode kOot3dKorRain{
    .WeatherBlock = 0x002FC778U,
    .WeatherReturn = 0x002FC788U,
    .WeatherDraw = 0x0014AD1CU,
    .WeatherStack = 0x1E0U,
    .Enqueue = 0x002E89ECU,
    .StreakReturn = 0x0014B0B4U,
    .SplashReturn = 0x0014B484U,
    .SplashGate = 0x0014B2C8U,
    .SplashLoop = 0x0014B2DCU,
    .SplashSkip = 0x0014B4B0U,
    .SplashViewRegister = 8U,
    .FloorQuery = 0x002C5470U,
    .FloorQueryFindsActor = false,
    .WaterQuery = 0x0029B934U,
    .AgeWord = kOot3dKorSaveContext + 4U};

} // namespace Oot3dNativeGame
