// OoT3D KOR's title session. The game is OoT3D, but its code is its own: the
// OoT3D adapter wired into the window session belongs to the EUR code.bin.
// This one widens the scene projection to the output and applies the scene
// FOV, tells the session which draws are the scene's, its atmosphere's and the
// interface's, and publishes the scene view with its lights, time and actors.
#include "triaevum_title_session.h"

#include "oot3d_dev_free_camera_guest.h"
#include "oot3d_environment_time.h"
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
#include "oot3d_kor_dev_warp.h"
#endif
#include "oot3d_kor_scene_code.h"
#include "oot3d_kor_title_contracts.h"
#include "oot3d_kor_topscreen_pages.h"
#include "oot3d_native_a32_process.h"
#include "oot3d_native_a32_scene_view.h"
#include "oot3d_native_actor_interactions.h"
#include "oot3d_native_room_shadow_shell.h"
#include "oot3d_rumble_events.h"
#include "oot3d_scene_environment.h"
#include "oot3d_static_shadow_actor_catalog.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <vector>

namespace Oot3dNativeGame {
namespace {

// Where the game's own code asks the TopScreen interface.
constexpr uint32_t kTopScreenUpdatePcs[]{
    kOot3dKorTopScreenHud.SongText.Update, kOot3dKorTopScreenHud.SlotItem,  kOot3dKorTopScreenHud.Camera.Update,
    kOot3dKorTopScreenHud.CameraDistance,  kOot3dKorTopScreenHud.ViewAngle, kOot3dKorTopScreenHud.ViewAngleRead};

class Oot3dKorTitleSession final : public TitleSession {
public:
  const char *GameName() const override { return "Ocarina of Time 3D (Korean)"; }
  // It draws with EUR's programs: the built-in families, the packaged corpus
  // and the pipelines Forge prepares from it are this title's too, in the
  // cache files Forge writes them to.
  bool PreparedShaders() const override { return true; }
  std::string_view PipelineCacheNamespace() const override { return {}; }

  void InstallHooks(TitleSessionHookSetup &setup) override {
    if (setup.Oot3dComposition == nullptr) throw std::runtime_error("OoT3D KOR adapter: no composition to tell its draws");
    mComposition = setup.Oot3dComposition;
    mComposition->SetCode(kOot3dKorPicaComposition);
    mPages.SetUiScopes(mComposition);
    mSceneView = &setup.SceneView;
    mFreeCamera = setup.FreeCamera;
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
    if (setup.DevWarpCode != nullptr) *setup.DevWarpCode = kOot3dKorDevWarp;
#endif
    auto &hooks = setup.BlockEntryHooks;
    hooks.insert(hooks.end(), {kOot3dKorMtx44Frustum, kOot3dKorFileSelectUpdate});
    const auto composition = kOot3dKorPicaComposition.HookPcs();
    hooks.insert(hooks.end(), composition.begin(), composition.end());
    std::sort(hooks.begin(), hooks.end());
    hooks.erase(std::unique(hooks.begin(), hooks.end()), hooks.end());
    setup.PerspectiveFrustumEntry = kOot3dKorMtx44Frustum;
    // Its only callers are the two eyes of the scene's stereo camera.
    setup.FrustumIsSceneView = true;
  }

  // SingleScreen's options for play itself, which the TopScreen profile keeps.
  TitleGameplayOptionSet SupportedGameplayOptions() const override {
    return {.QuickPutAway = mTopScreen,
            .LandingRoll = mTopScreen,
            .RollDash = mTopScreen,
            .AimingReticle = mTopScreen,
            .Rain3d = mTopScreen};
  }
  void TopScreenProfileSelected(const std::filesystem::path &linkAnimations) override {
    mTopScreen = true;
    mLinkAnimations = linkAnimations;
  }
  void SetGameplayOptions(const TitleGameplayOptions &options) override {
    if (!mGameplay || !mRain) return;
    TopScreenUiConfig config;
    config.QuickPutAway = options.QuickPutAway;
    config.LandingRollFix = options.LandingRoll;
    config.RollDash = options.RollDash;
    config.AimingReticle = options.AimingReticle;
    mGameplay->SetConfig(config);
    mRain->SetConfig({options.Rain3d, options.Rain3dDensityPercent});
  }
  nlohmann::json GuestPatchSummary() const override {
    if (!mGameplay || !mRain) return nullptr;
    const auto &rain = mRain->Stats();
    return {{"quick_put_aways", mGameplay->QuickPutAways()},
            {"landing_rolls", mGameplay->LandingRolls()},
            {"landing_roll_returns", mGameplay->LandingRollReturns()},
            {"landing_roll_web_breaks", mGameplay->LandingRollWebBreaks()},
            {"roll_dash_queries", mGameplay->DashQueries()},
            {"roll_dash_updates", mGameplay->DashFrames()},
            {"roll_dash_speeds", mGameplay->DashSpeedApplications()},
            {"roll_dash_animations", mGameplay->LinkExtAnswers()},
            {"roll_dash_fades", mGameplay->DashBlends()},
            {"roll_dash_faded_poses", mGameplay->DashBlendPoses()},
            {"roll_dash_navi_hides", mGameplay->DashNaviHides()},
            {"roll_dash_error", mGameplay->LinkExtError()},
            {"reticle_casts", mGameplay->ReticleCasts()},
            {"reticle_hits", mGameplay->ReticleHits()},
            {"rain_draws", rain.Draws},
            {"rain_surface_draws", rain.SurfaceDraws},
            {"rain_queries", rain.Queries},
            {"rain_streaks_kept", rain.StreaksKept},
            {"rain_streaks_dropped", rain.StreaksDropped},
            {"rain_splashes_kept", rain.SplashesKept},
            {"rain_splashes_dropped", rain.SplashesDropped},
            {"rain_last_native_count", rain.LastNativeCount},
            {"rain_last_count", rain.LastCount}};
  }

  std::optional<uint32_t> GameModeAddress() const override { return kOot3dKorGameMode; }

  // EUR's events: Link losing health, and landing after a fast fall.
  std::vector<ThreeDsRecomp::Input::RumblePulse> RumblePulses(oot3d::recomp::a32::MemoryBus &memory,
                                                              bool enabled) override {
    if (!enabled || mSceneView == nullptr) {
      mRumble.Reset();
      return {};
    }
    Oot3dRumbleSample sample;
    (void)ReadOot3dRumbleSample(memory, mSceneView->Stats().LastPlayStateAddress, &sample, kOot3dKorSaveContext);
    std::vector<ThreeDsRecomp::Input::RumblePulse> pulses;
    for (const auto &event : mRumble.Observe(sample)) pulses.push_back(Oot3dRumblePulse(event));
    return pulses;
  }

  // The file select asks the system keyboard for the name.
  std::string_view DefaultPlayerName() const override { return "\xEB\xA7\x81\xED\x81\xAC"; } // 링크

  // The interface is OoT3D's own two-screen one: the status, map and item
  // slots during play, the file select and every menu on the lower screen.
  bool ShowsLowerScreen() const override { return true; }
  LowerScreenContent LowerScreen(oot3d::recomp::a32::MemoryBus &memory) const override {
    uint32_t mode = 0;
    uint32_t menu = 0;
    uint32_t ocarina = 0;
    if (!memory.Read32(kOot3dKorGameMode, &mode) || !memory.Read32(kOot3dKorMenuOpen, &menu) ||
        !memory.Read32(kOot3dKorOcarinaPage, &ocarina))
      return LowerScreenContent::None;
    if (mode > kOot3dKorGameModeTitle || VersionChoiceShown(memory)) return LowerScreenContent::Page;
    if (menu != 0U || ocarina != 0U) return LowerScreenContent::Menu;
    // The hint movies are chosen from lists, then watched as play is.
    uint32_t play = 0, step = 0;
    uint8_t scene = 0;
    if (memory.Read32(kOot3dKorPlayStatePointer, &play) && play != 0U &&
        memory.Read8(play + kOot3dKorPlayScene, &scene) && scene == kOot3dKorPlaySceneVisions &&
        memory.Read32(play + kOot3dKorPlaySceneStep, &step) && step <= kOot3dKorPlayVisionsLists)
      return LowerScreenContent::Page;
    // The lower screen is blank in a cutscene, and its corner would cover a
    // message whose box is at the top.
    const auto shown = [&memory](uint32_t pointerAddress, uint32_t offset) {
      uint32_t object = 0;
      uint32_t value = 0;
      return memory.Read32(pointerAddress, &object) && object != 0U && memory.Read32(object + offset, &value) &&
             value != 0U;
    };
    return shown(kOot3dKorPlayStatePointer, kOot3dKorPlayCutsceneState) ||
                   shown(kOot3dKorMessageTextPointer, kOot3dKorMessageTextShown)
               ? LowerScreenContent::None
               : LowerScreenContent::Hud;
  }

  const TitleTopScreenHud *TopScreenHud() const override { return &kOot3dKorTopScreenHud; }

  // The gameplay HUD keeps the upper screen's proportions beside a scene
  // widened to the output, and can be hidden.
  bool IsGameplayHud(uint32_t sourcePc, uint32_t) const override { return sourcePc == kOot3dKorGameplayHudDraw; }
  void ObserveBlockEntry(TitleBlockEntry &entry) override {
    if (entry.SceneView == nullptr) return;
    // The PlayState of the scene being drawn: Gameplay_Draw(play).
    if (entry.Pc == kOot3dKorPicaComposition.GameplayDraw) entry.SceneView->ObservePlayState(entry.State.r[0]);
    // The file select, over the title's scene.
    uint32_t mode = 0;
    if (entry.Pc == kOot3dKorFileSelectUpdate && entry.Memory.Read32(kOot3dKorGameMode, &mode) &&
        mode > kOot3dKorGameModeTitle)
      entry.SceneView->ObserveFileSelect();
  }
  // The time and the player the environment follows; the file select has a time
  // of its own already.
  bool SceneEnvironmentInputs(const NativeA32SceneViewSnapshot &snapshot, std::optional<SceneEnvironmentTime> &time,
                              std::optional<ScenePlayerPlacement> &player) const override {
    if (mMemory == nullptr || snapshot.FileSelect || snapshot.PlayStateAddress == 0U) return false;
    time = CaptureSceneEnvironmentTime(snapshot.PlayStateAddress, *mMemory, kOot3dKorSceneCode);
    if (time)
      time->Group = CaptureNativeEnvironmentGroup(snapshot.PlayStateAddress, *mMemory, &time->AuthoredScene,
                                                  kOot3dKorSceneCode);
    player = ReadPlayer(snapshot.PlayStateAddress);
    return true;
  }
  StaticShadowActorPolicy StaticShadowActors() const override { return Oot3dStaticShadowActorPolicy(); }
  std::vector<Fast::Extension::GrassInteractor> ActorInteractions(oot3d::recomp::a32::MemoryBus &memory,
                                                                  uint64_t sourceFrame) const override {
    const auto *native = dynamic_cast<const NativeA32Memory *>(&memory);
    return native != nullptr && mSceneView != nullptr
               ? CollectNativeActorInteractions(*native, mSceneView->Stats().LastPlayStateAddress, sourceFrame)
               : std::vector<Fast::Extension::GrassInteractor>{};
  }
  void Reset() override {
    mPages.Reset();
    if (mFileSelect) mFileSelect->Reset();
    if (mGameplay) mGameplay->Reset();
    if (mRain) mRain->Reset();
  }
  void SetTopScreenShown(bool shown, bool description) override {
    mShown = shown;
    mPages.SetShown(shown, description);
  }
  // The file select's part of the upper screen; before its board is there and
  // after it has gone, that screen's own picture alone.
  std::optional<std::array<int32_t, 4>> TopScreenLowerViewport(oot3d::recomp::a32::MemoryBus &memory) const override {
    uint32_t mode = 0;
    if (!mFileSelect || !memory.Read32(kOot3dKorGameMode, &mode) || mode != kOot3dKorGameModeFiles) return std::nullopt;
    auto *native = dynamic_cast<NativeA32Memory *>(&memory);
    if (native == nullptr || !TopScreenReframedFileSelect::Active(*native)) return std::array<int32_t, 4>{};
    return kReframedFileInterfaceViewport;
  }
  bool TopScreenPageOpen(oot3d::recomp::a32::MemoryBus &memory) const override {
    if (Oot3dKorTopScreenPages::Read(memory) != Oot3dKorTopScreenPage::None) return true;
    // Also before the first one opens and after the last one closed, while the
    // interface changes.
    uint32_t mode = 0, menu = 0, ocarina = 0;
    return memory.Read32(kOot3dKorGameMode, &mode) && mode == kOot3dKorGameModePlay &&
           memory.Read32(kOot3dKorMenuOpen, &menu) && menu != 0U &&
           memory.Read32(kOot3dKorOcarinaPage, &ocarina) && ocarina == 0U;
  }
  void SetTopScreenUpdate(TopScreenUpdate update) override { mTopScreenUpdate = std::move(update); }
  bool TopScreenPageEdges() const override { return mPages.Drawn() == Oot3dKorTopScreenPage::Full; }
  bool SavestateCapturePending() const override {
    return mPages.Pending() || (mFileSelect && mFileSelect->Pending()) || (mGameplay && mGameplay->Pending()) ||
           (mRain && mRain->Pending());
  }

  void ImageMounted(NativeA32Process &process) override {
    uint32_t word = 0;
    if (!process.Memory().Read32(kOot3dKorMtx44Frustum, &word) ||
        word != kOot3dKorMtx44FrustumFirstWord)
      throw std::runtime_error("OoT3D KOR adapter: the perspective frustum builder is not at its address");
    auto pcs = Oot3dKorTopScreenPages::GuestPcs();
    pcs.insert(pcs.end(), std::begin(kTopScreenUpdatePcs), std::end(kTopScreenUpdatePcs));
    mFileSelectPcs = TopScreenReframedFileSelect::HookPcs(kOot3dKorFileSelect);
    pcs.insert(pcs.end(), mFileSelectPcs.begin(), mFileSelectPcs.end());
    // SingleScreen's options for play itself: with its interface alone, and off
    // until the first frame has read them.
    if (mTopScreen) {
      for (const auto &hooks :
           {TopScreenGameplayRuntime::HookPcs(kOot3dKorGameplay), TopScreenRainAdapter::HookPcs(kOot3dKorRain)})
        pcs.insert(pcs.end(), hooks.begin(), hooks.end());
      mGameplay.emplace(process.Memory(), mLinkAnimations, kOot3dKorGameplay);
      mRain.emplace(process.Memory(), kOot3dKorRain);
      SetGameplayOptions({});
    }
    std::sort(pcs.begin(), pcs.end());
    pcs.erase(std::unique(pcs.begin(), pcs.end()), pcs.end());
    // Where the game comes back to from a draw the composition follows: what
    // the adapter adds there must not leave that draw open.
    mReturnPcs.clear();
    for (const auto scopes : {kOot3dKorPicaComposition.UiViews, kOot3dKorPicaComposition.AtmosphereScopes})
      for (const auto &scope : scopes)
        if (std::binary_search(pcs.begin(), pcs.end(), scope.Return)) mReturnPcs.push_back(scope.Return);
    mMemory = &process.Memory();
    mFileSelect.emplace(process.Memory(), kOot3dKorFileSelect,
                        [this, &guest = process.Memory()](uint32_t entry, bool begins) {
                          return ObserveFileSelect(guest, entry, begins);
                        });
    process.SetNativeFunctionCallback(
        [](uint32_t pc, oot3d::recomp::a32::GuestState &state, oot3d::recomp::a32::MemoryBus &memory,
           oot3d::recomp::a32::ExecutionResult *result, void *user) {
          auto &session = *static_cast<Oot3dKorTitleSession *>(user);
          if (session.mComposition != nullptr &&
              std::find(session.mReturnPcs.begin(), session.mReturnPcs.end(), pc) != session.mReturnPcs.end())
            session.mComposition->ObserveBlockEntry(pc, state, memory);
          if (std::find(std::begin(kTopScreenUpdatePcs), std::end(kTopScreenUpdatePcs), pc) !=
              std::end(kTopScreenUpdatePcs))
            return session.mTopScreenUpdate ? session.mTopScreenUpdate(pc, state, result)
                                            : session.UpdatePhotoCamera(pc, state, memory, result);
          // SingleScreen's options for play itself: places of their own.
          if (session.mGameplay && session.mGameplay->ShouldObserve(pc))
            return session.mGameplay->Execute(pc, state, result, nullptr);
          if (session.mRain && session.mRain->ShouldObserve(pc)) return session.mRain->Execute(pc, state, result, nullptr);
          // It shares two places with the pages, which are play's.
          auto &files = *session.mFileSelect;
          if ((session.mShown || files.Pending()) &&
              std::find(session.mFileSelectPcs.begin(), session.mFileSelectPcs.end(), pc) !=
                  session.mFileSelectPcs.end() &&
              files.Execute(pc, state, result, nullptr))
            return true;
          return session.mPages.Execute(pc, state, memory, result);
        },
        this, std::move(pcs));
  }

private:
  // Photo mode's free camera without the TopScreen interface, which otherwise
  // has it beside its own camera.
  bool UpdatePhotoCamera(uint32_t pc, oot3d::recomp::a32::GuestState &state, oot3d::recomp::a32::MemoryBus &memory,
                         oot3d::recomp::a32::ExecutionResult *result) const {
    if (pc != kOot3dKorTopScreenHud.Camera.Update || !mFreeCamera ||
        !ApplyOot3dFreeCameraView(*mFreeCamera, memory, state.r[0], state.r[1]))
      return false;
    state.r[15] = state.r[14];
    *result = {oot3d::recomp::a32::ExitKind::Branch, state.r[14], oot3d::recomp::a32::FallbackReason::None, pc};
    return true;
  }
  // The choice between the game and its Master Quest, from its panels' coming
  // to their leaving.
  static bool VersionChoiceShown(oot3d::recomp::a32::MemoryBus &memory) {
    uint32_t lane = 0, owner = 0;
    uint8_t phase = 0, variant = 0;
    return memory.Read32(kOot3dKorInterfaceGround, &lane) && lane != 0U &&
           memory.Read32(kOot3dKorVersionChoice, &owner) && owner != 0U &&
           memory.Read8(owner + kOot3dKorVersionChoicePhase, &phase) && phase >= 3U && phase <= 8U &&
           memory.Read8(owner + kOot3dKorVersionChoiceVariant, &variant) && variant == 1U;
  }
  std::optional<ScenePlayerPlacement> ReadPlayer(uint32_t play) const {
    uint32_t actor = 0;
    std::array<uint32_t, 3> bits{};
    uint16_t yaw = 0;
    if (!mMemory->Read32(play + kOot3dKorPlayPlayer, &actor) || actor == 0U) return std::nullopt;
    for (uint32_t axis = 0; axis < bits.size(); ++axis)
      if (!mMemory->Read32(actor + kOot3dKorActorPosition + axis * 4U, &bits[axis])) return std::nullopt;
    if (!mMemory->Read16(actor + kOot3dKorActorYaw, &yaw)) return std::nullopt;
    ScenePlayerPlacement placement;
    for (size_t axis = 0; axis < bits.size(); ++axis) {
      placement.Position[axis] = std::bit_cast<float>(bits[axis]);
      if (!std::isfinite(placement.Position[axis])) return std::nullopt;
    }
    placement.Yaw = static_cast<float>(static_cast<int16_t>(yaw)) * (180.0F / 32768.0F);
    return placement;
  }
  // What the file select draws of the interface keeps its 5:3 canvas, and the
  // lower screen's part is drawn without its ground: the sky is behind it.
  bool ObserveFileSelect(NativeA32Memory &memory, uint32_t entry, bool begins) {
    const auto &code = kOot3dKorFileSelect;
    if (entry == code.GlViewport || entry == code.SceneDraw || entry == code.PassStage5 ||
        entry == code.PresentationDraw)  // which the composition knows itself
      return false;
    uint32_t cursor = 0;
    if (mComposition == nullptr || !memory.Read32(kOot3dKorPicaCommandListCursor, &cursor)) return false;
    const bool interface = entry == code.PauseUiDraw;
    if (begins) {
      if (interface && (!memory.Read32(kOot3dKorInterfaceGround, &mGround) || !memory.Write32(kOot3dKorInterfaceGround, 1U)))
        return false;
      mComposition->BeginUi(cursor);
    } else {
      mComposition->EndUi(cursor, entry);
      if (interface) memory.Write32(kOot3dKorInterfaceGround, mGround);
    }
    return true;
  }

  Oot3dNativePicaCompositionTracker *mComposition = nullptr;
  NativeA32SceneViewProbe *mSceneView = nullptr;
  std::shared_ptr<DevFreeCamera> mFreeCamera;
  Oot3dRumbleEventTracker mRumble;
  NativeA32Memory *mMemory = nullptr;
  std::vector<uint32_t> mReturnPcs;
  Oot3dKorTopScreenPages mPages;
  std::optional<TopScreenReframedFileSelect> mFileSelect;
  std::vector<uint32_t> mFileSelectPcs;
  bool mTopScreen = false;
  std::filesystem::path mLinkAnimations;
  std::optional<TopScreenGameplayRuntime> mGameplay;
  std::optional<TopScreenRainAdapter> mRain;
  bool mShown = false;
  uint32_t mGround = 0U;
  TopScreenUpdate mTopScreenUpdate;
};

} // namespace

std::unique_ptr<TitleSession> CreateOot3dKorTitleSession() {
  return std::make_unique<Oot3dKorTitleSession>();
}

} // namespace Oot3dNativeGame
