// SingleScreen's options for play and its 3D rain in OoT3D KOR: the code
// EUR's profile runs, at this compilation's blocks and with their registers.
#include "oot3d_kor_title_contracts.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
using namespace Oot3dNativeGame;
using GuestState = oot3d::recomp::a32::GuestState;
constexpr const auto &kCode = kOot3dKorGameplay;
constexpr const auto &kRain = kOot3dKorRain;
constexpr uint32_t kPlay = 0x01000000U, kPlayer = 0x01100000U, kInput = 0x01104000U, kTarget = 0x01105000U;
constexpr uint32_t kArrow = 0x01106000U, kScale = 0x01107000U, kReticle = 0x01108000U, kModel = 0x01109000U;
constexpr uint32_t kSlots = 0x0110A000U, kTimers = 0x0110B000U, kWeb = 0x0110C000U;
constexpr uint32_t kStack = 0x02008000U, kMatrix = 0x02004000U, kView = kPlay + 0x188U;
constexpr uint32_t kRollAction = 0x8AU, kRunAction = 0x6CU;

void Check(bool condition, const char *message) {
  if (condition) return;
  std::cerr << message << '\n';
  std::exit(1);
}
uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }

struct Guest {
  NativeA32Memory Memory;
  TopScreenGameplayRuntime Play{Memory, {}, kCode};
  TopScreenRainAdapter Rain{Memory, kRain};
  oot3d::recomp::a32::ExecutionResult Result{};

  Guest() {
    std::string error;
    const auto map = [&](const char *name, uint32_t base, size_t size) {
      Check(Memory.MapRegion({name, base, size, true, false, {}}, &error), "cannot map the guest");
    };
    map("sines", 0x004E7000U, 0x3000U);
    map("play state", 0x00510000U, 0x1000U);
    map("time", 0x00527000U, 0x1000U);
    map("rolls", 0x00548000U, 0x1000U);
    map("save", 0x00595000U, 0x2000U);
    map("play", kPlay, 0x10000U);
    map("actors", kPlayer, 0x10000U);
    map("stack", 0x02000000U, 0x10000U);
    W32(kCode.PlayStatePointer, kPlay);
    W32(kPlay + 0x20ACU, kPlayer);
    W8(kPlay + 0x100U, 3U);
    W8(kPlay + 0x101U, 2U);
    W32(kCode.SaveContext + 4U, 1U);  // child
    W16(kCode.SaveContext + 0x44U, 0x30U);
    W32(kCode.RollActionTable, kRollAction);
  }
  void W8(uint32_t a, uint8_t v) { Check(Memory.Write8(a, v), "a byte was not written"); }
  void W16(uint32_t a, uint16_t v) { Check(Memory.Write16(a, v), "a halfword was not written"); }
  void W32(uint32_t a, uint32_t v) { Check(Memory.Write32(a, v), "a word was not written"); }
  void F(uint32_t a, float v) { W32(a, Bits(v)); }
  uint32_t R32(uint32_t a) {
    uint32_t v = 0;
    Check(Memory.Read32(a, &v), "a word was not read");
    return v;
  }
  float RF(uint32_t a) { return std::bit_cast<float>(R32(a)); }
  bool Run(uint32_t pc, GuestState &state) {
    state.r[15] = pc;
    const bool taken = Play.Execute(pc, state, &Result, nullptr);
    if (taken) Check(Result.pc == state.r[15], "a branch and its state differ");
    return taken;
  }
  bool Weather(uint32_t pc, GuestState &state) {
    state.r[15] = pc;
    return Rain.Execute(pc, state, &Result, nullptr);
  }
  static GuestState State() {
    GuestState state;
    for (unsigned i = 0; i < 13U; ++i) state.r[i] = 0xAB000000U + i;
    state.r[13] = kStack;
    return state;
  }
  void Options(bool dash, bool reticle, bool putAway = false, bool landing = false) {
    TopScreenUiConfig config;
    config.QuickPutAway = putAway;
    config.LandingRollFix = landing;
    config.RollDash = dash;
    config.AimingReticle = reticle;
    Play.SetConfig(config);
  }
  // Player_Update with A held, its query answering that nothing blocks Link.
  void Update() {
    auto state = State();
    state.r[0] = kPlayer;
    state.r[1] = kPlay;
    Check(Run(kCode.DashStateEntry, state) && state.r[15] == 0x0031BE24U && state.r[14] == 0x003532C4U &&
              state.r[0] == kPlay && Play.Pending(),
          "Player_Update did not ask whether Link is blocked");
    state.r[0] = 0U;
    Check(!Run(kCode.DashStateEntry, state) && state.r[0] == kPlayer && state.r[1] == kPlay && !Play.Pending(),
          "Player_Update lost its arguments");
  }
};

void Hooks() {
  const auto play = TopScreenGameplayRuntime::HookPcs(kCode);
  Check(play.size() == 11U && std::is_sorted(play.begin(), play.end()) && play.front() != 0U,
        "the hooks of the options");
  // An option with no hook is not there.
  auto less = kCode;
  less.QuickPutAwayDelay = 0U;
  Check(TopScreenGameplayRuntime::HookPcs(less).size() == 10U, "a hook at 0");
  Check(TopScreenRainAdapter::HookPcs(kRain).size() == 4U, "the hooks of the rain");
  // EUR's are what they were.
  const auto eur = TopScreenGameplayRuntime::HookPcs(TopScreenGameplayCode{});
  const auto fixed = TopScreenGameplayRuntime::HookPcs();
  Check(std::equal(eur.begin(), eur.end(), fixed.begin(), fixed.end()), "EUR's hooks changed");
}

void PutAway() {
  Guest g;
  g.Options(false, false, true);
  auto state = Guest::State();
  state.r[8] = kSlots;
  const auto caller = state;
  Check(g.Run(kCode.QuickPutAwayDelay, state) && state.r[15] == 0x00474808U && state.r[0] == 1U &&
            state.r[4] == caller.r[4] && state.r[8] == kSlots && !g.Play.Pending(),
        "an item waits to be put away");
  Check(!g.Play.ShouldObserve(kCode.LandingRollSite) && !g.Play.ShouldObserve(kCode.LandingRollWebSite),
        "the landing roll came with it");
}

void Landing() {
  Guest g;
  g.Options(false, false, false, true);
  g.W8(kPlayer + 0x1B3U, 1U);  // child
  g.W32(kCode.LandingRollTable, 0x8CU);
  g.W32(kCode.LandingRollTable + 4U, 0x8DU);
  auto state = Guest::State();
  state.r[4] = kPlayer;
  state.r[5] = kTimers;
  state.r[11] = kPlay;
  g.W16(kTimers + 0x38U, 5U);
  const auto caller = state;
  Check(g.Run(kCode.LandingRollSite, state) && state.r[15] == 0x002F3EA4U && state.r[14] == 0x001A5978U &&
            state.r[0] == kPlayer + 0x254U && state.r[1] == kPlay && state.r[2] == 0x8DU && state.r[3] == 2U &&
            std::bit_cast<float>(state.vfp[0]) == 1.0F && std::bit_cast<float>(state.vfp[3]) == 8.0F && g.Play.Pending(),
        "the fall does not turn into a roll");
  for (unsigned i = 0; i < 13U; ++i) state.r[i] = 0xDEAD0000U + i;
  Check(g.Run(kCode.LandingRollSite, state) && state.r[15] == 0x001A5890U && state.r[4] == kPlayer &&
            state.r[11] == kPlay && state.r[13] == caller.r[13] && (g.R32(kTimers + 0x38U) & 0xFFFFU) == 0xFFFFU &&
            !g.Play.Pending() && g.Play.LandingRolls() == 1U && g.Play.LandingRollReturns() == 1U,
        "the fall does not end as the game ends it");
  // The Deku Tree's web.
  const auto web = [] {
    auto s = Guest::State();
    s.r[4] = kWeb;
    s.r[8] = kPlay + 0x2000U;
    return s;
  };
  g.W8(kWeb + 0x2C9U, 1U);
  g.W32(kPlayer + 0x284U, 0x8DU);
  state = web();
  Check(g.Run(kCode.LandingRollWebSite, state) && state.r[15] == 0x00249E50U && state.r[0] == kPlayer &&
            state.r[1] == 0x8DU && state.r[2] == kWeb && state.r[4] == kWeb && (state.cpsr >> 28U) == 8U,
        "the roll does not break the web");
  g.W32(kPlayer + 0x284U, kRunAction);
  state = web();
  Check(!g.Run(kCode.LandingRollWebSite, state) && state.r[2] == web().r[2], "a run breaks the web");
}

void Dash() {
  Guest g;
  g.Options(false, false);
  auto state = Guest::State();
  for (const auto pc : TopScreenGameplayRuntime::HookPcs(kCode))
    Check(!g.Play.ShouldObserve(pc) && !g.Run(pc, state), "an option that is off runs");
  g.Options(true, false);
  g.W32(kPlay + 0x14U, 1U);  // A
  g.W32(kPlayer + 0x284U, kRollAction);
  g.Update();
  Check(g.Play.ShouldObserve(kCode.DashNaviSite) && !g.Play.ShouldObserve(kCode.DashTurnSpeedSite),
        "the roll itself already runs faster");
  state = Guest::State();
  Check(g.Run(kCode.DashNaviSite, state) && state.r[15] == 0x001DA0C0U, "Navi stays out while Link dashes");
  // The roll's animation, scaled.
  state = Guest::State();
  state.r[4] = kPlayer;
  state.r[9] = kPlay;
  state.r[8] = 0x6DU;
  state.vfp[0] = Bits(2.0F);
  Check(g.Run(kCode.DashRollSpeedSite, state) && state.r[15] == 0x002F31A0U && state.r[14] == 0x002BB164U &&
            state.r[0] == kPlayer && state.r[1] == kPlay && std::bit_cast<float>(state.vfp[0]) == 2.0F * 1.425F,
        "the roll's animation keeps its speed");
  // A still held after it: Link runs on faster.
  g.W32(kPlayer + 0x284U, kRunAction);
  g.W16(kPlayer + 0x90U, 0x81U);
  g.Update();
  g.F(kInput + 0x21CU, 10.0F);
  g.W16(kTarget + 0x20U, 0xF000U);
  g.W16(kPlayer + 0x36U, 0x1000U);
  const auto moving = [] {
    auto s = Guest::State();
    s.r[4] = kPlayer;
    s.r[5] = kInput;
    s.r[8] = kTarget;
    return s;
  };
  state = moving();
  Check(g.Run(kCode.DashTurnSpeedSite, state) && state.r[15] == 0x003C2DACU && state.r[7] == 0xFFFFF000U &&
            state.r[0] == 0x2000U && std::bit_cast<float>(state.vfp[17]) == 10.0F * 1.35F &&
            state.r[6] == 0xAB000006U && state.r[9] == 0xAB000009U,
        "the turn does not leave the block's registers");
  g.W16(kPlayer + 0x36U, 0x7000U);
  state = moving();
  Check(g.Run(kCode.DashTurnSpeedSite, state) && state.r[15] == 0x003C2D90U && state.r[0] == 0x8000U,
        "a turn about does not brake");
  state = moving();
  Check(g.Run(kCode.DashMoveSpeedSite, state) && state.r[15] == 0x002AC7A8U && state.r[14] == 0x003C2D44U &&
            state.r[0] == kPlayer && g.RF(kPlayer + 0x6CU) == 10.0F * 1.35F &&
            (g.R32(kPlayer + 0x34U) >> 16U) == 0xF000U,
        "the run keeps its speed");
  // Released: the game's own again.
  g.W32(kPlay + 0x14U, 0U);
  state = Guest::State();
  Check(!g.Run(kCode.DashStateEntry, state) && !g.Play.ShouldObserve(kCode.DashMoveSpeedSite) &&
            !g.Play.ShouldObserve(kCode.DashNaviSite),
        "the dash goes on without A");
}

void Reticle() {
  Guest g;
  g.Options(false, true);
  // Sines of this compilation: 0 up and across, 1 ahead.
  for (uint32_t i = 0; i < 256U; ++i) g.F(kCode.SineTable + i * 16U + 4U, 1.0F);
  g.W8(kPlayer + 0x1A9U, 0xFU);  // slingshot
  g.W32(kPlayer + 0x1224U, kArrow);
  g.W16(kArrow, 0x16U);
  g.F(kArrow + 0x28U, 5.0F);
  g.F(kArrow + 0x2CU, 40.0F);
  auto state = Guest::State();
  for (int i = 0; i < 4; ++i) Check(!g.Run(kCode.ReticleEntry, state), "an unsteady aim is cast");
  const auto caller = state;
  Check(g.Run(kCode.ReticleEntry, state) && state.r[15] == 0x002B8AA4U && state.r[14] == 0x0015C9C8U &&
            state.r[0] == kPlay + 0xA98U && g.RF(state.r[1]) == 5.0F && g.RF(state.r[1] + 4U) == 40.0F &&
            g.RF(state.r[2] + 8U) == 6000.0F && g.Play.Pending(),
        "the aim is not cast ahead");
  const uint32_t hit = state.r[3];
  g.F(hit, 5.0F);
  g.F(hit + 4U, 40.0F);
  g.F(hit + 8U, 1000.0F);
  state.r[0] = 1U;
  Check(!g.Run(kCode.ReticleEntry, state) && state.r[13] == kStack && state.r[5] == caller.r[5] &&
            g.RF(kPlay + 0x210CU) == 1000.0F && g.RF(kPlay + 0x213CU) == 120.0F && g.Play.ReticleHits() == 1U,
        "the dot is not where the aim ends");
  // Its size: a scale of 1000/700, on the matrix this block keeps at sp + 8.
  state = Guest::State();
  state.r[5] = kReticle;
  state.r[9] = kScale;
  state.r[4] = 2U;
  state.r[10] = 1U;
  state.vfp[21] = Bits(1.0F);
  g.F(kReticle + 0x12CU, 0.5F);
  g.F(kScale + 0x50U, 1.0F);
  g.F(kScale + 0x38U, 3.0F);
  g.W32(kReticle + 8U + 0xB4U, kModel);
  for (uint32_t i = 0; i < 12U; ++i) g.F(kStack + 8U + i * 4U, 1.0F);
  Check(g.Run(kCode.ReticleScaleBlock, state) && state.r[15] == 0x00314310U && state.r[14] == 0x0015D164U &&
            state.r[0] == kModel && state.r[1] == kStack + 8U && state.r[7] == kReticle + 8U &&
            std::abs(g.RF(kStack + 8U) - 3.0F * 1000.0F / 700.0F) < 0.01F &&
            g.RF(kStack + 8U) == g.RF(kStack + 0x30U) && g.RF(kStack + 0x14U) == 1.0F && g.RF(kStack + 0x34U) == 1.0F &&
            (g.R32(kModel + 0xACU) & 0xFFU) == 1U,
        "the dot has another size");
}

void Rain() {
  Guest g;
  constexpr uint32_t kCamera = kPlay + 0x9000U, kStreaks = kPlay + 0x9200U, kSplashes = kPlay + 0x9400U,
                     kPolygon = kPlay + 0x9800U;
  g.W8(kPlay + 0x326FU, 10U);
  g.W32(kPlay + 0xA54U, kCamera);
  g.W32(kPlay + 0xA98U, 0x00ABCDEFU);
  g.W32(kPlay + 0x5BF4U, 7U);
  g.F(kPlay + 0x7F44U, 1.0F);
  g.W32(kPlay + 0x3378U, kStreaks);
  g.W32(kPlay + 0x3380U, kSplashes);
  g.W32(kStreaks + 0x1F8U, 64U);
  g.W32(kSplashes + 0x1F8U, 64U);
  g.F(kView + 0x34U, 100.0F);
  g.F(kView + 0x40U, 100.0F);
  g.F(kView + 0x44U, 100.0F);
  g.W32(kStack + 0x1E0U, 0xFEEDU);
  g.W16(kPolygon + 0xCU, 0x7FFFU);
  const auto weather = [] {
    auto s = Guest::State();
    s.r[4] = kPlay;
    s.thread_pointer = 0x1FF82000U;
    return s;
  };
  auto state = weather();
  Check(!g.Weather(kRain.WeatherBlock, state), "the rain that is off runs");
  g.Rain.SetConfig({true, 100U});
  Check(g.Weather(kRain.WeatherBlock, state), "the rain does not start");
  unsigned cells = 0;
  while (g.Result.pc == 0x002C5470U) {
    // The point is the third argument here.
    const uint32_t point = state.r[2];
    Check(state.r[0] == kPlay + 0xA98U && state.r[1] == point + 0xCU && state.r[13] == point &&
              state.r[14] == 0x002FC778U && g.RF(point + 4U) == 600.0F && g.Rain.Pending(),
          "the floor is asked for with other arguments");
    g.W32(state.r[1], kPolygon);
    state.vfp[0] = 0U;
    Check(g.Weather(kRain.WeatherBlock, state) && g.Result.pc == 0x0029B934U && state.r[0] == kPlay,
          "the water is not asked for");
    state.r[0] = 0U;
    Check(g.Weather(kRain.WeatherBlock, state), "the rain stops at the water");
    ++cells;
  }
  Check(cells == 4U && g.Result.pc == 0x0014AD1CU && state.r[0] == kPlay && state.r[1] == kView &&
            state.r[2] == 0xFEEDU && state.r[13] == kStack && state.r[14] == 0x002FC788U,
        "the game's own weather is not drawn after it");
  const auto drop = [&](uint32_t caller, float x, float y, float z) {
    const float m[12]{1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, z};
    for (uint32_t i = 0; i < 12U; ++i) g.F(kMatrix + i * 4U, m[i]);
    state.r[2] = kMatrix;
    state.r[14] = caller;
    return !g.Weather(kRain.Enqueue, state);
  };
  Check(drop(0x0014B0B4U, 10.0F, 50.0F, 60.0F) && !drop(0x0014B0B4U, 10.0F, -10.0F, 60.0F),
        "a streak falls through the floor");
  state.r[8] = kView;
  Check(g.Weather(kRain.SplashGate, state) && g.Result.pc == 0x0014B2DCU && (state.cpsr >> 28U) == 8U,
        "the splashes wait for Link's height");
  Check(drop(0x0014B484U, 20.0F, 0.0F, 60.0F) && g.RF(kMatrix + 0x1CU) == 2.0F, "a splash is not on the floor");
  Check(drop(0x00123456U, 500.0F, 0.0F, 500.0F), "another model of the game was dropped");
  Check(!g.Weather(kRain.WeatherReturn, state) && !g.Rain.Pending(), "the rain does not end");
}
} // namespace

int main() {
  Hooks();
  PutAway();
  Landing();
  Dash();
  Reticle();
  Rain();
  std::cout << "OoT3D KOR TopScreen gameplay tests passed\n";
}
