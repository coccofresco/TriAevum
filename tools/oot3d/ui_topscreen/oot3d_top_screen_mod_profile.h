#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oot3d_top_screen_config.h"
#include "three_ds_touch_anchors.h"
#include "oot3d_top_screen_projection_state.h"
#include "oot3d_ui/ui_hud_content.h"
#include "oot3d_ui/ui_primitives.h"

namespace Oot3dNativeGame {

class NativeA32Memory;

enum class Oot3dUiProfile : std::uint8_t {
  Oot3d,
  TopScreen,
};

const char *Oot3dUiProfileName(Oot3dUiProfile profile) noexcept;
bool ParseOot3dUiProfile(std::string_view value,
                         Oot3dUiProfile *profile) noexcept;

// Frontend menus keep their native mechanics and render data. Profile policy
// only decides which native surface owns the one-screen presentation.
// The unchanged OoT3D profile needs the complete lower-screen frontend
// presented on a single-screen host. TopScreen owns its relocated frontend
// directly and must never receive a cloned lower framebuffer.
bool ShouldPresentNativeBottomFrontend(
    Oot3dUiProfile profile, bool nativePresentationActive) noexcept;

// TopScreen retains native frontend renderers on the upper target but removes
// the lower-screen clear and CommonBackground00 backdrop so the existing upper
// sky remains visible.
bool ShouldSuppressTopScreenFrontendBackdrop(
    Oot3dUiProfile profile, bool nativePresentationActive) noexcept;

struct TopScreenLayoutPatch {
  std::uint32_t Address = 0;
  std::array<std::uint32_t, 2> Expected{};
  std::array<std::uint32_t, 2> Replacement{};
  std::uint8_t WordCount = 0;
  std::string_view Semantic;
};

struct TopScreenLayoutApplyStats {
  std::uint32_t ContractsChecked = 0;
  std::uint32_t WordsChecked = 0;
  std::uint32_t WordsChanged = 0;
  std::uint32_t WordsWritten = 0;
};

// These are only scalar contracts whose owners are known from the recovered
// OoT3D code inventory. The IPS and its injected ARM payload are never loaded.
std::span<const TopScreenLayoutPatch> TopScreenVerifiedLayoutPatches() noexcept;

bool ApplyTopScreenVerifiedLayout(NativeA32Memory &memory,
                                  TopScreenLayoutApplyStats *stats = nullptr,
                                  std::string *error = nullptr);

struct TopScreenRuntimeQuadStreamContract {
  std::uint32_t OwnerAddress = 0;
  std::uint16_t RenderBufferPointerOffset = 0;
  std::uint16_t RectOriginOffset = 0;
  std::uint16_t RectExtentOffset = 0;
  std::uint16_t TextureOriginOffset = 0;
  std::uint16_t TextureExtentOffset = 0;
  std::uint16_t QuadCount = 0;
  std::string_view Semantic;
};

struct TopScreenRuntimeGeometryApplyStats {
  std::uint32_t ContractsChecked = 0;
  std::uint32_t StreamsRebound = 0;
  std::uint32_t StreamsNotInitialized = 0;
  std::uint32_t QuadsRebound = 0;
  std::uint32_t WordsWritten = 0;
};

// Pause-page constructors copy their scalar geometry tables into heap-backed
// render streams once. A savestate captured before selecting TopScreen already
// contains those streams, so rebuild their base positions and texcoords from
// the verified tables without touching per-frame offsets or depth. Also
// restore the Gear texture stages' verified nearest filters; WordsWritten
// includes those sampler words.
std::span<const TopScreenRuntimeQuadStreamContract>
TopScreenVerifiedRuntimeQuadStreams() noexcept;

bool RebindTopScreenVerifiedRuntimeGeometry(
    NativeA32Memory &memory,
    TopScreenRuntimeGeometryApplyStats *stats = nullptr,
    std::string *error = nullptr);

struct TopScreenItemLaneQuery {
  bool NativeResult = false;
  bool ExtendedButtonHeld = false;
  bool CompatibilityModeActive = false;
  std::uint32_t SuppressionFlags = 0;
  std::uint32_t SuppressionMask = 0;
};

enum class TopScreenItemQuery : std::uint8_t {
  ItemIPressed,
  ItemIIPressed,
  ItemIHeld,
  ItemIIHeld,
};

struct TopScreenExtendedInputFrame {
  bool ZrPressed = false;
  bool ZlPressed = false;
  bool ZrHeld = false;
  bool ZlHeld = false;
  bool DpadLeftHeld = false;
  bool DpadRightHeld = false;
  bool XPressed = false;
  bool YPressed = false;
  bool XHeld = false;
  bool YHeld = false;
  bool RestorationLayout = false;
  // The mapped consumer owns equipment changes; do not also synthesize
  // held D-pad input as repeated native item-slot presses.
  bool GameplayDpadActionsOwned = false;
  bool DpadLeftPressed = false;
  bool DpadRightPressed = false;
  bool DpadUpHeld = false;
  bool DpadUpPressed = false;
};

bool HasTopScreenItemQueryOverrideInput(
    const TopScreenExtendedInputFrame &input) noexcept;
bool HasTopScreenSlotItemOverrideInput(
    const TopScreenExtendedInputFrame &input) noexcept;

struct TopScreenItemQueryState {
  std::array<bool, 4> NativeResults{};
  std::array<bool, 4> CompatibilityOverrides{};
  TopScreenExtendedInputFrame Input;
  std::uint32_t SuppressionFlags = 0;
};

std::array<bool, 4> BuildTopScreenItemCompatibilityOverrides(
    const TopScreenExtendedInputFrame &input, std::uint8_t itemISlotIdentity,
    std::uint8_t itemIISlotIdentity) noexcept;

struct TopScreenItemQueryContract {
  TopScreenItemQuery Query = TopScreenItemQuery::ItemIPressed;
  std::uint32_t OriginalEntry = 0;
  std::uint32_t NativeFieldOffset = 0;
  std::uint32_t SuppressionMask = 0;
  std::string_view Semantic;
};

// Contracts recovered from the four original GlobalActionState getters
// replaced by the EUR mod.
std::span<const TopScreenItemQueryContract>
TopScreenVerifiedItemQueryContracts() noexcept;

bool ResolveTopScreenItemQuery(TopScreenItemQuery query,
                               const TopScreenItemQueryState &state) noexcept;

struct TopScreenSlotItemQuery {
  std::uint8_t Slot = 0;
  std::uint8_t NativeItemId = 0xFFU;
  bool ItemICompatibilityOverride = false;
  bool ItemIICompatibilityOverride = false;
  bool NativeSpecialStateActive = false;
};

// Source-level delta applied by the mod's replacement for
// GlobalActionState_GetSlotItemId. All ordinary slot resolution remains native.
std::uint8_t
ResolveTopScreenSlotItemId(const TopScreenSlotItemQuery &query) noexcept;

struct TopScreenVec2 {
  float X = 0.0F;
  float Y = 0.0F;
};

struct TopScreenHealthGeometry {
  std::array<TopScreenVec2, 20> Positions{};
  std::array<TopScreenVec2, 20> Sizes{};
  std::array<TopScreenVec2, 20> AtlasOrigins{};
  std::array<TopScreenVec2, 20> AtlasSizes{};
  std::uint8_t PulseHeart = 0;
  float PulseExpansion = 0.0F;
};

// Exact geometry math recovered from the mod's health builder at 0x005C7E88.
TopScreenHealthGeometry
BuildTopScreenHealthGeometry(std::uint16_t health, std::uint16_t healthCapacity,
                             bool alternateAtlasRow,
                             std::uint8_t pulsePhase) noexcept;

struct TopScreenMagicMeterGeometry {
  bool Visible = false;
  std::array<TopScreenVec2, 4> Positions{};
  std::array<TopScreenVec2, 4> Sizes{};
  std::array<TopScreenVec2, 4> AtlasOrigins{};
  std::array<TopScreenVec2, 4> AtlasSizes{};
};

struct TopScreenTouchClusterGeometry {
  std::array<TopScreenVec2, 6> Positions{};
  std::array<TopScreenVec2, 6> Sizes{};
  std::array<TopScreenVec2, 6> AtlasOrigins{};
  std::array<TopScreenVec2, 6> AtlasSizes{};
  std::array<float, 6> Alpha{};
};

struct TopScreenTouchDynamicState {
  std::array<float, 4> VerticalOffsets{};
  float Alpha = 0.0F;
};

struct TopScreenHudCompositorGate {
  bool Draw = false;
};

// Exact native-state gate shared by payload draw paths 0x005CBF40 and
// 0x005CC1A8. It excludes pause-page owners and player states that already own
// the underlying native controls.
bool ReadTopScreenHudCompositorGate(NativeA32Memory &memory,
                                    TopScreenHudCompositorGate *gate,
                                    std::string *error = nullptr);

// Native Gameplay_InCsMode (0x0037577C) for a live play state and player.
bool ReadTopScreenGameplayInCutsceneMode(NativeA32Memory &memory, std::uint32_t playState,
                                         std::uint32_t player, bool *cutscene,
                                         std::string *error = nullptr);

// SingleScreen 3.0 replaces PauseQuestPage_Draw (0x0042B9F4) with 0x005C91D0,
// which draws nothing while a pause owner (Items/Gear, Map, pause camera,
// System) is active or while the runtime scene latch holds with native byte
// 0x005C3F71 set: no page title and no Quest overlay over the paused scene.
// `runtimeSceneLatch` is 0x005C8E0C's latch (TopScreenTouchCoordinateRoute).
bool ReadTopScreenQuestPageDrawSuppressed(NativeA32Memory &memory,
                                          bool runtimeSceneLatch, bool *suppressed,
                                          std::string *error = nullptr);

struct TopScreenNativeTouchQuad28LayoutStats {
  bool Eligible = false;
  bool Transformed = false;
  std::uint32_t RendererAddress = 0;
  float LowerEdge = 0.0F;
  float UpperEdge = 0.0F;
};

// Exact transform of the native Navi/view eye quad performed by payload
// 0x005C9940 before the PauseTouchButtons submit. Quad 28 is identified by its
// native menu_top_parts00 atlas rectangle (128, 0, 48, 48); it is independent
// of the gameplay minimap renderer.
bool ApplyTopScreenNativeTouchQuad28Layout(
    NativeA32Memory &memory,
    TopScreenNativeTouchQuad28LayoutStats *stats = nullptr,
    std::string *error = nullptr);

// Reads the live button depression and visibility values used by the native
// PauseTouchButton renderer. Extended ZL/ZR state is supplied by the host HID
// path because those buttons do not exist in the original OoT3D HID frame.
bool ReadTopScreenTouchDynamicState(
    NativeA32Memory &memory, const TopScreenExtendedInputFrame &extendedInput,
    TopScreenTouchDynamicState *state, std::string *error = nullptr);

struct TopScreenPauseEdgeGeometry {
  std::array<TopScreenVec2, 2> Positions{};
  std::array<TopScreenVec2, 2> Sizes{};
  std::array<TopScreenVec2, 2> AtlasOrigins{};
  std::array<TopScreenVec2, 2> AtlasSizes{};
  float RgbScale = 1.0F;
};

// Exact two-quad geometry and color math from payload producer 0x005CD1E0.
// The caller supplies values owned by its recovered route/controller.
// `itemsActive` (word 0x0050672C): 2.1.1 0x005D0494 gives the right quad no
// width, because the widened Items page covers that side. Dungeon Map skips
// both edges at 0x005D3A6C..0x005D3A74; keep a zero-width presentation so
// page-redraw hints remain enabled and the fallback edges cannot reappear.
TopScreenPauseEdgeGeometry BuildTopScreenPauseEdgeGeometry(
    bool hasScene, std::uint8_t sceneMode, std::uint32_t runtimeMode,
    std::uint8_t sceneFade, std::int32_t transitionStep, float nativeVisibility,
    float globalColorScale, bool itemsActive = false,
    bool dungeonMapActive = false) noexcept;

// The ordinary gameplay producer at payload 0x005C9940 reuses the native
// PauseTouchButton renderer. These are its exact six primary quads; the first
// four retain their independently animated native vertical offsets.
TopScreenTouchClusterGeometry BuildTopScreenTouchClusterGeometry(
    const std::array<float, 4> &nativeVerticalOffsets,
    float nativeAlpha,
    TopScreenHudLayout layout = TopScreenHudLayout::Normal) noexcept;

// Exact four-quad magic meter generated at payload 0x005C8244. The typed
// content fields map to the original SaveContext +0x4E/+0x50/+0x47 inputs.
TopScreenMagicMeterGeometry
BuildTopScreenMagicMeterGeometry(const oot3d::ui::UiHudMagicContent &magic,
                                 std::uint16_t healthCapacity) noexcept;

std::size_t AppendTopScreenHealthPresentation(
    const oot3d::ui::UiHudContentSnapshot &content,
    const oot3d::ui::UiTextureIdentity &pauseTopPage, std::uint8_t pulsePhase,
    std::vector<oot3d::ui::UiPrimitive> &output);

std::size_t AppendTopScreenMagicMeterPresentation(
    const TopScreenMagicMeterGeometry &geometry,
    const oot3d::ui::UiTextureIdentity &pauseTopPage,
    std::vector<oot3d::ui::UiPrimitive> &output);

// Draws from the SingleScreen 3.0 UI atlas (custom_ui01, 512x256).
std::size_t AppendTopScreenTouchClusterPresentation(
    const TopScreenTouchClusterGeometry &geometry,
    const oot3d::ui::UiTextureIdentity &uiAtlas,
    std::vector<oot3d::ui::UiPrimitive> &output);

std::size_t AppendTopScreenPauseEdgePresentation(
    const TopScreenPauseEdgeGeometry &geometry,
    const oot3d::ui::UiTextureIdentity &itemPage,
    std::vector<oot3d::ui::UiPrimitive> &output);

// SingleScreen 3.0 L/R tab hints (0x005D4A0C), drawn after the redrawn page.
// Items, Gear or Map must be open (not System); held L/R (0x005655A0 bits
// 0x200/0x100) dims only its glyph to RGB 0.55.
struct TopScreenTabHintInputs {
  bool PageOpen = false;
  bool LeftHeld = false;
  bool RightHeld = false;
};
bool ReadTopScreenTabHintInputs(NativeA32Memory &memory, TopScreenTabHintInputs *inputs);
// Two backing quads, then glyphs: custom_ui01 (512x256), rects 20/21 at
// 0x0060A568. The 400x240 top-screen domain adds the page's 40-pixel offset.
std::size_t AppendTopScreenTabHintPresentation(
    const TopScreenTabHintInputs &inputs, const oot3d::ui::UiTextureIdentity &uiAtlas,
    std::vector<oot3d::ui::UiPrimitive> &output);

struct TopScreenTexturedQuad {
  bool Visible = false;
  TopScreenVec2 Position{};
  TopScreenVec2 Size{};
  TopScreenVec2 AtlasOrigin{};
  TopScreenVec2 AtlasSize{};
  oot3d::ui::UiColor Color{};
};

struct TopScreenFileSelectStripGeometry {
  bool Active = false;
  TopScreenTexturedQuad Quad{};
};

// Exact visible quad from payload 0x005CD64C. Its second allocated quad has
// zero extent and is intentionally not emitted.
TopScreenFileSelectStripGeometry
BuildTopScreenFileSelectStripGeometry(bool active) noexcept;

bool ReadTopScreenFileSelectStripActive(NativeA32Memory &memory, bool *active,
                                        std::string *error = nullptr);

std::size_t AppendTopScreenFileSelectStripPresentation(
    const TopScreenFileSelectStripGeometry &geometry,
    const oot3d::ui::UiTextureIdentity &fileSelectAtlas,
    std::vector<oot3d::ui::UiPrimitive> &output);

struct TopScreenExtendedItemButtonsGeometry {
  std::array<TopScreenTexturedQuad, 2> Quads{};
};

// Exact quads 5/6 of the seven-quad renderer produced by payload 0x005C9940.
// Their native 0x45/0x46 slot identities remain the only visibility source.
TopScreenExtendedItemButtonsGeometry
BuildTopScreenExtendedItemButtonsGeometry(bool itemIActive,
                                          bool itemIIActive) noexcept;

std::size_t AppendTopScreenExtendedItemButtonsPresentation(
    const TopScreenExtendedItemButtonsGeometry &geometry,
    const oot3d::ui::UiTextureIdentity &itemIcons,
    std::vector<oot3d::ui::UiPrimitive> &output);

// Copies the first five live item/action quads from the native PlayState
// renderer through payload table 0x005D33C8. The source renderer remains the
// authority for UVs, colors and per-item animation.
struct TopScreenNativeItemOpacity {
  float ItemZr = 1.0F;
  float ItemZl = 1.0F;
  float Ocarina = 1.0F;
};

// SingleScreen 3.0 0x005CCF6C, the D-pad cross alpha: the first visible of
// the ZR / ZL item lanes (0x0060D224 / 0x0060D228, stored by 0x005DC868 from
// the native item colours), clamped to 1; with both hidden, 0.3 in gameplay
// while the player has a nested owner (+0x12B8), otherwise 1.
float ResolveTopScreenDpadGroupAlpha(const TopScreenNativeItemOpacity &lanes,
                                     bool nestedOwner) noexcept;
bool ReadTopScreenPlayerNestedOwner(NativeA32Memory &memory, bool *nestedOwner);

bool AppendTopScreenNativeItemIconCopies(
    NativeA32Memory &memory, const std::array<float, 4> &nativeVerticalOffsets,
    float nativeAlpha, const oot3d::ui::UiTextureIdentity &itemIcons,
    std::vector<oot3d::ui::UiPrimitive> &output, std::string *error = nullptr,
    bool renderDpadIcons = true,
    TopScreenNativeItemOpacity *itemOpacity = nullptr);

// Reconstructs the six PauseCounter instances allocated by payload
// 0x005C9474: rupees, dungeon keys and four action-item ammo counters. Native
// special counter geometry is copied when present; ordinary digits use the
// original NumberGlyphs atlas and counter metrics.
bool AppendTopScreenNativeCounters(
    NativeA32Memory &memory, const std::array<float, 4> &nativeVerticalOffsets,
    const oot3d::ui::UiTextureIdentity &numberGlyphs,
    std::vector<oot3d::ui::UiPrimitive> &output,
    std::string *error = nullptr, const TopScreenUiConfig *config = nullptr,
    const TopScreenExtendedInputFrame *input = nullptr);

struct TopScreenTouchLabelsGeometry {
  std::array<TopScreenTexturedQuad, 2> Quads{};
};

// Exact two-quad label group produced by payload 0x005C9940. Vertical offsets
// share the same native animation lanes as touch-cluster buttons 2 and 3.
TopScreenTouchLabelsGeometry BuildTopScreenTouchLabelsGeometry(
    const std::array<float, 4> &nativeVerticalOffsets,
    float nativeAlpha,
    TopScreenHudLayout layout = TopScreenHudLayout::Normal) noexcept;

// Draws from the SingleScreen 3.0 UI atlas (custom_ui01, 512x256).
std::size_t AppendTopScreenTouchLabelsPresentation(
    const TopScreenTouchLabelsGeometry &geometry,
    const oot3d::ui::UiTextureIdentity &uiAtlas,
    std::vector<oot3d::ui::UiPrimitive> &output);

struct TopScreenAuxiliaryTouchInputs {
  bool HasPlayState = false;
  std::uint8_t StateType = 0;
  std::uint8_t StateSubtype = 0;
  std::int16_t PlayerHudMode = 0;
  std::uint32_t TouchLayoutState = 0;
  bool ViewActorMode20 = false;
  std::uint32_t PauseState = 0;
  bool NestedSceneOwnerActive = false;
  bool AlternateHudRendererActive = false;
  // Snapshot of 005E3D88, computed before the next 005E3D8C sample.
  bool SuppressBCopies = false;
};

struct TopScreenAuxiliaryTouchGeometry {
  std::array<TopScreenTexturedQuad, 5> Quads{};
};

// Auxiliary geometry consumes the native-update suppression snapshot.
// Reading the current nested owner at draw time loses the one-update delay.
bool ReadTopScreenAuxiliaryTouchInputs(NativeA32Memory &memory,
                                       TopScreenAuxiliaryTouchInputs *inputs,
                                       std::string *error = nullptr);
// 005E2204 starts at 1 and advances once per native 41EAE0 update.
bool AdvanceTopScreenViewAlpha(NativeA32Memory &memory, float *alpha);
TopScreenAuxiliaryTouchGeometry BuildTopScreenAuxiliaryTouchGeometry(
    const TopScreenAuxiliaryTouchInputs &inputs,
    const std::array<float, 4> &nativeVerticalOffsets,
    float nativeAlpha,
    TopScreenHudLayout layout = TopScreenHudLayout::Normal) noexcept;
// Draws from the SingleScreen 3.0 UI atlas (custom_ui01, 512x256).
std::size_t AppendTopScreenAuxiliaryTouchPresentation(
    const TopScreenAuxiliaryTouchGeometry &geometry,
    const oot3d::ui::UiTextureIdentity &uiAtlas,
    std::vector<oot3d::ui::UiPrimitive> &output);

// Typed equivalents of payload words 005E3D8C (previous player state) and
// 005E3D88 (this update's suppression). Never advance from presentation.
struct TopScreenTouchCopyState {
  bool PreviousNestedOwnerActive = false;
  bool SuppressBCopies = false;
};
bool BeginTopScreenTouchCopyUpdate(NativeA32Memory &memory,
                                  TopScreenTouchCopyState *state);
// Call after input transactions. Retain exits bypass 005D5778..57A0.
bool FinishTopScreenTouchCopyUpdate(NativeA32Memory &memory,
                                   bool retainPrevious,
                                   TopScreenTouchCopyState *state);

struct TopScreenNativeTouchCopyStats {
  std::uint32_t SourceQuadsRead = 0;
  std::uint32_t PrimitivesEmitted = 0;
  std::uint32_t AlphaVisiblePrimitives = 0;
  std::uint32_t HorseStaminaQuadsRead = 0;
  std::uint32_t AlphaVisibleHorseStaminaPrimitives = 0;
};

// Source equivalent of the live quad-copy loop in payload 0x005C9940. The
// native renderer remains the authority for positions, UVs, colors and
// animation; only the payload's ten destination transforms are reproduced.
bool AppendTopScreenNativeTouchCopies(
    NativeA32Memory &memory, const oot3d::ui::UiTextureIdentity &pauseTopPage,
    std::vector<oot3d::ui::UiPrimitive> &output,
    TopScreenNativeTouchCopyStats *stats = nullptr,
    std::string *error = nullptr, const TopScreenUiConfig *config = nullptr,
    bool suppressBCopies = false);

// Clips native gameplay HUD primitives to OoT3D's 400x240 top surface.
// Renderer presentation maps that logical surface to the host output;
// off-screen native translations remain authoritative visibility state.
void ApplyTopScreenGameplayCanvas(
    std::span<oot3d::ui::UiPrimitive> primitives) noexcept;

// Source equivalent of the TopScreen 2.1.1 generic HUD transform. Gameplay
// geometry is scaled around the nearest native-screen corner, then receives
// the configured signed edge margins. Pause/frontend presentation is
// intentionally outside this transform.
void ApplyTopScreenHudScale(
    std::span<oot3d::ui::UiPrimitive> primitives,
    const TopScreenUiConfig &config) noexcept;

// SingleScreen 3.0 button group placement before the HUD scale: size
// (modopts+0x2D) and offset (+0x2E/+0x2F), which the hub 0x005DB6B4..0x005DB75C
// clamps to [-20, 10] x [-10, 40] px after the HUD scale.
struct TopScreenButtonGroupPlacement {
  float Scale = 1.0F;
  float OffsetX = 0.0F;
  float OffsetY = 0.0F;
};
TopScreenButtonGroupPlacement ResolveTopScreenButtonGroupPlacement(
    const TopScreenUiConfig &config) noexcept;

// TriAevum's touch layout (TopScreenUiConfig::TouchLayout) with a touch
// overlay. The overlay owns where its controls are and what a finger presses;
// the game draws every anchored control (AppendTopScreenTouchSkin) and the
// HUD's content for A, B, X, Y, ZL, ZR and the D-pad (items, counts, the action
// word, the cross icons and the view eye) inside it instead of in the HUD.
// The HUD's rings, cross and button letters are not drawn: the control's own
// base and letter take their place, so a control looks the same with or
// without a HUD. The game draws the A group itself: its placement is returned
// for the copies that replace it.
struct TopScreenTouchControlsPresentation {
  // Primitives on a canvas of the output region's shape, 240 units high
  // (oot3d::ui::N64UiCanvasMode::RegionShape over the whole window).
  std::vector<oot3d::ui::UiPrimitive> Primitives;
  // Per anchor: the HUD gave the control visible content this frame.
  std::array<bool, ThreeDsRecomp::Input::kTouchAnchorCount> Content{};
  // The HUD buttons' own opacity this frame (their rings'), 0 without them:
  // the game fades them for scenes, text and transitions.
  float HudAlpha = 0.0F;
  // The natively drawn A group: HUD canvas centre to anchor centre, scaled.
  bool ActionAnchored = false;
  float ActionFromX = 0.0F;
  float ActionFromY = 0.0F;
  float ActionToX = 0.0F;
  float ActionToY = 0.0F;
  float ActionScale = 1.0F;
};

// The natively drawn minimap keeps its bottom near y 234 (its top depends on
// the map's height) and ignores the HUD scale; while the buttons are out of
// the HUD its top takes their top-right corner, y 6.
inline constexpr float kTopScreenTouchMinimapTop = 6.0F;

// The A group's centre and radius in the laid-out HUD canvas: SingleScreen 3.0
// 0x005C89D0 centres it on (288, 24) at size 32 with the button group's
// placement, before the HUD scale about the top-right corner.
struct TopScreenActionGroup {
  float X = 0.0F;
  float Y = 0.0F;
  float Radius = 0.0F;
};
TopScreenActionGroup ResolveTopScreenActionGroup(const TopScreenUiConfig &config) noexcept;


// Whether the touch layout takes the HUD's buttons out of the HUD now: the
// option is on and the overlay anchors at least one button.
bool TopScreenTouchButtonsAnchored(const TopScreenUiConfig &config,
                                   const ThreeDsRecomp::Input::TouchAnchorSet &anchors) noexcept;

// Moves the gameplay HUD primitives of every anchored control from `hud` (the
// laid-out HUD canvas) into the result. canvasWidth: the window canvas width,
// 240 x window width / height.
TopScreenTouchControlsPresentation ExtractTopScreenTouchControls(
    std::vector<oot3d::ui::UiPrimitive> &hud, const TopScreenUiConfig &config,
    const ThreeDsRecomp::Input::TouchAnchorSet &anchors, float canvasWidth);

// Where a control is drawn inside its anchor (window canvas units): a centred
// disc, or for the shoulders (L, R, ZL, ZR) and START, SELECT and HOME a pill
// as wide as the anchor (about 1.8:1 in a square anchor). A pill's HUD content
// takes the square at its right end, its letter the left cap.
struct TopScreenTouchControlShape {
  oot3d::ui::UiRect Rect;
  bool Pill = false;
  // The HUD content's centre and half size.
  float ContentX = 0.0F;
  float ContentY = 0.0F;
  float ContentHalf = 0.0F;
};
TopScreenTouchControlShape ResolveTopScreenTouchControlShape(ThreeDsRecomp::Input::TouchAnchor control,
                                                             const ThreeDsRecomp::Input::TouchAnchorRect &anchor,
                                                             float canvasWidth) noexcept;

// The anchored controls' own look while the game draws them: a vector base
// per control (a disc, a pill, the cross, the circle pad with its knob) with a
// soft shadow and gloss, lit while its button is held, and its letter or icon.
// While the HUD gives a control content, the letter moves to a corner badge so
// the content is readable; it eases back when the content goes.
//
// Each control's visibility follows the situation (TopScreenTouchSituation):
// only the controls that do something show. In gameplay the controls show as
// much as the game shows its HUD buttons (none while it hides them), the item
// buttons without an item (X, Y, ZL, ZR, B) stepping back; in a dialogue only
// A shows, drawn as a right-pointing triangle (the text's "next"), in a
// choice that triangle with the pad and the D-pad; a cutscene without text
// shows none; while the ocarina is played (the game hides its HUD) the note
// buttons A, X, Y, L and R, the song browser's D-pad, B (put it away) and
// the circle pad show; the title demo shows A and START; in native menus and the HOME
// menu, where the page takes touches, the item controls show at 60% and the
// rest fully. A restricting situation applies once it has held 0.3 s, so a
// door or a short transition does not flash the controls. After 8 s without
// input every control dims to half until the next input.
enum class TopScreenTouchSituation : std::uint8_t { Gameplay, Menu, TitleDemo, Dialogue, Choice, Cutscene, Ocarina };

// The situation from the game: SaveContext.game_mode (0x00588E3C: 0 play, 1
// the title demo, from 2 the frontend), the message context's textbox state
// (0x005C1878 +0xF38: 2 and 5 a text waiting for A, 4 and 7 a choice, 6 the
// ocarina played; other states do not restrict the controls) and
// Gameplay_InCsMode. `menu`: a native page or the HOME menu takes touches.
bool ReadTopScreenTouchSituation(NativeA32Memory &memory, bool menu, TopScreenTouchSituation *situation,
                                 std::string *error = nullptr);

struct TopScreenTouchSkinState {
  // Per anchor: 0 letter centred, 1 corner badge.
  std::array<float, ThreeDsRecomp::Input::kTouchAnchorCount> Badge{};
  // The situation applied, and one waiting to have held long enough.
  TopScreenTouchSituation Situation = TopScreenTouchSituation::Gameplay;
  TopScreenTouchSituation PendingSituation = TopScreenTouchSituation::Gameplay;
  double PendingSeconds = 0.0;
  // Per anchor: the control's opacity factor, eased.
  std::array<float, ThreeDsRecomp::Input::kTouchAnchorCount> Visibility{};
  bool Started = false;
  double IdleSeconds = 0.0;
};
struct TopScreenTouchContext {
  std::array<bool, ThreeDsRecomp::Input::kTouchAnchorCount> Content{};
  // TopScreenTouchControlsPresentation::HudAlpha.
  float HudAlpha = 0.0F;
  // The HUD is drawn at all (TopScreenUiConfig::RenderHud): without it the
  // controls do not follow its buttons.
  bool HudExpected = true;
  TopScreenTouchSituation Situation = TopScreenTouchSituation::Gameplay;
  // Any input this frame (a held button, the pad, a drag).
  bool Active = false;
};
struct TopScreenTouchSkinInput {
  ThreeDsRecomp::Input::TouchAnchorSet Anchors{};
  // The window canvas: 240 x window width / height, 240 high.
  float CanvasWidth = 0.0F;
  // 3DS HID button bits held this frame.
  std::uint32_t HeldButtons = 0;
  // The circle pad, -1..1, right and up.
  float CirclePadX = 0.0F;
  float CirclePadY = 0.0F;
  // The overlay's opacity, 0..1.
  float Opacity = 0.5F;
};
// Eases each badge toward its control's content (0.12 s) and each control's
// visibility toward the situation's.
void AdvanceTopScreenTouchSkin(TopScreenTouchSkinState &state, const TopScreenTouchContext &context,
                               double seconds) noexcept;
// Appends the shadows and bases (layers 7 to 10, under the HUD content) and
// the letters and icons (layers 14 and 15) of every anchored control.
void AppendTopScreenTouchSkin(const TopScreenTouchSkinInput &input, const TopScreenTouchSkinState &state,
                              std::vector<oot3d::ui::UiPrimitive> &output);

struct TopScreenVec3 {
  float X = 0.0F;
  float Y = 0.0F;
  float Z = 0.0F;
};

bool RelocateTopScreenTimerQuad(std::array<TopScreenVec3, 4> &quad,
                               float hudScale) noexcept;
bool ApplyTopScreenTimerCounterLayout(NativeA32Memory &memory, float hudScale,
                                     std::string *error = nullptr);

struct TopScreenQuestGeometryContext {
  std::uint32_t PauseState = 0;
  bool NativePageGateActive = false;
  bool PlayerSpecialState = false;
  float LeftRegionOffsetX = 0.0F;
  float LeftRegionOffsetY = 0.0F;
  float HudScale = 1.0F;
  float HudMarginX = 0.0F;
  float HudMarginY = 0.0F;
  // SingleScreen 3.0 0x005C84B8 places the A group with the button group:
  // its size (0x0060D20C) and its offset, here before the HUD scale.
  float ButtonGroupScale = 1.0F;
  float ButtonGroupOffsetX = 0.0F;
  float ButtonGroupOffsetY = 0.0F;
  // 0x005DA3D4: alternate HUD mode 1 or 4 (0x004FC648+0x48) hides the A label.
  bool ActionLabelHidden = false;
};

struct TopScreenSystemMenuLayerStats {
  bool Active = false;
  std::uint32_t RendererAddress = 0;
  std::uint32_t QuadsVisited = 0;
  std::uint32_t QuadsSuppressed = 0;
};

// TopScreen 1.2 payload helper 0x005CDB14 suppresses the native lower-screen
// background layers while the system menu is active. The desktop compositor
// has no lower display, so only its portable render-buffer operation remains:
// quads larger than 130x80 receive the payload's (1,1,1,0) vertex color.
bool ApplyTopScreenSystemMenuLayerSuppression(
    NativeA32Memory &memory, TopScreenSystemMenuLayerStats *stats = nullptr,
    std::string *error = nullptr);

// Historical name: this is the suppression predicate (1.2: 0x005C9058,
// 2.1.1: 0x005C9ED8), NOT positive free-play visibility. The ocarina guide
// requires its negation plus its own native page/scene/transition contract.
bool ReadTopScreenOcarinaUiActive(NativeA32Memory &memory, bool *active,
                                  std::string *error = nullptr);

struct TopScreenModelRegionTransform {
  float MinimumX = 0.0F;
  float MaximumX = 0.0F;
  float MinimumY = 0.0F;
  float TargetX = 0.0F;
  float TargetY = 0.0F;
  float Scale = 1.0F;
};

struct TopScreenModelRegionStats {
  bool ContractMatched = false;
  std::uint32_t QuadsVisited = 0;
  std::uint32_t QuadsSelected = 0;
  std::uint32_t VerticesTransformed = 0;
};

// Source equivalent of TopScreen 1.2 payload helper 0x005CD8CC. It operates
// on the native model render-buffer position and per-quad translation streams,
// selects a region by materialized quad center, then recenters and scales the
// selected group around its aggregate center.
bool TransformTopScreenModelRegion(
    NativeA32Memory &memory, std::uint32_t renderBufferAddress,
    const TopScreenModelRegionTransform &transform,
    TopScreenModelRegionStats *stats = nullptr,
    std::string *error = nullptr);

struct TopScreenQuestModelTransformStats {
  std::uint32_t MainModelsTransformed = 0;
  std::uint32_t ChildModelsVisited = 0;
  std::uint32_t ChildModelsTransformed = 0;
  std::uint32_t DrawModelsTransformed = 0;
};

// Typed ports of the model transforms added by the TopScreen 1.2 replacements
// for PauseQuestPage_SubmitModels and PauseQuestPage_Draw.
bool ApplyTopScreenQuestSubmitModelTransforms(
    NativeA32Memory &memory, const TopScreenUiConfig &config,
    TopScreenQuestModelTransformStats *stats = nullptr,
    std::string *error = nullptr);
bool ApplyTopScreenQuestDrawModelTransform(
    NativeA32Memory &memory, std::uint32_t sceneContextAddress,
    const TopScreenUiConfig &config, TopScreenPauseProjectionState &state,
    TopScreenQuestModelTransformStats *stats = nullptr,
    std::string *error = nullptr);

// SingleScreen 3.0 draws its button circles (hub 0x005DCAD0, from the
// Gameplay_Draw hook 0x002E27C0) before the native Quest page, so the native
// B item icon (Quest main renderer, ItemIcons) and its ammo digits (first
// child, NumberGlyphs) cover the B circle. The host HUD is composed after the
// native UI: at the Quest draw (0x0042B9F4) the quads around the B button are
// copied for the host, drawn above its circle, and moved off screen for the
// native draw (the submit rebuilds them every frame).
struct TopScreenQuestCopiedQuad {
  std::array<TopScreenVec2, 4> Positions{};
  std::array<float, 8> Uvs{};
  oot3d::ui::UiColor Color;
  bool NumberGlyphs = false;
  // A copies: the action word, not the A ring.
  bool ActionLabel = false;
};
// An item icon in the main renderer (the horseback bow) has its positions
// rebuilt by the draw itself, so moving it does not hide it. While the touch
// layout draws B's content in the overlay's B, the icon's vertex alpha is
// cleared for the native draw instead, and its native colors are kept to be
// written back before the next copy reads them (nothing rebuilds them).
struct TopScreenQuestHiddenColor {
  std::uint32_t Address = 0U;
  std::array<float, 16> Native{};
  std::array<float, 16> Hidden{};
};
bool CaptureTopScreenQuestBButtonCopies(NativeA32Memory &memory,
                                        const TopScreenUiConfig &config,
                                        std::vector<TopScreenQuestCopiedQuad> *copies,
                                        std::string *error = nullptr,
                                        std::vector<TopScreenQuestHiddenColor> *hiddenColors = nullptr);
// Writes the kept native colors back where the native code left the cleared
// ones in place, and forgets them.
void RestoreTopScreenQuestHiddenColors(NativeA32Memory &memory,
                                       std::vector<TopScreenQuestHiddenColor> &hiddenColors);
// Final native coordinates: append after the HUD scale.
std::size_t AppendTopScreenQuestBButtonCopiesPresentation(
    std::span<const TopScreenQuestCopiedQuad> copies,
    const oot3d::ui::UiTextureIdentity &itemIcons,
    const oot3d::ui::UiTextureIdentity &numberGlyphs,
    std::vector<oot3d::ui::UiPrimitive> &output);

// While the touch layout anchors A, the natively drawn A ring and action word
// (Quest render buffer, after its transform) are copied for the host HUD and
// the native quads hidden. Called from the materialized hook.
bool CaptureTopScreenQuestActionCopies(NativeA32Memory &memory, std::uint32_t renderBufferAddress,
                                       const TopScreenUiConfig &config,
                                       std::vector<TopScreenQuestCopiedQuad> *copies,
                                       std::string *error = nullptr);
// Final native coordinates: append after the HUD scale. The render buffer
// samples one 256 x 256 texture, the HUD atlas.
std::size_t AppendTopScreenQuestActionCopiesPresentation(
    std::span<const TopScreenQuestCopiedQuad> copies, const oot3d::ui::UiTextureIdentity &hudAtlas,
    std::vector<oot3d::ui::UiPrimitive> &output);

bool ReadTopScreenQuestGeometryContext(
    NativeA32Memory &memory, TopScreenQuestGeometryContext *context,
    const TopScreenPauseProjectionState *projection = nullptr,
    std::string *error = nullptr);

bool ApplyTopScreenPauseProjection(NativeA32Memory &memory,
                                   TopScreenPauseProjectionState &state,
                                   std::string *error = nullptr,
                                   const TopScreenUiConfig *config = nullptr);
// The minimap part of the above alone, for a title whose system menu keeps
// its own screen; and the minimap back at the place the game gave it.
bool ApplyTopScreenMinimapProjection(NativeA32Memory &memory,
                                     TopScreenPauseProjectionState &state,
                                     std::string *error = nullptr,
                                     const TopScreenUiConfig *config = nullptr);
bool RestoreTopScreenMinimapProjection(NativeA32Memory &memory,
                                       TopScreenPauseProjectionState &state);

struct TopScreenQuestGeometryStats {
  std::uint32_t QuadsVisited = 0;
  std::uint32_t QuadsTranslated = 0;
  std::uint32_t QuadsScaled = 0;
  std::uint32_t QuadsHidden = 0;
};

TopScreenQuestGeometryStats TransformTopScreenQuestGeometry(
    std::span<std::array<TopScreenVec3, 4>> quads,
    const TopScreenQuestGeometryContext &context) noexcept;

struct TopScreenQuestRenderBufferStats {
  std::uint32_t QuadCount = 0;
  TopScreenQuestGeometryStats Geometry{};
};

bool TransformTopScreenQuestRenderBuffer(
    NativeA32Memory &memory, std::uint32_t renderBufferAddress,
    const TopScreenQuestGeometryContext &context,
    TopScreenQuestRenderBufferStats *stats = nullptr,
    std::string *error = nullptr);

struct TopScreenPauseTargetCommand {
  bool RendererEnabled = false;
  std::uint32_t NativeCommand = 0;
  bool HalfHeightMode = false;
};

struct TopScreenPauseTargetPlan {
  bool Handled = false;
  bool BindTopTarget = false;
  std::uint32_t FramebufferBindingOffset = 0;
  std::uint32_t StoredCommand = 0;
  std::uint32_t ViewportX = 0;
  std::uint32_t ViewportY = 0;
  std::uint32_t ViewportWidth = 0;
  std::uint32_t ViewportHeight = 0;
};

TopScreenPauseTargetPlan
ResolveTopScreenPauseTargetCommand(const TopScreenPauseTargetCommand &command,
                                   bool routeActive) noexcept;
TopScreenPauseTargetPlan ResolveTopScreenPausePageRedrawTargetCommand(
    const TopScreenPauseTargetCommand &command) noexcept;
// Ordinary System draws inside DrawViewPass, before the top transfer. A
// previous page redraw must not swap its scene into the lower framebuffer.
TopScreenPauseTargetPlan ResolveTopScreenPauseCompositionTargetCommand(
    const TopScreenPauseTargetCommand &command, bool routeActive,
    bool pageRedrawActive, bool systemActive) noexcept;
// 2.1.1 0x005D32A4: widened Items, dungeon Map and System use the full
// 400-wide viewport; World Map and ordinary pages stay centred. The System
// compositor sets its viewport explicitly while retaining native targets.
void WidenTopScreenPauseTargetForPage(TopScreenPauseTargetPlan &plan,
                                      bool widePage) noexcept;

struct TopScreenPauseChildState {
  std::array<std::uint32_t, 6> Values{};
  std::uint8_t SuppressedMask = 0;
};

enum class TopScreenPauseChildSuppressionSet : std::uint8_t {
  // Wrapper 0x005CFEF0 suppresses the four page owners and touch owner before
  // the ordinary lower-screen PauseUi_Draw. The selector lane remains live.
  Tail,
  // Helper 0x005C8678 suppresses all six owners around its auxiliary redraw.
  AuxiliaryRedraw,
  // The stable page path in 0x005CE57C suppresses only the touch owner before
  // redrawing the complete active page in the top-screen viewport.
  PageRedraw,
  // 2.1.1 0x005D3234..0x005D324C: touch 0, backdrop-skip 1; System stays live.
  SystemPageRedraw,
};

struct TopScreenAlternateRendererState {
  std::array<std::uint8_t, 4> Visibility{};
};

enum class TopScreenPauseDrawAction : std::uint8_t {
  NativeDraw,
  SuppressNativeChildren,
};

struct TopScreenPauseDrawInputs {
  bool HasScene = false;
  std::uint8_t SceneMode = 0;
  std::uint8_t SceneVariant = 0;
  std::uint32_t SceneSubmode = 0;
  std::uint16_t SceneSequence = 0;
  std::uint32_t RuntimeMode = 0;
  std::uint32_t EntranceIndex = 0;
  bool NativeTransitionActive = false;
  bool AlternatePathReady = false;
  bool AlternatePathVisible = false;
  bool SuppressionOverride = false;
  bool AnyPageGateActive = false;
  std::array<std::uint32_t, 6> ChildStates{};
};

// TopScreen 2.1.1 FUN_005CF75C: native GameOver phases, not a scene ID.
bool IsTopScreenGameOverPresentation(
    const TopScreenPauseDrawInputs &inputs) noexcept;

enum class TopScreenPauseClosePage : std::uint8_t {
  None,
  Items,
  Gear,
  DungeonMap,
  SystemMenu,
};

struct TopScreenPauseClosePlan {
  TopScreenPauseClosePage Page = TopScreenPauseClosePage::None;
  std::uint32_t ResetFunction = 0;
};

// Source form of the START-close dispatch in payload controller 0x005C9940.
// The returned function is an original OoT3D page reset, never payload code.
TopScreenPauseClosePlan
ResolveTopScreenPauseStartClose(const TopScreenPauseDrawInputs &inputs,
                                bool startPressed) noexcept;

struct TopScreenPauseSystemOpenState {
  // Payload 0x005C9940 gives the active page five update ticks to reach its
  // native close state before opening Save/Quit.
  std::uint8_t RemainingTicks = 0;
};

struct TopScreenPauseSystemOpenPlan {
  TopScreenPauseClosePage Page = TopScreenPauseClosePage::None;
  std::uint32_t ResetFunction = 0;
};

// Source form of the B-to-Save/Quit transition in payload controller
// 0x005C9940. The page-state values and reset functions belong to the
// original OoT3D pause controllers; payload-private state is host-transient.
TopScreenPauseSystemOpenPlan ResolveTopScreenPauseBSystemOpen(
    const TopScreenPauseDrawInputs &inputs, bool bPressed,
    TopScreenPauseSystemOpenState &state) noexcept;

struct TopScreenPauseDrawRoutingState {
  bool NativeTransitionLatched = false;
  bool SuppressionDelayArmed = false;
  std::uint16_t SuppressionDelayCommands = 0;
  // SingleScreen 3.0 0x005CD348 returns 0 while the View Model is open, so
  // the native pause scene (the Gear item model) keeps the upper screen. Host
  // input, refreshed before each decision.
  bool NativeSceneRequested = false;
};

struct TopScreenPausePageRedrawInputs {
  TopScreenPauseDrawInputs Pause{};
  std::int16_t NativeHealthGate = 0;
  std::uint32_t WorldMapControllerState = 0;
  bool RuntimeSceneLatch = false;
};

struct TopScreenPausePageRedrawState {
  std::uint16_t DelayCalls = 0;
};

// Transient state owned by payload helper 0x005CCC48. It routes native pause
// draw calls while the 3DS display mode changes; it is not save-game state.
struct TopScreenPauseRouteState {
  std::uint32_t PreviousRuntimeMode = 0;
  std::uint8_t TransitionPhase = 0;
  std::uint16_t RemainingCalls = 0;
};

// Payload helper 0x005C8E0C retains this latch while the scene owner remains
// in mode 3. It is transient UI routing state, never serialized game state.
struct TopScreenTouchCoordinateRouteState {
  bool RuntimeSceneLatch = false;
};

struct TopScreenRendererVisibilityRouteState {
  std::int32_t FadeStep = 0;
  std::int32_t DelayCalls = 0;
  bool RendererConflict = false;
  // SingleScreen 3.1 0x0060FA84+0x6AC in scene mode 7 (0x005D49FC): the
  // Visions menu (submode 4) has a visible renderer, so its list goes on top.
  bool VisionsRenderersRouted = false;
};

// SingleScreen 3.1 0x005D67DC, scene mode 7: the Sheikah Stone's Visions
// menu (play+0x104 == 4) outside a native transition (0x0035B164).
bool IsTopScreenVisionsMenu(const TopScreenPauseDrawInputs &inputs) noexcept;
// The Visions location and vision lists (scene mode 7, play+0x104 0 and 1;
// 2 is the movie; outside a native transition): 3.1 0x005D7438 replaces the
// callbacks of submodes 0..2 and 0x005D5698 draws the native lists on the upper screen at
// (0,40,480,320). The hint movie's update (0x004708F8) samples the touch
// screen for them, so a pointer the host maps onto the lists reaches them.
bool IsTopScreenVisionsListPresentation(const TopScreenPauseDrawInputs &inputs) noexcept;
// The viewport, on the upper target, that 3.1 draws a lower-screen menu in
// when it centres it: the Visions lists (0x005D5698) and the Game Over
// choices (compositor 0x005D3D30), like the relocated frontend pages.
inline constexpr std::array<std::int32_t, 4> kTopScreenCentredLowerViewport{0, 40, 480, 320};
// 3.1 0x005D6DC8: the fade of the top-screen Visions backdrop and edges,
// min(step / 24, 1); the step advances to 24 while the list is routed.
float ResolveTopScreenVisionsFade(std::int32_t step) noexcept;
bool RestoreTopScreenVisionsTerminalRenderer(NativeA32Memory &memory,
                                             std::string *error = nullptr);

struct TopScreenRendererVisibilityInputs {
  std::uint32_t ControllerAddress = 0;
  bool HasCallScene = false;
  std::uint8_t CallSceneMode = 0;
  std::uint32_t CallSceneSubmode = 0;
  std::uint16_t CallSceneSequence = 0;
  bool GlobalSceneRuntimeRoute = false;
  bool RuntimeSceneLatch = false;
  bool NativeRuntimeActive = false;
  std::int16_t NativeFadeGate = 0;
};

struct TopScreenPauseControllerState {
  bool RoutedRendererLatched = false;
  std::int32_t RoutedFadeStep = 0;
  bool AlternateRendererPositionsCaptured = false;
  std::array<std::uint32_t, 2> AlternateRendererAddresses{};
  std::array<float, 2> AlternateRendererOriginalX{};
  std::array<float, 2> AlternateRendererOriginalY{};
};

struct TopScreenPauseControllerInputs {
  TopScreenPauseDrawInputs Pause;
  std::uint32_t RendererAddress = 0;
  std::uint8_t RendererPhase = 0;
};

enum class TopScreenPauseControllerAction : std::uint8_t {
  NativeDraw,
  SuppressNativeDraw,
  NativeDrawThenAlternateOverlay,
};

enum class TopScreenRendererVisibilityAction : std::uint8_t {
  NativeDraw,
  SuppressNativeDraw,
};

bool ReadTopScreenPauseDrawInputs(NativeA32Memory &memory,
                                  TopScreenPauseDrawInputs *inputs,
                                  std::string *error = nullptr);
bool ReadTopScreenPausePageRedrawInputs(NativeA32Memory &memory,
                                        bool runtimeSceneLatch,
                                        TopScreenPausePageRedrawInputs *inputs,
                                        std::string *error = nullptr);
bool ResolveTopScreenPausePageRedraw(
    const TopScreenPausePageRedrawInputs &inputs,
    TopScreenPausePageRedrawState *state) noexcept;
bool UseTopScreenAlternatePauseViewport(
    const TopScreenPauseDrawInputs &inputs) noexcept;
bool IsTopScreenTitleDemoRuntime(
    const TopScreenPauseDrawInputs &inputs) noexcept;
bool UseTopScreenSceneFiveViewport(
    const TopScreenPauseDrawInputs &inputs) noexcept;
bool ResolveTopScreenPauseRouteActive(const TopScreenPauseDrawInputs &inputs,
                                      TopScreenPauseRouteState *state) noexcept;
std::uint32_t ResolveTopScreenPauseRoutedCommand(std::uint32_t nativeCommand,
                                                 bool routeActive) noexcept;
bool ResolveTopScreenTouchCoordinateSuppression(
    const TopScreenPauseDrawInputs &inputs, bool routeActive,
    bool pauseCameraControlActive, bool secondaryLayerActive,
    TopScreenTouchCoordinateRouteState *state) noexcept;
bool ApplyTopScreenTouchCoordinateSuppression(NativeA32Memory &memory,
                                              std::string *error = nullptr);
bool ResolveTopScreenRendererVisibilityRoute(
    NativeA32Memory &memory, const TopScreenRendererVisibilityInputs &inputs,
    TopScreenRendererVisibilityRouteState *state,
    TopScreenRendererVisibilityAction *action, std::string *error = nullptr);
bool PrepareTopScreenGameOverDraw(
    NativeA32Memory &memory, std::uint32_t controller,
    const TopScreenPauseDrawInputs &inputs, bool runtimeSceneLatch,
    TopScreenRendererVisibilityRouteState *state, std::string *error = nullptr);
// The Game Over choices are on the upper screen: a Game Over presentation
// phase whose controller (0x005C588C, the argument of 0x00427A3C) has its
// terminal renderer hidden and a reconciled choice visible, as the
// compositor leaves them. Their native controller hit-tests touch
// (0x0041C8A0: 0x002FDE54 and 0x0050BB3A/3C, then 0x004277DC per choice).
bool ReadTopScreenGameOverChoiceVisible(NativeA32Memory &memory,
                                        const TopScreenPauseDrawInputs &inputs,
                                        bool *visible, std::string *error = nullptr);
bool ReadTopScreenPauseControllerInputs(NativeA32Memory &memory,
                                        TopScreenPauseControllerInputs *inputs,
                                        std::string *error = nullptr);
bool ResolveTopScreenPauseController(
    NativeA32Memory &memory, const TopScreenPauseControllerInputs &inputs,
    bool routeActive, TopScreenPauseControllerState *state,
    TopScreenPauseControllerAction *action, std::string *error = nullptr);
bool PrepareTopScreenPauseAlternateRenderers(
    NativeA32Memory &memory, TopScreenPauseControllerState *state,
    std::array<std::uint32_t, 2> *visibleRenderers,
    std::string *error = nullptr);
bool BeginTopScreenAlternateRendererSuppression(
    NativeA32Memory &memory, TopScreenAlternateRendererState *saved,
    std::string *error = nullptr);
bool EndTopScreenAlternateRendererSuppression(
    NativeA32Memory &memory, const TopScreenAlternateRendererState &saved,
    std::string *error = nullptr);
TopScreenPauseDrawAction
ResolveTopScreenPauseDrawAction(const TopScreenPauseDrawInputs &inputs,
                                TopScreenPauseDrawRoutingState *state) noexcept;
void ObserveTopScreenPauseTargetCommand(
    const TopScreenPauseDrawInputs &inputs, std::uint32_t nativeCommand,
    TopScreenPauseDrawRoutingState *state) noexcept;

struct TopScreenPauseIconBuild {
  std::uint32_t Argument2 = 0;
  std::uint32_t Argument3 = 0;
  std::uint32_t StackArgument0 = 0;
  std::uint32_t StackArgument1 = 0;
};

// Exact source equivalent of TopScreen 1.2 payload wrapper 0x005D2738. It
// changes only native icon selector 0xC5 and derives its geometry from the
// externally selected layout and scale.
bool ResolveTopScreenPauseIconBuild(TopScreenPauseIconBuild *build,
                                    const TopScreenUiConfig &config) noexcept;

// Payload wrapper 0x005D005C skips the lower-screen touch-button callback for
// the contiguous native pause states 12..19.
bool SuppressTopScreenTouchButtonDraw(std::uint32_t pauseState) noexcept;

// TopScreen 2.1.1 and SingleScreen 3.0/3.1 make PauseDungeonMap_HandleCursorInput
// (0x00442F38) a `bx lr`, which also drops the native floor and dungeon-item
// navigation (#89). The port keeps only the mod's ownership of B (the mod's
// own path closes the page or opens Save) and runs the native navigation on
// every other update. `pressedButtons` is the pause input word 0x0033B5EC
// returns: 0x0050AF18, or 0x0050AF14 when that is zero.
bool SkipTopScreenDungeonMapCursorInput(std::uint32_t pressedButtons) noexcept;
bool ReadTopScreenPausePressedButtons(NativeA32Memory &memory,
                                      std::uint32_t *pressedButtons);

// TopScreen 2.1.1 shows the native item/gear description (message context
// 0x005C1878, drawn under the relocated page) over the page when SELECT is
// pressed on an open Items or Gear page. Typed form of payload word
// 0x005E3D3C; see <work>/topscreen-r6/R6_SPEC.md.
struct TopScreenItemDescriptionInputs {
  std::uint32_t Items = 0;      // 0x0050672C
  std::uint32_t Gear = 0;       // 0x00504484
  std::uint32_t System = 0;     // 0x0050A530
  std::uint32_t Controller = 0; // 0x0050AF68
  std::int32_t ItemsCursorRow = 0; // 0x00506774
  std::int32_t GearCursor = 0;     // 0x0050448C
};
bool ReadTopScreenItemDescriptionInputs(NativeA32Memory &memory,
                                        TopScreenItemDescriptionInputs *inputs);
// 0x005D5730..5BBC: the description clears unless Items or Gear is browsing
// (state 2) with no System page, then a SELECT edge toggles it. Returns true
// when it toggled, which plays sound 0x01000498.
bool UpdateTopScreenItemDescription(const TopScreenItemDescriptionInputs &inputs,
                                    bool selectPressed, bool &visible) noexcept;
// 0x005D5BC0: SELECT reaches the gameplay routes (minimap, Save) only while
// the pause controller is in its gameplay state 2.
bool TopScreenItemDescriptionOwnsSelect(
    const TopScreenItemDescriptionInputs &inputs) noexcept;
// 0x005D3344..33B0: redraw over the page while visible, no System page and
// Items or Gear browsing; X is 300 (other half of the screen) when the Items
// cursor row is >= 2, or the Gear cursor is in 0x13..0x19.
bool TopScreenItemDescriptionDrawEligible(const TopScreenItemDescriptionInputs &inputs,
                                          bool visible) noexcept;
std::uint32_t ResolveTopScreenItemDescriptionOffset(
    const TopScreenItemDescriptionInputs &inputs) noexcept;

// The draw call 0x0042F5CC goes through payload predicate 0x005CB5E8, which
// also rejects the four native page predicates 0x002FCAD4, 0x002FCAEC,
// 0x002FCDD4 and 0x004392B0 (Gear, Items, Map and System page states). Its
// remaining clause belongs to the mod's in-game settings overlay, which the
// F1 panel replaces. The submit call keeps the narrower state interval.
bool SuppressTopScreenTouchButtonPageDraw(
    std::uint32_t pauseState, const TopScreenPauseDrawInputs &inputs) noexcept;

struct TopScreenControlFlowContract {
  std::uint32_t Entry = 0;
  std::uint32_t Target = 0;
  std::string_view Semantic;
};

// Recovered unconditional flow deltas, including exact callsite NOPs. The
// runtime branches at these entries without modifying guest code or registers.
std::span<const TopScreenControlFlowContract>
TopScreenVerifiedControlFlowContracts() noexcept;
bool ResolveTopScreenControlFlow(std::uint32_t entry,
                                 std::uint32_t *target) noexcept;

struct TopScreenFloatLoadContract {
  std::uint32_t Entry = 0;
  std::uint8_t VfpLane = 0;
  std::uint32_t ValueBits = 0;
  std::string_view Semantic;
};

std::span<const TopScreenFloatLoadContract>
TopScreenVerifiedFloatLoadContracts() noexcept;
bool ResolveTopScreenFloatLoad(std::uint32_t entry, std::uint8_t *vfpLane,
                               std::uint32_t *valueBits) noexcept;

struct TopScreenTitleLogoFadeHoldResult {
  std::uint32_t AnimationOwner = 0;
  std::uint32_t Argument1 = 1;
  std::uint32_t NextPc = 0x001DAFF8U;
};

// Source equivalent of records 111-113 inside EnMag_Update. The consumer
// enters at the containing native block 0x001DADCC, retains its two alpha
// stores and native owner load, then applies the mod's fade-substate/timer
// writes instead of calling the animation-state transition.
bool ApplyTopScreenTitleLogoFadeHold(NativeA32Memory &memory,
                                     std::uint32_t actorAddress,
                                     std::uint32_t actorStateAddress,
                                     std::uint32_t clampedAlphaBits,
                                     TopScreenTitleLogoFadeHoldResult *result,
                                     std::string *error = nullptr);

struct TopScreenCameraNormal1Scalar {
  std::uint32_t NativeValueBits = 0;
  std::uint32_t ContinuedValueBits = 0;
};

// Source equivalent of record 26 and payload entry 0x005D001C. The original
// scalar is retained by Camera_Normal1; only the value consumed by the
// remaining native function is scaled while the R+D-pad Up option is enabled.
TopScreenCameraNormal1Scalar
ResolveTopScreenCameraNormal1Scalar(std::uint32_t nativeValueBits,
                                    std::uint8_t zoomPercent) noexcept;

struct TopScreenItemsSelectionBegin {
  bool ZrPressed = false;
  bool ZlPressed = false;
  std::uint32_t NativePageState = 0;
};

struct TopScreenItemsSelectionPlan {
  bool Active = false;
  std::uint32_t Selection = 0;
};

TopScreenItemsSelectionPlan ResolveTopScreenItemsSelectionBegin(
    const TopScreenItemsSelectionBegin &input) noexcept;
bool CompleteTopScreenItemsSelection(std::uint32_t pendingSelection,
                                     std::uint32_t nativeSelectionState,
                                     std::uint32_t *selection,
                                     std::uint16_t *cursorY) noexcept;

bool BeginTopScreenPauseChildSuppression(NativeA32Memory &memory,
                                         TopScreenPauseChildSuppressionSet set,
                                         TopScreenPauseChildState *saved,
                                         std::string *error = nullptr);
bool EndTopScreenPauseChildSuppression(NativeA32Memory &memory,
                                       const TopScreenPauseChildState &saved,
                                       std::string *error = nullptr);

// Source-level equivalent of the four small item query wrappers in the mod.
// Host input supplies the semantic ZL/ZR state; no 3DS IR memory is consulted.
bool ResolveTopScreenItemLane(const TopScreenItemLaneQuery &query) noexcept;

} // namespace Oot3dNativeGame
