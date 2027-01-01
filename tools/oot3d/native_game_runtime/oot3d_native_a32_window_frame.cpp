// Native A32 window session: one frame of the loop and the renderer-side work it schedules.
#include "oot3d_native_a32_window_session.h"
#include "oot3d_dev_free_camera_guest.h"
#include "oot3d_overlay_acceptance_driver.h"
#include "fast/extension/visual_clock.h"
#include "fast/extension/presentation_freeze.h"
#include "fast/renderer3ds/pica_surface_debug.h"
#include "oot3d/renderer/ui_presentation_layout.h"
#include "oot3d_hud_button_labels.h"
#include "oot3d_native_room_shadow_shell.h"
#include "ship/config/Config.h"
#include "three_ds_touch_overlay_settings.h"
#if defined(__ANDROID__)
#include "android_host.h"
#endif

namespace Oot3dA32Window {

namespace {

uint64_t HashDiagnosticBytes(std::span<const uint8_t> bytes) noexcept {
  uint64_t hash = 14695981039346656037ULL;
  for (const uint8_t byte : bytes) {
    hash ^= byte;
    hash *= 1099511628211ULL;
  }
  return hash;
}

bool IsNativeFrontendOpaqueTargetInitializationDraw(
    const Oot3dNativeGame::Oot3dPicaDrawSubmission &draw) {
  const auto &state = draw.State;
  const auto &blend = state.OutputMerger.Blend;
  const auto &depth = state.OutputMerger.Depth;
  const bool hasTexture =
      std::any_of(state.Textures.begin(), state.Textures.end(),
                  [](const auto &texture) { return texture.Enabled; });
  // Native UI targets include rotated/padded storage outside the logical
  // viewport, so framebuffer dimensions cannot establish whether this copy
  // quad initializes the frontend canvas. The replacement blend/depth state
  // identifies that operation; its association with CommonBackground00's
  // target AND viewport is checked by the caller, preserving the scene clear.
  return !hasTexture && state.VertexInput.Indexed &&
         state.VertexInput.VertexCount == 4U &&
         state.OutputMerger.ColorWriteMask == 0x0FU &&
         state.OutputMerger.LogicOperation ==
             Oot3dNativeGame::Oot3dPicaLogicOperation::Copy &&
         blend.Enabled &&
         blend.SourceColor == Oot3dNativeGame::Oot3dPicaBlendFactor::One &&
         blend.DestinationColor ==
             Oot3dNativeGame::Oot3dPicaBlendFactor::Zero &&
         blend.SourceAlpha == Oot3dNativeGame::Oot3dPicaBlendFactor::One &&
         blend.DestinationAlpha ==
             Oot3dNativeGame::Oot3dPicaBlendFactor::Zero &&
         depth.TestEnabled && depth.WriteEnabled &&
         depth.Compare == Oot3dNativeGame::Oot3dPicaCompareFunction::Always;
}

Oot3dNativeGame::NativeGuestClockDeadlineResolution AdvanceGuestClockTo(
    Oot3dNativeGame::NativeA32Process &process,
    Oot3dNativeGame::NativeA32CtrHostServices &hostServices,
    Oot3dNativeGame::NativeA32ProcessRunResult &processResult,
    uint64_t deadline, uint32_t wholeAotBlockBudget) {
  auto resolution = Oot3dNativeGame::ResolveNativeGuestClockDeadline(
      hostServices.SystemTicks(), deadline);
  if (resolution.OvershootTicks != 0U) {
    return resolution;
  }
  while (processResult.Kind !=
         Oot3dNativeGame::NativeA32ProcessRunKind::Terminated) {
    const auto wakeTick = hostServices.NextSleepWakeTick();
    if (!wakeTick.has_value() || *wakeTick > deadline) {
      break;
    }
    const uint64_t currentTick = hostServices.SystemTicks();
    hostServices.AdvanceSystemTicks(
        *wakeTick > currentTick ? *wakeTick - currentTick : 0U);
    processResult = RunUntilGuestWait(process, wholeAotBlockBudget);
    RequireRunnableGuest(processResult);
    resolution = Oot3dNativeGame::ResolveNativeGuestClockDeadline(
        hostServices.SystemTicks(), deadline);
    if (resolution.OvershootTicks != 0U) {
      return resolution;
    }
  }
  resolution = Oot3dNativeGame::ResolveNativeGuestClockDeadline(
      hostServices.SystemTicks(), deadline);
  if (resolution.AdvanceTicks != 0U) {
    hostServices.AdvanceSystemTicks(resolution.AdvanceTicks);
  }
  return resolution;
}

// The hold rings (0x005CCA90): the D-pad picker's X clear and the shortcut
// row's A open. Black sectors, then the yellow fill, as free quads of the
// OcarinaPage texture under their layer-38 glyphs.
void AppendTopScreenDpadPickerHoldRings(
    const Oot3dNativeGame::Oot3dNativeUiLifecycleBridge &bridge,
    std::vector<oot3d::ui::UiPrimitive> &primitives) {
  const auto &clear = bridge.TopScreenDpadPickerCursor();
  const auto &open = bridge.TopScreenItemsShortcutCursor();
  if (clear.Count == 0U && open.Count == 0U) {
    return;
  }
  const auto texture = bridge.NativePauseSharedTextureIdentity(
      oot3d::ui::UiPauseSharedTextureSlot::OcarinaPage);
  if (!texture.has_value()) {
    return;
  }
  unsigned sourceQuad = 0U;
  for (const auto *ring : {&clear, &open}) {
    const unsigned count = std::min<unsigned>(ring->Count, ring->Quads.size());
    for (unsigned index = 0; index < count; ++index) {
      const auto &quad = ring->Quads[index];
      oot3d::ui::UiPrimitive primitive;
      primitive.subsystem = oot3d::ui::UiSubsystem::Items;
      primitive.role = oot3d::ui::UiPrimitiveRole::PauseCursor;
      primitive.owner_address = 0x005CCA90U;
      primitive.source_quad = sourceQuad++;
      primitive.texture = *texture;
      // 0x005CBD64's material: RGB is the vertex colour; alpha is the
      // filtered texel alpha (the opaque 425..426 line) times the vertex
      // alpha, scaled by 2 and saturated.
      primitive.texture_alpha_only = true;
      primitive.texture_alpha_scale = ring->TextureAlphaScale;
      primitive.color = quad.Color;
      primitive.layer = 37U;
      std::array<oot3d::ui::UiVertex, 4> corners{};
      float left = quad.Vertices[0].X, right = left;
      float top = quad.Vertices[0].Y, bottom = top;
      for (std::size_t corner = 0; corner < corners.size(); ++corner) {
        const auto &vertex = quad.Vertices[corner];
        corners[corner] = {vertex.X, vertex.Y, vertex.U, vertex.V};
        left = std::min(left, vertex.X);
        right = std::max(right, vertex.X);
        top = std::min(top, vertex.Y);
        bottom = std::max(bottom, vertex.Y);
      }
      primitive.destination = {left, top, right - left, bottom - top};
      primitive.corners = corners;
      primitives.push_back(std::move(primitive));
    }
  }
}

} // namespace

bool NativeA32WindowSession::RunFrame() {
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
  if(controlConfigRuntime) Oot3dNativeGame::DriveOverlayAcceptance(presentationFrameCount,*controlConfigRuntime);
#endif
  auto &process = *processStorage;
  auto &uiLifecycleBridge = *uiLifecycleBridgeStorage;
  auto &window = *windowPointer;
  auto &api = *apiPointer;
  auto &preparationScreen = *preparationScreenStorage;
  auto &ocarinaText = *ocarinaTextStorage;
  auto &n64UiRenderer = *n64UiRendererStorage;
  auto &inGameMenu = *inGameMenuStorage;
  auto &picaSemanticTrace = *picaSemanticTraceStorage;
  auto &presentationScheduler = *presentationSchedulerStorage;
  auto &realtimePacer = *realtimePacerStorage;
  const auto phaseBeforeFrame = phaseTiming.Values();
  const double nestedGuestBeforeFrame = phaseTiming.GuestInsidePicaSubmitSeconds;
  const double guestClockBeforeFrame = phaseTiming.GuestClockSeconds;
  // PERF profile: the frame's waits and (profile runs) its guest work, as
  // deltas of these, for the benchmark window and its longest frame.
  const auto waitsBeforeFrame = FrameWaitValues();
  const uint64_t vblanksBeforeFrame = vblankCount;
  const auto processTimingBeforeFrame = launch.ProfileA32Runtime
      ? process.TimingStats() : Oot3dNativeGame::NativeA32ProcessTimingStats{};
  const auto ctrTimingBeforeFrame = launch.ProfileA32Runtime
      ? hostServicesStorage->RuntimeProfile() : Oot3dNativeGame::NativeA32CtrRuntimeProfile{};
  widescreenProjection.CurrentHostFrame =
      static_cast<uint32_t>(presentationFrameCount);
  WindowDemoFrameTiming frameTiming;
  // Input sampling waits come first. With parallel presentation the next
  // frame starts only once the previous one has ended (presented); then it
  // begins its renderer frame (frame slot fence and swapchain image
  // acquisition, where VSync waits) and only then pumps events and polls
  // input. Sampled before those waits, the input aged behind them: at 60 Hz
  // with VSync, 33 ms median parallel and 16 serial, now 8-10 ms at the same
  // frame rate (docs/TRIAEVUM_PARALLEL_PRESENTATION.md).
  // TRIAEVUM_INPUT_ADMISSION=1 keeps only the wait for the previous frame and
  // =0 restores the early sampling, for comparisons.
  // Admission policy (oot3d_native_input_admission.h): auto suspends it while
  // admitted refresh frames keep missing their presentation deadline.
  {
    const uint64_t paced = admittedRefreshFramesPaced.load(std::memory_order_acquire);
    const uint64_t late = admittedRefreshFramesLate.load(std::memory_order_acquire);
    inputAdmission.ObserveRefreshFrames(paced - admittedRefreshFramesPacedSeen,
                                        late - admittedRefreshFramesLateSeen);
    admittedRefreshFramesPacedSeen = paced;
    admittedRefreshFramesLateSeen = late;
    const uint64_t overlappedPaced =
        overlappedRefreshFramesPaced.load(std::memory_order_acquire);
    const uint64_t overlappedLate =
        overlappedRefreshFramesLate.load(std::memory_order_acquire);
    inputSampleDelay.ObserveRefreshFrames(
        overlappedPaced - overlappedRefreshFramesPacedSeen,
        overlappedLate - overlappedRefreshFramesLateSeen);
    overlappedRefreshFramesPacedSeen = overlappedPaced;
    overlappedRefreshFramesLateSeen = overlappedLate;
  }
  const bool frameAdmitted = inputAdmission.BeginFrame();
  if (frameAdmitted) inputSampleDelay.Reset();
  const bool lateInputSample = frameAdmitted && inputAdmissionLateSampling;
  if (frameAdmitted) {
    const auto inFlightWaitStart = std::chrono::steady_clock::now();
    renderStream.WaitForFramesInFlight(0U);
    framesInFlightWaitSeconds += SecondsSince(inFlightWaitStart);
  }
  const bool windowFrameReady = PrepareNextWindowDemoFrame(hostArgs, window, timing, frameTiming);
  // PrepareNextWindowDemoFrame pumped the window's events.
  windowResponsiveness->Pumped(std::chrono::steady_clock::now());
  if (!windowFrameReady) {
    return true;
  }
  // Main-thread work of this presentation, reported to the performance hint
  // session without the admission wait and any input sample delay.
  const auto mainWorkStart = std::chrono::steady_clock::now();
  std::chrono::steady_clock::duration mainWorkIdle{};
  // The SDL events just pumped are the physical input this frame polls.
  auto inputPumpTime = std::chrono::steady_clock::now();
  const auto requestedPresentationPolicy =
      Fast::Extension::ResolvePresentationPacingPolicy(
          Fast::Extension::GraphicsSettingsRuntime::Instance()
              .Snapshot()
              .FrameRate);
  if (Fast::Extension::PresentationPacingPolicyChanged(
          presentationPacingPolicy, requestedPresentationPolicy)) {
    const auto requestedCompositionPolicy =
        ResolveFrameCompositionPolicy(requestedPresentationPolicy);
    const bool previousInterpolationEnabled = guestInterpolationEnabled;
    const bool requestedInterpolationEnabled =
        Oot3dNativeGame::ShouldUseNativeVisualInterpolation(
            frameRateContract,
            requestedCompositionPolicy.InterpolationEnabled());
    const bool compositionModeChanged =
        guestCompositionPolicy.Interpolation !=
            requestedCompositionPolicy.Interpolation ||
        guestCompositionPolicy.FixedSampleMultiplier !=
            requestedCompositionPolicy.FixedSampleMultiplier;
    presentationPacingPolicy = requestedPresentationPolicy;
    guestCompositionPolicy = requestedCompositionPolicy;
    guestInterpolationEnabled = requestedInterpolationEnabled;
    renderStream.Submit([&, requestedPresentationPolicy,
                         requestedCompositionPolicy,
                         requestedInterpolationEnabled,
                         previousInterpolationEnabled,
                         compositionModeChanged] {
    frameCompositionPolicy = requestedCompositionPolicy;
    realtimePacer.Configure(requestedPresentationPolicy.Enabled &&
                                !hostArgs.ThroughputBenchmark,
                            requestedPresentationPolicy.TargetRateHz);
    visualSampleCadence.Configure(
        frameCompositionPolicy.FixedMultiplier()
            ? frameCompositionPolicy.FixedSampleMultiplier
            : 0U);
    visualInterpolationEnabled = requestedInterpolationEnabled;
    if (compositionModeChanged) {
      ++visualContinuityEpoch;
    }
    if (previousInterpolationEnabled != visualInterpolationEnabled) {
      preparedVisualTransition.Reset();
      visualContinuityTracker = {};
      previousVisualFrame.reset();
      latestVisualFrame.reset();
      latestVisualTransitionContinuous = false;
      visualSampleCadence.Reset();
    }
    });
  }
  const uint32_t presentationPeriodMicroseconds =
      presentationPacingPolicy.Enabled && presentationPacingPolicy.TargetRateHz != 0U &&
              !hostArgs.ThroughputBenchmark
          ? 1000000U / presentationPacingPolicy.TargetRateHz
          : 0U;
  inputSampleDelay.Configure(presentationPeriodMicroseconds);
  if (presentationPeriodMicroseconds != 0U) {
    const std::chrono::nanoseconds period(
        static_cast<int64_t>(presentationPeriodMicroseconds) * 1000);
    if (!mainPerformanceHintTried) {
      mainPerformanceHintTried = true;
      (void)mainPerformanceHint.Open(
          {Oot3dNativeGame::NativePerformanceHintSession::CurrentThreadId()}, period);
    }
    mainPerformanceHint.UpdateTarget(period);
  }
  const auto presentationTime = std::chrono::steady_clock::now();
  renderStream.Submit([&, presentationTime] {
    realtimePacer.ObservePresentation(presentationTime);
  });
  const double presentationElapsedSeconds =
      hostArgs.FixedDeltaSeconds > 0.0
          ? hostArgs.FixedDeltaSeconds
          : std::chrono::duration<double>(presentationTime -
                                          lastPresentationTime)
                .count();
  lastPresentationTime = presentationTime;
  const auto presentationStateBeforeFrame = presentationScheduler.CaptureState();
  // The in-game menu holds the game (UX decision 3b): while it is open the
  // presentation clock does not run, so no guest refresh is due (no game
  // time, input, audio or physics) and the frame presents the last scene
  // again at the interpolation sample it last showed, with the menu over it.
  // Decided from the menu as the previous frame left it, so a frame never
  // changes its mind halfway; closing resumes from the same clock phase.
  // With the menu closed this is the unchanged schedule.
  // TRIAEVUM_FREEZE_FRAME=N (diagnostic, default off): from guest refresh N
  // on the game is held as by the menu; the last guest frame is presented
  // again (presentation_freeze.h).
  // N counts the guest refreshes after the first presented frame (the
  // loaded state's own count is the base).
  static const uint64_t freezeAfter = Fast::Extension::PresentationFreezeFrame();
  static uint64_t freezeBase = ~0ULL;
  if (freezeAfter != 0U && freezeBase == ~0ULL) freezeBase = frameCount;
  const uint64_t freezeFrame = freezeAfter != 0U ? freezeBase + freezeAfter : 0U;
  static bool freezeReported = false;
  if (freezeFrame != 0U && frameCount >= freezeFrame && !freezeReported) {
    freezeReported = true;
    std::fprintf(stderr, "[freeze] guest held at frame %llu (base %llu, +%llu), presentation %llu\n",
                 static_cast<unsigned long long>(frameCount), static_cast<unsigned long long>(freezeBase),
                 static_cast<unsigned long long>(freezeAfter), static_cast<unsigned long long>(runFrameCount));
  }
  const bool guestHeld = inGameMenu.HoldsGame() || (freezeFrame != 0U && frameCount >= freezeFrame);
  const auto presentationStep =
      guestHeld ? Oot3dNativeGame::NativePresentationStep{}
                : presentationScheduler.Advance(presentationElapsedSeconds);
  const uint32_t guestRefreshesDue = presentationStep.GuestRefreshesDue;
  const float visualInterpolationAlpha =
      guestHeld ? heldVisualInterpolationAlpha
                : static_cast<float>(std::clamp(presentationStep.InterpolationAlpha, 0.0, 1.0));
  heldVisualInterpolationAlpha = visualInterpolationAlpha;
  // The host audio policy (docs/TRIAEVUM_AUDIO_SETTINGS.md): the window's
  // focus for "Mute when unfocused", and the preview tone of a volume change
  // made while the menu holds the game (no game sound runs then). The tone is
  // the host's own, played through the same output gain; it is queued only
  // while the player's queue is short, so a held arrow never piles tones up.
  // A fixed-delta run queues game audio faster than real time, so there the
  // tone waits only for the previous tone of the hold to drain
  // (Ship::AudioPreviewToneMayQueue); game audio is untouched either way.
  if (!guestHeld) {
    previewToneQueueMark = -1;
  }
  if (const auto audioPolicy = audio != nullptr ? audio->GetOutputPolicy() : nullptr) {
#if !defined(__ANDROID__)
    audioPolicy->SetWindowFocused(SDL_GetKeyboardFocus() != nullptr);
#endif
    if (audioPolicy->TakePreviewRequest() && guestHeld && !launch.DisableAudio && audioPlayer != nullptr &&
        audioPlayer->IsInitialized() &&
        Ship::AudioPreviewToneMayQueue(audioPlayer->Buffered(), audioPlayer->GetSampleRate(),
                                       previewToneQueueMark, hostArgs.FixedDeltaSeconds > 0.0)) {
      const auto tone = Ship::GenerateAudioPreviewTone(static_cast<uint32_t>(audioPlayer->GetSampleRate()));
      audioPlayer->Play(reinterpret_cast<const uint8_t *>(tone.data()), tone.size() * sizeof(int16_t));
      previewToneQueueMark = audioPlayer->Buffered();
    }
  }
  // Effects that keep their own time (the grass wind and bending) hold with
  // the game, in the render order of this frame; false with the menu closed.
  renderStream.Submit([guestHeld] { Fast::Extension::VisualClock::Instance().SetHostHold(guestHeld); });
  ApplyTopScreenConfigSnapshot();
  // Gameplay rows a title implements itself (MM3D) come from the controls
  // owner; titles without such rows ignore them (OoT3D: TopScreen runtime).
  if (titleSession && titleTopScreenHud != nullptr) {
    const auto &options = activeTopScreenConfig;
    titleSession->SetGameplayOptions({.QuickPutAway = options.QuickPutAway,
                                      .LandingRoll = options.LandingRollFix,
                                      .RollDash = options.RollDash,
                                      .AimingReticle = options.AimingReticle,
                                      .Rain3d = options.Rain3d,
                                      .Rain3dDensityPercent = options.Rain3dDensityPercent});
  } else if (titleSession && controlConfigRuntime) {
    const auto controls = controlConfigRuntime->Snapshot().Config;
    titleSession->SetGameplayOptions({.QuickPutAway = controls.QuickPutAway, .RollDash = controls.RollDash});
  }
  ApplyPhotoModeHud();
  uiLifecycleBridge.BeginHostFrame(
      static_cast<uint32_t>(presentationFrameCount));
  if (topScreenTextureOverrideRuntime.has_value()) {
    topScreenTextureOverrideRuntime->Observe(uiLifecycleBridge);
  }

  uint32_t width = std::max<uint32_t>(1, window.GetWidth());
  uint32_t height = std::max<uint32_t>(1, window.GetHeight());
#if defined(__APPLE__)
  // SDL window dimensions are points on macOS. Render into drawable pixels;
  // pointer mapping keeps using the unchanged logical window size.
  const auto framebufferScale = ImGui::GetIO().DisplayFramebufferScale;
  if (framebufferScale.x >= 1.0f && framebufferScale.x <= 4.0f &&
      framebufferScale.y >= 1.0f && framebufferScale.y <= 4.0f) {
    width = static_cast<uint32_t>(std::lround(width * framebufferScale.x));
    height = static_cast<uint32_t>(std::lround(height * framebufferScale.y));
  }
#endif
  hdFonts.SetOutputHeight(height);
  UpdateScenePresentation();
#if defined(__APPLE__)
  // Input uses window points, but UI draws share the scene's drawable-pixel
  // viewport. Fitting them to the logical picture shrinks and displaces the
  // HUD and menus on Retina displays.
  const auto uiPicture = Fast::Extension::ResolvePresentationPicture(
      width, height, Fast::Extension::GraphicsSettingsRuntime::Instance().Snapshot().Aspect);
#else
  const auto &uiPicture = presentationPicture;
#endif
  // The presentation picture every UI canvas is fitted into this frame.
  const oot3d::ui::N64UiOutputRegion uiRegion{
      uiPicture.X, uiPicture.Y, uiPicture.Width, uiPicture.Height};
  phaseStart = std::chrono::steady_clock::now();
  Fast::Renderer3ds::SlowStepTrace hostStartSteps("host_frame_start");
  window.GetMouseStateManager()->StartFrame();
  hostStartSteps.Mark("mouse");
  gui->StartDraw();
  hostStartSteps.Mark("gui_start_draw");
  renderStream.Submit([&] { window.StartFrame(); });
  hostStartSteps.Mark("render_start_frame");
  phaseTiming.HostFrameStartSeconds += SecondsSince(phaseStart);
  // Developer qualification: scheduled settings take the F1 commit path
  // (applied, not persisted) before this frame is rendered.
  for (const auto *step : graphicsSettingsSchedule.TakeDue(runFrameCount)) {
    if (!step->Audio.is_null() || step->PreviewTone) {
      // Audio steps take the one owner's Preview path (applied, not saved),
      // the same call a dragged F1 slider makes.
      const auto audioPolicy = audio != nullptr ? audio->GetOutputPolicy() : nullptr;
      if (audioPolicy == nullptr)
        throw std::runtime_error("audio settings schedule step at frame " +
                                 std::to_string(step->Frame) +
                                 " has no audio output owner");
      if (!step->Audio.is_null()) {
        auto block = Ship::SerializeAudioOutputSettings(audioPolicy->Settings());
        block.merge_patch(step->Audio);
        audioPolicy->Preview(Ship::ParseAudioOutputSettings(block));
      }
      if (step->PreviewTone) audioPolicy->RequestPreview();
      const auto applied = audioPolicy->Settings();
      std::fprintf(stderr,
                   "TRIAEVUM_AUDIO_SETTINGS_SCHEDULE frame=%u master=%d muted=%d "
                   "mute_unfocused=%d preview_tone=%d target_gain_q16=%u revision=%llu\n",
                   step->Frame, applied.MasterVolume, applied.Muted ? 1 : 0,
                   applied.MuteWhenUnfocused ? 1 : 0, step->PreviewTone ? 1 : 0,
                   audioPolicy->TargetGainQ16(),
                   static_cast<unsigned long long>(audioPolicy->Revision()));
    }
    if (step->Graphics.is_null()) continue;
    auto &graphicsSettings = Fast::Extension::GraphicsSettingsRuntime::Instance();
    const auto current = graphicsSettings.Snapshot();
    const auto decoded = Fast::Extension::DeserializeGraphicsSettings(
        Oot3dNativeGame::MergeScheduledGraphics(
            Fast::Extension::SerializeGraphicsSettings(current), step->Graphics),
        current);
    const auto applied = graphicsSettings.Apply(decoded.Value, false);
    std::fprintf(stderr,
                 "TRIAEVUM_GRAPHICS_SETTINGS_SCHEDULE frame=%u accepted=%d "
                 "decode_issues=%zu apply_issues=%zu\n",
                 step->Frame, applied.Accepted() ? 1 : 0,
                 decoded.Issues.size(), applied.Issues.size());
    if (decoded.UnsupportedFutureVersion || !applied.Accepted())
      throw std::runtime_error(
          "graphics settings schedule step at frame " +
          std::to_string(step->Frame) + " was rejected");
  }
  // The renderer frame begin; false when the frame ended early (no image
  // was acquired, or the guest waits for the preparation screen).
  Fast::Renderer3ds::PicaPreparationStatus preparationStatus{};
  const auto beginGuestFrame = [&](bool forceSynchronous) -> bool {
    const auto rendererFrameStart = std::chrono::steady_clock::now();
    CpuProbe::Scope cpuRendererStart(CpuProbe::Phase::RendererStart);
    const auto beginRendererFrame = [&, width, height,
                                     presentationSerial =
                                         presentationFrameCount] {
      api.UpdateFramebufferParameters(0, width, height, 1, false, true, true,
                                      true);
      if (titleRenderBackend != nullptr) {
        // Display settings are window operations: applied only by a frame
        // begun on the window's thread.
        titleRenderBackend->SetPresentationSettingsHeld(
            !renderStream.InSynchronousCommand());
      }
      const auto beginStart = std::chrono::steady_clock::now();
      api.StartFrame();
      workerFrameAcquireEnd = std::chrono::steady_clock::now();
      rendererStartFrameNanoseconds.fetch_add(
          static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
              workerFrameAcquireEnd - beginStart).count()),
          std::memory_order_relaxed);
      rendererStartFrames.fetch_add(1U, std::memory_order_relaxed);
      inputLatencyTrace.ObserveBegin(presentationSerial, beginStart,
                                     workerFrameAcquireEnd);
      rendererFrameSkipped = !api.HasActiveFrame();
      if (rendererFrameSkipped) {
        rendererFrameWasInactive.store(true);
        return;
      }
      picaPresentationScheduler.BeginPresentation(presentationSerial);
      api.StartDrawToFramebuffer(0, 1.0F);
      api.SetClearColor(0.0F, 0.0F, 0.0F, 1.0F);
      api.ClearFramebuffer(true, true);
      api.SetViewport(0, 0, static_cast<int>(width), static_cast<int>(height));
      api.SetScissor(0, 0, static_cast<int>(width), static_cast<int>(height));
    };
    // A frame begin may recreate targets (and so read back GPU copies into
    // guest memory) after a resize or a graphics settings change, may apply
    // display settings (window operations), and an inactive frame must not
    // advance the guest: those begin synchronously, on this thread.
    // Otherwise the guest goes on while the renderer finishes the previous
    // frame.
    const auto renderSettings = Fast::Extension::GraphicsSettingsRuntime::Instance()
                                    .SnapshotWithRevision()
                                    .Revision;
    const bool renderNativePresentation =
        Fast::Extension::GraphicsSettingsRuntime::Instance()
            .NativePresentationOverrideActive();
    const bool presentationTransactionActive =
        Fast::Extension::GraphicsSettingsRuntime::Instance()
            .PresentationStatus()
            .Phase != Fast::Extension::PresentationTransactionPhase::Idle;
    const bool previousRendererFrameInactive =
        rendererFrameWasInactive.exchange(false);
    const bool synchronousFrameBegin =
        forceSynchronous ||
        renderStream.CurrentMode() ==
            Oot3dNativeGame::NativeRenderCommandStream::Mode::Inline ||
        presentationTransactionActive || previousRendererFrameInactive ||
        width != guestFrameBeginWidth ||
        height != guestFrameBeginHeight ||
        renderSettings != guestFrameBeginSettings ||
        renderNativePresentation != guestFrameBeginNativePresentation;
    guestFrameBeginWidth = width;
    guestFrameBeginHeight = height;
    guestFrameBeginSettings = renderSettings;
    guestFrameBeginNativePresentation = renderNativePresentation;
    bool rendererFrameActive = true;
    if (synchronousFrameBegin) {
      const uint64_t drainBefore = renderStream.Waits().DrainNanoseconds;
      renderStream.Run(beginRendererFrame);
      frameStartDrainSeconds +=
          static_cast<double>(renderStream.Waits().DrainNanoseconds - drainBefore) * 1.0e-9;
      ++synchronousFrameStarts;
      // The renderer is idle after Run: its frame state is readable.
      rendererFrameActive = !rendererFrameSkipped;
    } else {
      renderStream.Submit(beginRendererFrame);
    }
    if (!rendererFrameActive) {
      // A minimized or changing surface is not a guest/PICA failure. Keep events
      // and UI balanced, but do not consume guest time without an acquired frame.
      if (!presentationScheduler.Restore(presentationStateBeforeFrame, &error)) {
        throw std::runtime_error("cannot restore suspended presentation clock: " + error);
      }
      gui->EndDraw();
      inputLatencyTrace.DiscardPending(presentationFrameCount);
      renderStream.Submit([&] { window.EndFrame(); }, true);
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      renderStream.Submit([&] { realtimePacer.ResetDeadline(); });
      lastPresentationTime = std::chrono::steady_clock::now();
      return false;
    }
    preparationStatus = programPreparation != nullptr
        ? programPreparation->PreparationStatus()
        : Fast::Renderer3ds::PicaPreparationStatus{};
    if (preparationScreen.HoldsGuest(preparationStatus,
                                     std::chrono::steady_clock::now())) {
      // The guest waits for the initial preparation: its clock does not run
      // and the frame shows the progress instead of a game image.
      if (!presentationScheduler.Restore(presentationStateBeforeFrame, &error)) {
        throw std::runtime_error("cannot restore the presentation clock during preparation: " + error);
      }
      preparationScreen.Draw(preparationStatus);
      gui->EndDraw();
      inputLatencyTrace.DiscardPending(presentationFrameCount);
      renderStream.Submit([&] { window.EndFrame(); }, true);
      const auto holdNow = std::chrono::steady_clock::now();
      if (preparationHeartbeat->Due(holdNow)) {
        std::fprintf(stderr,
                     "TRIAEVUM_PREPARATION_PROGRESS prepared=%zu parts=%zu upscaler_ready=%u "
                     "longest_unpumped_ms=%.0f\n",
                     preparationStatus.PreparedParts, preparationStatus.Parts,
                     preparationStatus.UpscalerReady ? 1U : 0U,
                     windowResponsiveness->LongestGapSeconds() * 1000.0);
      }
      // The screen redraws at a low rate (about 20 per second) while the
      // workers prepare; the window's messages are taken meanwhile.
      if (pumpWindowEvents) {
        Oot3dNativeGame::PumpedSleepUntil(rendererFrameStart + std::chrono::milliseconds(50),
                                          std::chrono::milliseconds(10), pumpWindowEvents);
      } else {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
      }
      renderStream.Submit([&] { realtimePacer.ResetDeadline(); });
      lastPresentationTime = std::chrono::steady_clock::now();
      lastCompletedFrameTime = lastPresentationTime;
      return false;
    }
    phaseTiming.RendererFrameStartSeconds += SecondsSince(rendererFrameStart);
    cpuRendererStart.Stop();
    return true;
  };
  if (lateInputSample) {
    // Synchronous, so the image is acquired when the input is sampled; the
    // frame's events are pumped again for it.
    if (!beginGuestFrame(true)) return true;
    window.HandleEvents();
    inputPumpTime = std::chrono::steady_clock::now();
  }
  // Auto admission without admission: sample the refresh frame's input as late
  // as its measured slack allows (NativeInputSampleDelayController).
  if (!frameAdmitted && guestRefreshesDue != 0U &&
      inputAdmission.Mode() == Oot3dNativeGame::NativeInputAdmissionMode::Auto) {
    const uint32_t delayMicroseconds = inputSampleDelay.DelayMicroseconds();
    if (delayMicroseconds != 0U) {
      const auto sleepStart = std::chrono::steady_clock::now();
      std::this_thread::sleep_for(std::chrono::microseconds(delayMicroseconds));
      window.HandleEvents();
      inputPumpTime = std::chrono::steady_clock::now();
      mainWorkIdle += inputPumpTime - sleepStart;
    }
  }
  const auto inputPhaseStart = std::chrono::steady_clock::now();
  // F5 saves the game moment and F8 loads the last state; with Shift, the
  // settings are saved beside it / applied from it.
  const bool quickSaveKeyDown = window.IsKeyDown(Ship::KbScancode::LUS_KB_F5);
  const bool quickLoadKeyDown = window.IsKeyDown(Ship::KbScancode::LUS_KB_F8);
  const bool shiftDown = window.IsKeyDown(Ship::KbScancode::LUS_KB_SHIFT) ||
                         window.IsKeyDown(Ship::KbScancode::LUS_KB_RSHIFT);
  if (quickLoadKeyDown && !quickLoadKeyWasDown) {
    savestateLibrary->Request(
        {Oot3dNativeGame::SavestateRequestKind::Load, shiftDown, {}});
  } else if (quickSaveKeyDown && !quickSaveKeyWasDown) {
    savestateLibrary->Request(
        {Oot3dNativeGame::SavestateRequestKind::Save, shiftDown, {}});
  }
  quickSaveKeyWasDown = quickSaveKeyDown;
  quickLoadKeyWasDown = quickLoadKeyDown;
  const bool lowerScreenKeyDown = window.IsKeyDown(Ship::KbScancode::LUS_KB_F3);
  if (lowerScreenKeyDown && !lowerScreenKeyWasDown)
    lowerScreenSize = Oot3dNativeGame::NextLowerScreenSize(lowerScreenSize);
  lowerScreenKeyWasDown = lowerScreenKeyDown;
  bool nativeFrontendTouchEnabled = ResolveTouchInputEnabled();
  nativeCandidateDispatch.TopScreenHostTouchPage = nativeFrontendTouchEnabled;
  uint32_t topScreenNativeGameMode = UINT32_MAX;
  const bool topScreenGameplayInputMode =
      process.Memory().Read32(nativeGameModeAddress, &topScreenNativeGameMode) &&
      Oot3dNativeGame::IsTopScreenGameplayInputMode(topScreenNativeGameMode);
  picaCompositionDomain =
      topScreenGameplayInputMode
          ? Oot3dNativeGame::Oot3dPicaCompositionDomain::Scene
          : Oot3dNativeGame::Oot3dPicaCompositionDomain::Unknown;
  bool topScreenStartRoutingEligible =
      uiLifecycleBridge.NativeGameplayPresentationActive() &&
      topScreenGameplayInputMode &&
      Oot3dNativeGame::IsTopScreenStartRoutingMode(topScreenNativeGameMode);
  Oot3dNativeGame::NativeAimProfileTransform aimProfileTransform;
  if (nativeCandidateDispatch.TopScreenUiProfile || TitleTopScreenHudShown()) {
    const auto topScreenAim =
        Oot3dNativeGame::ResolveTopScreenCStickAimPolicy(
            activeTopScreenConfig);
    aimProfileTransform.RightStickScale = topScreenAim.SpeedMultiplier;
    aimProfileTransform.RightStickSmoothingCoefficient =
        Oot3dNativeGame::ResolveTopScreenCStickSmoothingCoefficient(
            activeTopScreenConfig.FreeCameraSmoothing);
    aimProfileTransform.RightStickInvertX = topScreenAim.InvertX;
    aimProfileTransform.RightStickInvertY = topScreenAim.InvertY;
  }
  // The in-game menu withholds the game's input like an ImGui window; F1
  // (or the menu bar) owns the input over it and closes it.
  const auto f1Window = gui->GetGuiWindow("OOT3D Graphics");
  const bool imGuiOwnsInput =
      gui->GetMenuOrMenubarVisible() || (f1Window != nullptr && f1Window->IsVisible());
  const bool hostGuiVisible =
      gui->GetMenuOrMenubarVisible() || gui->GetAnyGuiWindowVisible() || inGameMenu.IsOpen();
  // A touch maps through the rectangle the lower screen is drawn in on the
  // upper screen: Reframed's file interface on the left, else the relocated
  // menu's last placement (centred at native width, or widened).
  const auto &reframedViewport = Oot3dNativeGame::kReframedFileInterfaceViewport;
  const bool reframedTouch = nativeCandidateDispatch.ReframedFileSelect != nullptr &&
                             Oot3dNativeGame::TopScreenReframedFileSelect::Active(process.Memory());
  const auto topScreenTouchSurface =
      reframedTouch ? std::optional(Oot3dNativeGame::TopScreenTouchSurfaceForViewport(
                          reframedViewport[0], reframedViewport[1], reframedViewport[2], reframedViewport[3], 480))
                    : widescreenProjection.TopScreenLowerMenuTouchSurface;
  auto physicalInputFrame =
      PollNativeA32Input(window, presentationPicture, nativeFrontendTouchEnabled,
                         hostGuiVisible,
                         nativeCandidateDispatch.TopScreenUiProfile,
                         (nativeCandidateDispatch.TopScreenUiProfile || TitleTopScreenHudShown()) &&
                             activeTopScreenConfig.FreeCameraEnabled,
                         topScreenTouchSurface ? &*topScreenTouchSurface : nullptr,
                         lowerScreen,
                         *controlConfigRuntime, aimProfileTransform,
                         presentationElapsedSeconds,
                         guestRefreshesDue != 0U,
                         nativeControlPollingState);
  // A double tap on the game surface hands the view back to the game's camera.
  if (nativeControlPollingState.TouchCameraReleaseRequested) {
    nativeControlPollingState.TouchCameraReleaseRequested = false;
    nativeCandidateDispatch.TopScreenCamera.Camera.Active = false;
  }
#if defined(__ANDROID__)
  // Leaving the app (Home, another app, the screen off) is a pause through
  // the menu's hold: the menu opens, never closes from this, so the game
  // waits for the player when they come back. The renderer rebuilds the
  // lost surface meanwhile (gfx_vulkan_android_surface.cpp).
  if (TakeAndroidPauseRequest() && !inGameMenu.HoldsGame())
    nativeControlPollingState.Menu.Toggle = true;
#endif
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
  // A dev lab "menu" command replaces the host controls with its presses.
  {
    auto menuInput = devLabMenuDriving ? devLabMenuInput : nativeControlPollingState.Menu;
    ApplyScriptedMenuStep(menuInput);
    inGameMenu.Update(menuInput, imGuiOwnsInput, presentationElapsedSeconds);
  }
  // The lab's wheel is a delta for one menu update; the lab command advances
  // per guest refresh, this update per presented frame.
  devLabMenuInput.PointerWheel = 0.0F;
#else
  {
    auto menuInput = nativeControlPollingState.Menu;
    ApplyScriptedMenuStep(menuInput);
    inGameMenu.Update(menuInput, imGuiOwnsInput, presentationElapsedSeconds);
  }
#endif
  if (nativeControlPollingState.ScriptedMenu.PressesApplied != 0U && inGameMenu.IsOpen()) ++nativeControlPollingState.ScriptedMenu.OpenFrames;
  // The first-play help card, once per installation, when the game is first
  // shown (after the preparation screen) and no other host surface is up.
  if (!helpCardConsidered && (!helpCardEligible || (preparationScreen.Done() && !imGuiOwnsInput &&
                                                    !inGameMenu.IsOpen()))) {
    helpCardConsidered = true;
    if (helpCardEligible) inGameMenu.ShowFirstPlayHelpCard();
  }
  // L3+R3: the settings window, as F1 (the SDL key path toggles it there).
  if (nativeControlPollingState.SettingsToggleRequested && f1Window != nullptr) {
    f1Window->ToggleVisibility();
  }
  if (menuQuitRequested) {
    // The menu's Quit game: what the host owners still hold is written (a
    // graphics change F1 deferred, the window's own configuration), then the
    // normal exit path runs, which also clears the launch marker.
    Fast::Extension::GraphicsSettingsRuntime::Instance().SavePending();
    if (auto *context = Ship::Context::GetRawInstance(); context != nullptr && context->GetConfig() != nullptr)
      (void)context->GetConfig()->Save();
    std::fprintf(stderr, "TRIAEVUM_MENU_QUIT host settings flushed; closing the window\n");
    window.Close();
    return false;
  }
  if (physicalInputFrame.Exit || devLabQuit) {
    window.Close();
    return false;
  }
  inputLatencyTrace.ObserveInput(presentationFrameCount, inputPumpTime,
                                 std::chrono::steady_clock::now(),
                                 visualInterpolationAlpha);
  if (!inputTimeline.Enabled()) {
    const uint32_t start = Oot3dNativeGame::NativeA32HidButtonMask(
        Oot3dNativeGame::NativeA32HidButton::Start);
    const bool physicalStartHeld =
        (physicalInputFrame.Hid.Buttons & start) != 0U;
    Oot3dNativeGame::ObserveNativeA32PolledButton(
        physicalStartHeld, nativeCandidateDispatch.StartButtonLatch);
    Oot3dNativeGame::ReleaseTopScreenStartRoutingLatch(
        physicalStartHeld, nativeCandidateDispatch.TopScreenStartRouting);
  }
  Oot3dNativeGame::NativeA32InputFrame inputFrame;
  phaseTiming.InputPollSeconds += SecondsSince(inputPhaseStart);
  if (!lateInputSample && !beginGuestFrame(false)) return true;
  phaseTiming.FrameStartSeconds += SecondsSince(phaseStart);
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
  // The developer lab advances at guest refresh boundaries; while the menu
  // holds the game there are none, so it advances once per presented frame
  // (its menu presses, waits and captures keep working over the held game).
  if (guestHeld && devWarp != nullptr && devLab) UpdateDevLab(frameCount);
#endif
  const uint32_t guestRefreshIterations =
      std::max<uint32_t>(1U, guestRefreshesDue);
  for (uint32_t guestRefreshIndex = 0;
       guestRefreshIndex < guestRefreshIterations; ++guestRefreshIndex) {
    const bool advanceGuest = guestRefreshIndex < guestRefreshesDue &&
        !(freezeFrame != 0U && frameCount >= freezeFrame);
    const bool presentHostFrame =
        guestRefreshIndex + 1U == guestRefreshIterations;
    if (advanceGuest) {
      if (!SampleGuestRefreshInput(
              guestRefreshIndex,
              nativeFrontendTouchEnabled,
              topScreenNativeGameMode,
              topScreenStartRoutingEligible,
              physicalInputFrame,
              inputFrame)) {
        break;
      }
      if (!UpdateGuestServicesForRefresh(topScreenStartRoutingEligible, inputFrame)) {
        break;
      }
      RunGuestRefresh();
    }
    if (presentHostFrame) {
      PresentVisualFrame(presentationElapsedSeconds, visualInterpolationAlpha);
    }
    frameCount += advanceGuest ? 1U : 0U;
  }

  if (launch.ExtendedDiagnostics) {
    inputConsumerDiagnostics.Observe(process.Memory(), frameCount);
  }

  // The touch overlay's controls, drawn by the game over the whole window
  // (the overlay may place them beside the picture) with the HUD's content
  // for its buttons and cross.
  Oot3dNativeGame::TopScreenTouchControlsPresentation touchControls;
#if defined(__APPLE__)
  const oot3d::ui::N64UiOutputRegion windowRegion{0U, 0U, width, height};
#else
  const oot3d::ui::N64UiOutputRegion windowRegion{0U, 0U, std::max<uint32_t>(1, window.GetWidth()),
                                                  std::max<uint32_t>(1, window.GetHeight())};
#endif
  const float touchCanvasWidth =
      240.0F * static_cast<float>(windowRegion.Width) / static_cast<float>(windowRegion.Height);
  const auto touchAnchors = ThreeDsRecomp::Input::OverlayTouchAnchors().Snapshot();
  const bool drawsTouchControls = launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::TopScreen &&
                                  activeTopScreenConfig.TouchLayout &&
                                  ThreeDsRecomp::Input::AnyTouchAnchored(touchAnchors);
  if (titleTopScreenHud != nullptr)
    uiLifecycleBridge.SetTopScreenPausePageRedrawEdgePresentation(
        titleSession->TopScreenPageEdges()
            ? std::optional(Oot3dNativeGame::BuildTopScreenPauseEdgeGeometry(false, 0U, 0U, 0U, 0, 1.0F, 1.0F, false,
                                                                            false))
            : std::nullopt);
  for (std::size_t subsystemIndex = 0;
       subsystemIndex < oot3d::ui::kUiSubsystemCount; ++subsystemIndex) {
    const auto subsystem =
        static_cast<oot3d::ui::UiSubsystem>(subsystemIndex);
    const bool titleHud = titleTopScreenHud != nullptr;
    const bool topScreenProfile =
        launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::TopScreen || titleHud;
    if (topScreenProfile &&
        subsystem != oot3d::ui::UiSubsystem::GameplayHud &&
        subsystem != oot3d::ui::UiSubsystem::TouchControls) {
      continue;
    }
    // A page on the lower screen takes the corner the buttons are in.
    if (titleHud && (!TitleTopScreenHudShown() || lowerScreen.Visible)) continue;
    const bool topScreenPresentation = topScreenProfile;
    if (!topScreenPresentation && !uiLifecycleBridge.Runtime()
                                       .PlanFrame(subsystem)
                                       .run_host_presentation) {
      continue;
    }
    auto primitives =
        topScreenPresentation
            ? uiLifecycleBridge.BuildTopScreenPresentation(subsystem)
            : uiLifecycleBridge.BuildShadowPresentation(subsystem);
    if (topScreenPresentation &&
        subsystem == oot3d::ui::UiSubsystem::GameplayHud) {
      if (!titleHud) {
        Oot3dNativeGame::AppendTopScreenFreeCameraOptionPresentation(
            nativeCandidateDispatch.TopScreenCamera.Camera, primitives);
        AppendTopScreenDpadPickerHoldRings(uiLifecycleBridge, primitives);
        touchControls = Oot3dNativeGame::ExtractTopScreenTouchControls(primitives, activeTopScreenConfig,
                                                                       touchAnchors, touchCanvasWidth);
      }
      // The HUD's button labels as the glyphs of the bound inputs, in the
      // prompts of the device in use (labels the touch controls took are
      // gone already). Off (Original) or with touch, the HUD is untouched.
      if (controlConfigRuntime) {
        const auto prompts = controlConfigRuntime->ActivePromptSet();
        if (Oot3dNativeGame::TopScreenHudButtonGlyphsActive(activeTopScreenConfig.HudButtonLabels, prompts)) {
          // Native letters (the A ring's, the Items page's slot labels) are
          // covered where the presented native frame drew them: the record
          // read when that frame's draws were submitted, not the latest
          // guest state, which the presented frame lags.
          static const std::vector<Oot3dNativeGame::TopScreenHudLabelSlot> kNoLabels;
          const auto &presented = presentedNativeLabels;
          const bool hudComposed = uiLifecycleBridge.TopScreenComposedActionLetter().has_value();
          const auto canvas = Oot3d::Renderer::FitUiPresentationViewport(
              std::max<uint32_t>(1U, uiRegion.Width), std::max<uint32_t>(1U, uiRegion.Height), 400.0F, 240.0F);
          (void)Oot3dNativeGame::ApplyTopScreenHudButtonGlyphs(
              primitives,
              presented && hudComposed ? presented->ActionLetter
                                       : std::optional<Oot3dNativeGame::TopScreenHudLabelSlot>{},
              Oot3dNativeGame::ResolveTopScreenHudButtonGlyphs(prompts, controlConfigRuntime->Snapshot().Config),
              static_cast<float>(std::max<uint32_t>(1U, canvas.Height)) / 240.0F,
              presented ? presented->ItemsLabels : kNoLabels);
        }
      }
    }
    if (topScreenPresentation && subsystem == oot3d::ui::UiSubsystem::TouchControls) {
      ocarinaText.Append(primitives);
      // The ocarina's notes as the glyphs of the bound inputs: the song box's
      // notes in place, the native message staff's notes covered (read only).
      // Off (Original) or with touch, nothing is read and nothing changes.
      if (controlConfigRuntime) {
        const auto prompts = controlConfigRuntime->ActivePromptSet();
        if (Oot3dNativeGame::TopScreenHudButtonGlyphsActive(activeTopScreenConfig.HudButtonLabels, prompts)) {
          // The staff notes of the presented native frame (see the HUD's).
          static const std::vector<Oot3dNativeGame::TopScreenHudLabelSlot> kNoNotes;
          const auto &staffNotes = presentedNativeLabels ? presentedNativeLabels->StaffNotes : kNoNotes;
          const auto canvas = Oot3d::Renderer::FitUiPresentationViewport(
              std::max<uint32_t>(1U, uiRegion.Width), std::max<uint32_t>(1U, uiRegion.Height), 400.0F, 240.0F);
          (void)Oot3dNativeGame::ApplyTopScreenHudButtonGlyphs(
              primitives, std::nullopt,
              Oot3dNativeGame::ResolveTopScreenHudButtonGlyphs(prompts, controlConfigRuntime->Snapshot().Config),
              static_cast<float>(std::max<uint32_t>(1U, canvas.Height)) / 240.0F, staffNotes);
        }
      }
    }
    if (topScreenPresentation) {
      lastTopScreenPrimitivesBySubsystem[subsystemIndex] = primitives;
    }
    const auto canvasMode =
        topScreenPresentation
            ? oot3d::ui::N64UiCanvasMode::NativeTopScreen400x240
            : oot3d::ui::N64UiCanvasMode::Widescreen16x9;
    // Texture payloads are read from guest memory here; the renderer
    // only uploads them.
    auto preparedTextures = n64UiRenderer.PrepareTextures(primitives);
    renderStream.Submit([&, primitives = std::move(primitives), uiRegion,
                         canvasMode,
                         prepared = std::move(preparedTextures)]() mutable {
      if (rendererFrameSkipped) {
        n64UiRenderer.Stage(std::move(prepared));
        return;
      }
      if (!n64UiRenderer.Render(primitives, uiRegion, canvasMode,
                                std::move(prepared), &renderError)) {
        throw std::runtime_error("integrated N64 UI presentation failed: " +
                                 renderError);
      }
    });
  }
  if (titleSession && titleSession->HasButtonOverlay()) {
    const auto canvas = Oot3d::Renderer::FitUiPresentationViewport(
        std::max<uint32_t>(1U, uiRegion.Width), std::max<uint32_t>(1U, uiRegion.Height), 1280.f / 3.f, 240.f);
    // The same presentation policy as native gameplay HUD spans. Do not
    // blanket-hide dialogue/menu labels or change their native execution.
    const bool gameplayHudVisible = !photoModeHudHidden &&
        (!nativeCandidateDispatch.TopScreenUiProfile || activeTopScreenConfig.RenderHud);
    auto primitives = titleSession->ButtonOverlay(float(canvas.Height) / 240.f, gameplayHudVisible);
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
    if(std::getenv("TRIAEVUM_OVERLAY_ACCEPTANCE"))
      Oot3dNativeGame::ObserveOverlayAcceptanceNative(primitives.size(),titleSession->CompositionSummary());
#endif
    auto prepared = n64UiRenderer.PrepareTextures(primitives);
    renderStream.Submit([&, primitives = std::move(primitives), prepared = std::move(prepared), uiRegion]() mutable {
      if (rendererFrameSkipped) { n64UiRenderer.Stage(std::move(prepared)); return; }
      if (!n64UiRenderer.Render(primitives, uiRegion, oot3d::ui::N64UiCanvasMode::Widescreen16x9,
                                std::move(prepared), &renderError))
        throw std::runtime_error("native button overlay failed: " + renderError);
    });
  }
  // The game draws every anchored control in every scene, so a control never
  // switches between the overlay's art and the game's; the overlay draws its
  // own only while the game does not (touch layout off, layout editing).
  ThreeDsRecomp::Input::OverlayTouchAnchors().SetTitleDrawsControls(drawsTouchControls);
  // A shows the text's "next" on the controls: the textbox's own icon goes.
  nativeCandidateDispatch.TopScreenSuppressTextboxIcon =
      drawsTouchControls && touchAnchors[static_cast<std::size_t>(ThreeDsRecomp::Input::TouchAnchor::A)].Present;
  if (drawsTouchControls) {
    // The situation: the HUD's own fade, a native page or the HOME menu
    // taking touches, and whether the player did anything this frame.
    Oot3dNativeGame::TopScreenTouchContext touchContext;
    touchContext.Content = touchControls.Content;
    touchContext.HudAlpha = touchControls.HudAlpha;
    touchContext.HudExpected = activeTopScreenConfig.RenderHud;
    if (!Oot3dNativeGame::ReadTopScreenTouchSituation(process.Memory(),
                                                      nativeFrontendTouchEnabled || inGameMenu.IsOpen(),
                                                      &touchContext.Situation))
      touchContext.Situation = Oot3dNativeGame::TopScreenTouchSituation::Gameplay;
    touchContext.Active = physicalInputFrame.Hid.Buttons != 0U || physicalInputFrame.Hid.CirclePadX != 0 ||
                          physicalInputFrame.Hid.CirclePadY != 0 || physicalInputFrame.Hid.TouchPressed ||
                          nativeControlPollingState.GameplayTouchLookOwned;
    Oot3dNativeGame::AdvanceTopScreenTouchSkin(touchSkinState, touchContext, presentationElapsedSeconds);
    Oot3dNativeGame::TopScreenTouchSkinInput skin;
    skin.Anchors = touchAnchors;
    skin.CanvasWidth = touchCanvasWidth;
    skin.HeldButtons = physicalInputFrame.Hid.Buttons;
    constexpr float kStick = static_cast<float>(ThreeDsRecomp::Input::kNativeStickMaximum);
    skin.CirclePadX = static_cast<float>(physicalInputFrame.Hid.CirclePadX) / kStick;
    skin.CirclePadY = static_cast<float>(physicalInputFrame.Hid.CirclePadY) / kStick;
    const auto &overlaySettings = ThreeDsRecomp::Input::OverlayTouchSettings();
    if (overlaySettings.Present()) skin.Opacity = static_cast<float>(overlaySettings.Values().OpacityPercent) / 100.0F;
    Oot3dNativeGame::AppendTopScreenTouchSkin(skin, touchSkinState, touchControls.Primitives);
  } else {
    touchControls.Primitives.clear();
  }
  if (!touchControls.Primitives.empty()) {
    auto touchTextures = n64UiRenderer.PrepareTextures(touchControls.Primitives);
    renderStream.Submit([&, primitives = std::move(touchControls.Primitives), windowRegion,
                         prepared = std::move(touchTextures)]() mutable {
      if (rendererFrameSkipped) {
        n64UiRenderer.Stage(std::move(prepared));
        return;
      }
      if (!n64UiRenderer.Render(primitives, windowRegion, oot3d::ui::N64UiCanvasMode::RegionShape,
                                std::move(prepared), &renderError)) {
        throw std::runtime_error("touch controls presentation failed: " + renderError);
      }
    });
  }
  // The in-game menu draws last in the UI domain, over the HUD and the
  // native text, on a canvas of the picture's own shape so its dim covers
  // the picture and a phone's long screen is used whole.
  if (inGameMenu.IsOpen()) {
    auto menuPrimitives = inGameMenu.BuildPresentation();
    auto menuTextures = n64UiRenderer.PrepareTextures(menuPrimitives);
    renderStream.Submit([&, primitives = std::move(menuPrimitives), uiRegion,
                         prepared = std::move(menuTextures)]() mutable {
      if (rendererFrameSkipped) {
        n64UiRenderer.Stage(std::move(prepared));
        return;
      }
      if (!n64UiRenderer.Render(primitives, uiRegion, oot3d::ui::N64UiCanvasMode::RegionShape,
                                std::move(prepared), &renderError)) {
        throw std::runtime_error("in-game menu presentation failed: " + renderError);
      }
    });
  }

  phaseStart = std::chrono::steady_clock::now();
  CpuProbe::Scope cpuPresent(CpuProbe::Phase::Present);
  Fast::Renderer3ds::SlowStepTrace presentSteps("present");
  // The first frames render under the preparation screen.
  preparationScreen.Draw(preparationStatus);
  gui->EndDraw();
  presentSteps.Mark("gui_end_draw");
  renderStream.Submit([&, width, height,
                       presentationSerial = presentationFrameCount,
                       admittedRefreshFrame = frameAdmitted && guestRefreshesDue != 0U,
                       overlappedRefreshFrame = !frameAdmitted && guestRefreshesDue != 0U,
                       forcedScreenshot = std::exchange(pendingForcedScreenshot, {})] {
    if (!forcedScreenshot.empty()) screenshotState.ForcedPath = forcedScreenshot;
    if (rendererFrameSkipped) {
      capturedTemporalSample.reset();
      window.EndFrame();
      realtimePacer.ResetDeadline();
      inputLatencyTrace.DiscardPending(presentationSerial);
      return;
    }
    MaybeWriteFramebufferScreenshot(
        hostArgs, api, width, height,
        static_cast<uint32_t>(presentationSerial), screenshotState,
        capturedTemporalSample ? &*capturedTemporalSample : nullptr);
    capturedTemporalSample.reset();
    const auto waitStart = std::chrono::steady_clock::now();
    if (realtimePacer.Enabled() && realtimePacer.TargetRateHz() != 0U) {
      // The render thread's work of this presentation: from the acquired
      // image to the pacing wait.
      const std::chrono::nanoseconds period(1000000000LL / realtimePacer.TargetRateHz());
      if (!workerPerformanceHintTried) {
        workerPerformanceHintTried = true;
        (void)workerPerformanceHint.Open(
            {Oot3dNativeGame::NativePerformanceHintSession::CurrentThreadId()}, period);
      }
      workerPerformanceHint.UpdateTarget(period);
      if (waitStart > workerFrameAcquireEnd) {
        workerPerformanceHint.ReportActual(
            std::chrono::duration_cast<std::chrono::nanoseconds>(waitStart - workerFrameAcquireEnd));
      }
    }
    CpuProbe::Scope cpuPacing(CpuProbe::Phase::Pacing);
    const uint64_t missesBeforeWait = realtimePacer.Stats().DeadlineMisses;
    realtimePacer.WaitForNextRefresh();
    if ((admittedRefreshFrame || overlappedRefreshFrame) && realtimePacer.Enabled()) {
      const bool late = realtimePacer.Stats().DeadlineMisses != missesBeforeWait;
      auto &lateCounter = admittedRefreshFrame ? admittedRefreshFramesLate
                                               : overlappedRefreshFramesLate;
      auto &pacedCounter = admittedRefreshFrame ? admittedRefreshFramesPaced
                                                : overlappedRefreshFramesPaced;
      if (late) lateCounter.fetch_add(1U, std::memory_order_relaxed);
      pacedCounter.fetch_add(1U, std::memory_order_release);
    }
    cpuPacing.Stop();
    const auto waitEnd = std::chrono::steady_clock::now();
    rendererTiming->PacingWaitSeconds +=
        std::chrono::duration<double>(waitEnd - waitStart).count();
    window.EndFrame();
    inputLatencyTrace.ObserveFrameEnd(presentationSerial, waitStart, waitEnd,
                                      std::chrono::steady_clock::now());
  }, true);
  presentSteps.Mark("render_end_frame");
  picaSemanticTrace.RecordFrameBoundary(
      presentationFrameCount, frameCount, guestRefreshesDue != 0U);
  phaseTiming.PresentSeconds += SecondsSince(phaseStart);
  cpuPresent.Stop();
  if (mainPerformanceHint.Active()) {
    const auto mainWork = std::chrono::steady_clock::now() - mainWorkStart - mainWorkIdle;
    mainPerformanceHint.ReportActual(
        std::chrono::duration_cast<std::chrono::nanoseconds>(mainWork));
  }
  ++presentationFrameCount;
  ++runFrameCount;
#if defined(__SWITCH__)
  gSwitchRuntimeHostFrames = runFrameCount;
  gSwitchRuntimeGuestFrames = frameCount;
  // Write once at the first frame and at most once more when a persistent
  // geometry is first observed. Periodic receipt writes would put
  // synchronous SD filesystem work directly in the presentation loop.
  if (runFrameCount == 1U || !gSwitchPicaGeometryCacheObserved) {
    const auto wholeAotStats =
        Oot3dNativeGame::GetOot3dCompiledFunctionStats();
    gSwitchWholeAotBlockLimitExits =
        wholeAotStats.WholeAotBlockLimitExits;
    const auto picaBackend = api.GetNativePicaBackendStats();
    gSwitchPicaGeometryCacheEnabled =
        picaBackend.GeometryCacheEnabled;
    gSwitchPicaGeometryPersistentDraws =
        picaBackend.GeometryPersistentDraws;
    gSwitchPicaGeometryPersistentUploads =
        picaBackend.GeometryPersistentUploads;
    gSwitchPicaGeometryRegistryEntries =
        picaBackend.GeometryRegistryEntries;
    gSwitchPicaGeometryCacheObserved =
        gSwitchPicaGeometryPersistentDraws != 0U &&
        gSwitchPicaGeometryPersistentUploads != 0U &&
        gSwitchPicaGeometryRegistryEntries != 0U;
    if (runFrameCount == 1U || gSwitchPicaGeometryCacheObserved) {
      WriteSwitchBootStage("runtime_running");
    }
  }
#endif
  const auto completedFrameTime = std::chrono::steady_clock::now();
  if (!preparationScreen.Done()) {
    preparationScreen.ObserveFrame(
        std::chrono::duration<double, std::milli>(completedFrameTime - lastCompletedFrameTime).count(),
        completedFrameTime);
    if (preparationScreen.Done()) {
      std::fprintf(stderr,
                   "TRIAEVUM_INITIAL_PREPARATION parts=%zu startup_seconds=%.3f wait_seconds=%.3f "
                   "first_frames=%u first_frames_seconds=%.3f\n",
                   preparationScreen.Parts(), preparationScreen.StartupSeconds(),
                   preparationScreen.WaitSeconds(),
                   preparationScreen.FirstFrames(), preparationScreen.FirstFramesSeconds());
      std::fprintf(stderr,
                   "TRIAEVUM_WINDOW_RESPONSIVENESS phase=preparation longest_unpumped_ms=%.0f pumps=%llu "
                   "wait_pumps=%llu\n",
                   windowResponsiveness->LongestGapSeconds() * 1000.0,
                   static_cast<unsigned long long>(windowResponsiveness->Pumps()),
                   static_cast<unsigned long long>(renderStream.Waits().WaitPumps));
    }
  }
  lastCompletedFrameTime = completedFrameTime;
  if (!benchmarkMeasurementStarted && preparationScreen.Done() &&
      runFrameCount >= hostArgs.BenchmarkWarmupFrames) {
    benchmark.MeasurementStart = completedFrameTime;
    benchmark.MeasurementEnd = completedFrameTime;
    benchmarkMeasurementStarted = true;
    if (cpuProbeRequested) CpuProbe::Thread.StartAt(CpuProbe::Read());
  } else if (benchmarkMeasurementStarted &&
             runFrameCount > hostArgs.BenchmarkWarmupFrames) {
    const auto currentPhases = phaseTiming.Values();
    std::array<double, 15> delta{};
    for (size_t i=0; i<delta.size(); ++i) {
      delta[i]=currentPhases[i]-phaseBeforeFrame[i];
      benchmark.PhaseSeconds[i]+=delta[i];
    }
    const double nestedGuest=phaseTiming.GuestInsidePicaSubmitSeconds-nestedGuestBeforeFrame;
    benchmark.NestedGuestSeconds+=nestedGuest;
    benchmark.GuestClockSeconds+=phaseTiming.GuestClockSeconds-guestClockBeforeFrame;
    const Oot3dNativeGame::PreBackendBudget budget{
      delta[0],delta[7],nestedGuest,delta[8],delta[2],delta[3],delta[5],delta[6]};
    if(budget.Valid()) benchmark.PreBackendTimes.RecordMilliseconds(budget.Total()*1000.0);
    else ++benchmark.InvalidPreBackendIntervals;
    // Present includes pacing. Visual presentation includes backend/replay.
    // Remove each inclusive scope once; keep unclassified host/UI work visible.
    const double envelope=std::chrono::duration<double>(completedFrameTime-benchmark.MeasurementEnd).count()
        -delta[4]-delta[11]-delta[13];
    benchmark.PreBackendEnvelopeTimes.RecordMilliseconds(envelope*1000.0);
    benchmark.UnattributedSeconds+=envelope-budget.Total();
    // PERF profile: the waits of this frame, and the frame with the longest
    // pre-backend time with what the guest did in it.
    auto frameWaits = FrameWaitValues();
    for (size_t i = 0; i < frameWaits.size(); ++i) {
      frameWaits[i] -= waitsBeforeFrame[i];
      benchmark.Waits[i] += frameWaits[i];
    }
    if (budget.Valid() && (!benchmark.LongestPreBackendFrame.Valid ||
                           budget.Total() > benchmark.LongestPreBackendFrame.PreBackendSeconds)) {
      auto& longest = benchmark.LongestPreBackendFrame;
      longest = {};
      longest.Valid = true;
      longest.RunFrame = runFrameCount;
      longest.WindowSeconds =
          std::chrono::duration<double>(completedFrameTime - benchmark.MeasurementStart).count();
      longest.PreBackendSeconds = budget.Total();
      longest.EnvelopeSeconds = envelope;
      longest.FrameSeconds =
          std::chrono::duration<double>(completedFrameTime - benchmark.MeasurementEnd).count();
      longest.NestedGuestSeconds = nestedGuest;
      longest.GuestClockSeconds = phaseTiming.GuestClockSeconds - guestClockBeforeFrame;
      longest.PhaseSeconds = delta;
      longest.Waits = frameWaits;
      longest.GuestRefreshes = vblankCount - vblanksBeforeFrame;
      if (launch.ProfileA32Runtime) {
        const auto now = process.TimingStats();
        const auto& before = processTimingBeforeFrame;
        longest.Profiled = true;
        longest.ProcessRunCalls = now.ProcessRunCalls - before.ProcessRunCalls;
        longest.DispatchCalls = now.DispatchCalls - before.DispatchCalls;
        longest.DispatchNanoseconds = now.DispatchNanoseconds - before.DispatchNanoseconds;
        for (size_t i = 0; i < longest.DispatchCallsByThread.size(); ++i) {
          longest.DispatchCallsByThread[i] = now.DispatchCallsByThread[i] - before.DispatchCallsByThread[i];
          longest.DispatchNanosecondsByThread[i] =
              now.DispatchNanosecondsByThread[i] - before.DispatchNanosecondsByThread[i];
        }
        longest.ClockDispatchCalls = now.ClockDispatchCalls - before.ClockDispatchCalls;
        longest.ClockDispatchNanoseconds = now.ClockDispatchNanoseconds - before.ClockDispatchNanoseconds;
        longest.SvcCalls = now.SvcCalls - before.SvcCalls;
        longest.SvcNanoseconds = now.SvcNanoseconds - before.SvcNanoseconds;
        for (size_t i = 0; i < longest.SvcCallsByImmediate.size(); ++i) {
          longest.SvcCallsByImmediate[i] = now.SvcCallsByImmediate[i] - before.SvcCallsByImmediate[i];
          longest.SvcNanosecondsByImmediate[i] =
              now.SvcNanosecondsByImmediate[i] - before.SvcNanosecondsByImmediate[i];
        }
        longest.PatchExitRequests = now.PatchExitRequests - before.PatchExitRequests;
        longest.WholeAotBlocksConsumed = now.WholeAotBlocksConsumed - before.WholeAotBlocksConsumed;
        const auto ctr = hostServicesStorage->RuntimeProfile();
        longest.RomFsStreamOpenCalls = ctr.RomFsStreamOpenCalls - ctrTimingBeforeFrame.RomFsStreamOpenCalls;
        longest.RomFsReadCalls = ctr.RomFsReadCalls - ctrTimingBeforeFrame.RomFsReadCalls;
        longest.RomFsReadBytes = ctr.RomFsReadBytes - ctrTimingBeforeFrame.RomFsReadBytes;
        longest.RomFsReadNanoseconds = ctr.RomFsReadNanoseconds - ctrTimingBeforeFrame.RomFsReadNanoseconds;
        longest.GspTriggerCalls = ctr.TriggerCommandQueueCalls - ctrTimingBeforeFrame.TriggerCommandQueueCalls;
        longest.GspTriggerNanoseconds =
            ctr.TriggerCommandQueueNanoseconds - ctrTimingBeforeFrame.TriggerCommandQueueNanoseconds;
        longest.GspCommandPackets = ctr.CommandPackets - ctrTimingBeforeFrame.CommandPackets;
      }
    }
    if (benchmarkFrameTimes) {
      auto phases = phaseTiming.Values();
      for (size_t i = 0; i < phases.size(); ++i)
        phases[i] = (phases[i] - phaseBeforeFrame[i]) * 1000.0;
      benchmark.SlowFrames.Record(runFrameCount, std::chrono::duration<double, std::milli>(
          completedFrameTime - benchmark.MeasurementEnd).count(), phases);
      benchmarkFrameTimes->RecordMilliseconds(
          std::chrono::duration<double, std::milli>(
              completedFrameTime - benchmark.MeasurementEnd).count());
    }
    benchmark.MeasurementEnd = completedFrameTime;
    ++benchmark.MeasuredFrames;
    if (cpuProbeRequested) benchmarkCpuPhases = CpuProbe::Thread.Snapshot();
  }
  for (const auto &action : launch.SavestateActions) {
    if (runFrameCount == static_cast<uint64_t>(action.RunFrame) + 1U) {
      savestateLibrary->Request(
          {action.Load ? Oot3dNativeGame::SavestateRequestKind::Load
                       : Oot3dNativeGame::SavestateRequestKind::Save,
           action.WithSettings, action.Path});
    }
  }
  ServiceSavestateRequests();
  {
    if (Oot3dNativeGame::ShouldCaptureNativeA32AutomatedState(
            launch.SaveStateFrameAvailable,
            automatedStateSaved || automatedStateSaveFailed, runFrameCount,
            launch.SaveStateFrame)) {
      const auto outcome =
          SaveState(launch.SaveStatePath, launch.SaveStateWithSettings);
      if (outcome == SaveStateOutcome::Saved) {
        automatedStateSaved = true;
        automatedStateSavedAtRunFrame = runFrameCount - 1U;
        automatedStateSavedAtGuestFrame = frameCount;
      } else if (outcome == SaveStateOutcome::Failed) {
        automatedStateSaveFailed = true;
      }
    }
  }
  ApplyWindowDemoFrameLimit(hostArgs, window, runFrameCount);
  return true;
}

// Places the lower screen of a title that keeps it, and says whether the
// pointer is the guest's stylus: on a menu, or over the corner while the
// player has the mouse released.
bool NativeA32WindowSession::ResolveTouchInputEnabled() {
  auto &memory = processStorage->Memory();
  if (!titleSession || !titleSession->ShowsLowerScreen())
    return ResolveNativeA32TouchInputEnabled(memory, *uiLifecycleBridgeStorage,
                                             nativeCandidateDispatch.TopScreenUiProfile);
  widescreenProjection.TitleHudShown = TitleTopScreenHudShown();
  const bool shown = widescreenProjection.TitleHudShown;
  titleSession->SetTopScreenShown(shown, titleTopScreenHudDescription);
  Oot3dNativeGame::TopScreenOcarinaState ocarina;
  if (shown && titleSession->TopScreenPageOpen(memory))
    lowerScreen = Oot3dNativeGame::kLowerScreenOnUpper;
  else if (const auto viewport = shown ? titleSession->TopScreenLowerViewport(memory) : std::nullopt)
    lowerScreen = Oot3dNativeGame::PlaceLowerScreenInUpper(*viewport, presentationPicture.Width,
                                                           presentationPicture.Height);
  // While the ocarina is played its staff is at the bottom, and nothing to touch.
  else if (shown && Oot3dNativeGame::ReadTopScreenOcarinaState(memory, &ocarina) && ocarina.Page != 0U)
    lowerScreen = {};
  else
    lowerScreen = Oot3dNativeGame::PlaceLowerScreen(titleSession->LowerScreen(memory), lowerScreenSize,
                                                    presentationPicture.Width, presentationPicture.Height);
  return lowerScreen.Operated || (lowerScreen.Visible && windowPointer->IsMouseCaptureReleased());
}

// Long enough for the game, which reads its input every second refresh, to see
// the tab touched or the button pressed.
static constexpr uint32_t kTitleHudTabTouchRefreshes = 8U;
// A page is open and takes input: 1 while it opens, 3 while it closes.
static constexpr uint32_t kTitlePageOpening = 1U;
static constexpr uint32_t kTitlePageUsed = 2U;

// The interface shown takes the view back when the player leaves it for the
// lower screen.
static void ReleaseTitleFreeCamera(NativeCandidateDispatchState &dispatch) {
  Oot3dNativeGame::ResetTopScreenFreeCameraGuestUpdate(&dispatch.TopScreenCamera);
  dispatch.TopScreenCamera.Camera.Active = false;
  dispatch.TopScreenExtendedCameraActive = false;
}

bool NativeA32WindowSession::UpdateTitleTopScreen(uint32_t pc, oot3d::recomp::a32::GuestState &state,
                                                  oot3d::recomp::a32::ExecutionResult *result) {
  const auto &hud = *titleTopScreenHud;
  auto &dispatch = nativeCandidateDispatch;
  auto &memory = processStorage->Memory();
  if (pc == hud.SongText.Update) return UpdateTitleTopScreenHud(state, result);
  const auto branch = [&](uint32_t target) {
    state.r[15] = target;
    *result = {oot3d::recomp::a32::ExitKind::Branch, target, oot3d::recomp::a32::FallbackReason::None, pc};
    return true;
  };
  // The angle is scaled only while the projection is built from it.
  if (pc == hud.ViewAngleRead) {
    if (titleViewAngle.has_value() && !memory.Write32(state.r[4] + 0x10U, *titleViewAngle))
      throw std::runtime_error("TopScreen camera FOV: no view");
    titleViewAngle.reset();
    return false;
  }
  // Photo mode's free camera takes the main camera's update, the interface
  // shown or not.
  if (pc == hud.Camera.Update && dispatch.DevFreeCamera != nullptr &&
      dispatch.TopScreenCamera.Phase == Oot3dNativeGame::TopScreenCameraGuestPhase::Idle &&
      Oot3dNativeGame::ApplyOot3dFreeCameraView(*dispatch.DevFreeCamera, memory, state.r[0], state.r[1]))
    return branch(state.r[14]);
  if (!TitleTopScreenHudShown()) {
    if (pc == hud.Camera.Update) ReleaseTitleFreeCamera(dispatch);
    return false;
  }
  if (pc == hud.SlotItem) {
    const auto item = Oot3dNativeGame::ResolveTopScreenDirectSlotItemGuest(
        memory, static_cast<uint8_t>(state.r[1]), dispatch.TopScreenItems.DirectItemId);
    if (!item.has_value()) return false;
    state.r[0] = *item;
    return branch(state.r[14]);
  }
  if (pc == hud.Camera.Update) {
    if (dispatch.TopScreenCamera.Phase == Oot3dNativeGame::TopScreenCameraGuestPhase::Idle) {
      uint16_t setting = 0U, index = 0U;
      uint32_t play = 0U;
      if (!memory.Read16(state.r[1] + 0x18AU, &setting) || !memory.Read16(state.r[1] + 0x1ACU, &index) ||
          !memory.Read32(state.r[1] + 0xD4U, &play))
        return false;
      dispatch.TopScreenCameraFov = Oot3dNativeGame::ResolveTopScreenCameraFovOwnership(
          {play, static_cast<int16_t>(setting), static_cast<int16_t>(index)});
    }
    return ExecuteTopScreenFreeCameraUpdate(hud.Camera, pc, true, memory, state, dispatch, result, nullptr);
  }
  if (pc == hud.CameraDistance) {
    if (!dispatch.TopScreenCamera.Camera.N64StyleZoom) return false;
    const auto scalar = Oot3dNativeGame::ResolveTopScreenCameraNormal1Scalar(
        state.vfp[0], dispatch.TopScreenCamera.Camera.ZoomPercent);
    uint16_t mode = 0U;
    if (!memory.Write32(state.r[5] + 0x124U, scalar.NativeValueBits) ||
        !memory.Write32(state.r[13] + hud.CameraDistanceStack, scalar.ContinuedValueBits) ||
        !memory.Read16(state.r[4] + 0x2AU, &mode))
      return false;
    state.vfp[0] = scalar.ContinuedValueBits;
    state.r[0] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mode)));
    return branch(static_cast<int16_t>(mode) > 0 && state.r[7] == 0U ? hud.CameraDistanceKeep
                                                                     : hud.CameraDistanceFollow);
  }
  if (pc == hud.ViewAngle) {
    const uint32_t address = state.r[4] + 0x10U;
    uint32_t angle = 0U;
    if (!dispatch.TopScreenCameraFov.Active || dispatch.TopScreenCameraFov.ValueAddress != address ||
        !memory.Read32(address, &angle))
      return false;
    const uint32_t resolved = std::bit_cast<uint32_t>(Oot3dNativeGame::ResolveTopScreenCameraFovDegrees(
        std::bit_cast<float>(angle), dispatch.TopScreenCamera.Camera.FovPercent));
    if (resolved != angle && memory.Write32(address, resolved)) titleViewAngle = angle;
  }
  return false;
}

void NativeA32WindowSession::ApplyTitleTopScreenHudActions(const Oot3dNativeGame::TopScreenDpadActionState &actions) {
  auto &dispatch = nativeCandidateDispatch;
  auto &direct = dispatch.TopScreenGameplayActionRuntime.DirectItem;
  if (!TitleTopScreenHudShown() && direct.ActiveItemId == 0U) return;
  std::string error;
  if (!Oot3dNativeGame::ConsumeTopScreenGameplayActions(
          *processStorage, actions, dispatch.TopScreenInput.ZrPressed || dispatch.TopScreenInput.ZlPressed,
          kTopScreenDirectCallReturn, &dispatch.TopScreenGameplayActionRuntime, &dispatch.TopScreenGameplayActions,
          &error, titleTopScreenHud->Actions))
    throw std::runtime_error("TopScreen gameplay action failed: " + error);
  dispatch.TopScreenItems.DirectItemId = direct.ActiveItemId;
}

bool NativeA32WindowSession::UpdateTitleTopScreenHud(oot3d::recomp::a32::GuestState &state,
                                                     oot3d::recomp::a32::ExecutionResult *result) {
  auto &memory = processStorage->Memory();
  auto &ocarinaText = *ocarinaTextStorage;
  auto &bridge = *uiLifecycleBridgeStorage;
  if (titleTopScreenHudSoundCaller.has_value()) {
    state = *titleTopScreenHudSoundCaller;
    titleTopScreenHudSoundCaller.reset();
    return false;
  }
  if (!ocarinaText.Pending()) {
    nativeCandidateDispatch.TopScreenInput = nativeCandidateDispatch.TopScreenInputClock.Advance();
    if (!TitleTopScreenHudShown()) {
      ocarinaText.Reset();
      return false;
    }
    bridge.SetTopScreenInputFrame(nativeCandidateDispatch.TopScreenInput);
    Oot3dNativeGame::TopScreenOcarinaGeometry geometry;
    std::string error;
    if (!bridge.ReadOcarinaGeometry(geometry, &error) || !ocarinaText.Prepare(geometry, &error))
      throw std::runtime_error("TopScreen song text preparation: " + error);
    if (const uint32_t sound = bridge.TakeOcarinaGuideSound(); sound != 0U && titleTopScreenHud->PlaySound != 0U) {
      // As PlayTopScreenUiSound: four registers and two words on the stack.
      titleTopScreenHudSoundCaller = state;
      state.r[13] = (state.r[13] - 8U) & ~7U;
      if (!memory.Write32(state.r[13], titleTopScreenHud->SoundGain) ||
          !memory.Write32(state.r[13] + 4U, titleTopScreenHud->SoundReverb))
        throw std::runtime_error("TopScreen ocarina guide sound: no stack");
      state.r[0] = sound;
      state.r[1] = 0U;
      state.r[2] = 4U;
      state.r[3] = titleTopScreenHud->SoundGain;
      state.r[14] = titleTopScreenHud->SongText.Update;
      state.r[15] = titleTopScreenHud->PlaySound;
      *result = {oot3d::recomp::a32::ExitKind::Branch, titleTopScreenHud->PlaySound,
                 oot3d::recomp::a32::FallbackReason::None, titleTopScreenHud->SongText.Update};
      return true;
    }
  }
  return ocarinaText.Execute(state, result, nullptr);
}

Oot3dNativeGame::TopScreenDpadActionState
NativeA32WindowSession::RouteTitleTopScreenHudInput(Oot3dNativeGame::NativeA32InputFrame &inputFrame) {
  using Oot3dNativeGame::NativeA32HidButton;
  using Oot3dNativeGame::TopScreenDpadAction;
  Oot3dNativeGame::TopScreenDpadActionState actions;
  if (titleTopScreenHud == nullptr) return actions;
  const uint32_t buttons = inputFrame.Hid.Buttons;
  const uint32_t pressed = buttons & ~nativeCandidateDispatch.PreviousTopScreenButtons;
  nativeCandidateDispatch.PreviousTopScreenButtons = buttons;
  auto &memory = processStorage->Memory();
  // A page on the upper screen covers what that screen says of the item under
  // the cursor: SELECT puts the description over the page.
  const uint32_t select = Oot3dNativeGame::NativeA32HidButtonMask(NativeA32HidButton::Select);
  if (Oot3dNativeGame::TopScreenItemDescriptionInputs description;
      TitleTopScreenHudShown() && titleSession->TopScreenPageOpen(memory) &&
      Oot3dNativeGame::ReadTopScreenItemDescriptionInputs(memory, &description)) {
    if (description.System > kTitlePageOpening) {
      // The options have one as well, in the message window: their rows and
      // buttons would cover it, so it waits until it is asked for.
      uint8_t message = 0U;
      if ((pressed & select) != 0U && titleTopScreenHud->MessageContext != 0U &&
          memory.Read8(titleTopScreenHud->MessageContext + titleTopScreenHud->MessageContextInserted + 0xF38U,
                       &message) &&
          message != 0U)
        titleTopScreenHudDescription = !titleTopScreenHudDescription;
    } else {
      (void)Oot3dNativeGame::UpdateTopScreenItemDescription(description, (pressed & select) != 0U,
                                                           titleTopScreenHudDescription);
    }
    if (Oot3dNativeGame::TopScreenItemDescriptionOwnsSelect(description)) inputFrame.Hid.Buttons &= ~select;
  } else {
    titleTopScreenHudDescription = false;
  }
  // Only in play: a page and the ocarina use the D-pad and the lower screen
  // themselves, and with that screen shown the pointer touches it.
  const bool shown = TitleTopScreenHudShown();
  const auto lowerScreen = titleSession->LowerScreen(memory);
  const bool play = shown && lowerScreen == Oot3dNativeGame::LowerScreenContent::Hud;
  uint32_t age = 0U;
  uint32_t items = 0U, gear = 0U, map = 0U;
  if (!memory.Read32(Oot3dNativeGame::TopScreenGuestAddress(0x0058795CU), &age) ||
      !memory.Read32(Oot3dNativeGame::TopScreenGuestAddress(0x0050672CU), &items) ||
      !memory.Read32(Oot3dNativeGame::TopScreenGuestAddress(0x00504484U), &gear) ||
      !memory.Read32(Oot3dNativeGame::TopScreenGuestAddress(0x00506CE8U), &map))
    return actions;
  // The tabs that open the pages are not on screen then: START opens the page
  // that was open last, as in the full profile. SELECT is the game's own, the
  // save page, unless the player has it show and hide the minimap.
  if (play && activeTopScreenConfig.SelectAction == Oot3dNativeGame::TopScreenSelectAction::MinimapToggle) {
    if ((pressed & select) != 0U) SetTopScreenSessionMinimapVisible(!activeTopScreenConfig.MinimapVisible);
    inputFrame.Hid.Buttons &= ~select;
  }
  Oot3dNativeGame::ObserveTopScreenStartRoutingPage(items != 0U, gear != 0U, map != 0U, titleTopScreenHudStart);
  Oot3dNativeGame::ApplyTopScreenStartRouting(inputFrame, shown, play,
                                              lowerScreen == Oot3dNativeGame::LowerScreenContent::Menu, true,
                                              titleTopScreenHudStart);
  if (!play) {
    titleTopScreenHudTabRefreshes = 0U;
    // START also closes a page, which the game leaves to B; the save page
    // knows it already.
    const uint32_t start = Oot3dNativeGame::NativeA32HidButtonMask(NativeA32HidButton::Start);
    const bool pageUsed = items == kTitlePageUsed || gear == kTitlePageUsed || map == kTitlePageUsed;
    if (shown && pageUsed && (pressed & inputFrame.Hid.Buttons & start) != 0U) {
      titleTopScreenHudCloseRefreshes = kTitleHudTabTouchRefreshes;
      Oot3dNativeGame::MarkTopScreenStartCloseGestureConsumed(titleTopScreenHudStart);
      inputFrame.Hid.Buttons &= ~start;
    }
    if (titleTopScreenHudCloseRefreshes != 0U) {
      --titleTopScreenHudCloseRefreshes;
      if (pageUsed) inputFrame.Hid.Buttons |= Oot3dNativeGame::NativeA32HidButtonMask(NativeA32HidButton::B);
    }
    return actions;
  }
  titleTopScreenHudCloseRefreshes = 0U;
  if (titleTopScreenHudStart.OpenRequested) titleTopScreenHudTabRefreshes = kTitleHudTabTouchRefreshes;
  Oot3dNativeGame::TopScreenDpadPhysicalState dpad;
  dpad.ChildLink = age != 0U;
  constexpr std::array kDirections{NativeA32HidButton::DpadUp, NativeA32HidButton::DpadDown,
                                   NativeA32HidButton::DpadLeft, NativeA32HidButton::DpadRight};
  for (std::size_t direction = 0U; direction < kDirections.size(); ++direction) {
    const auto mask = Oot3dNativeGame::NativeA32HidButtonMask(kDirections[direction]);
    dpad.Pressed[direction] = (pressed & mask) != 0U;
    dpad.Held[direction] = (buttons & mask) != 0U;
  }
  actions = Oot3dNativeGame::ResolveTopScreenDpadActions(activeTopScreenConfig, dpad);
  if (actions.WasPressed(TopScreenDpadAction::MinimapToggle))
    SetTopScreenSessionMinimapVisible(!activeTopScreenConfig.MinimapVisible);
  if (inputFrame.Hid.TouchPressed) return actions;
  const auto held = [&](ThreeDsRecomp::Input::Button button, TopScreenDpadAction action) {
    return ThreeDsRecomp::Input::IsButtonHeld(inputFrame, button) || actions.IsHeld(action);
  };
  const Oot3dNativeGame::TitleTopScreenHud::TouchPoint *touch = nullptr;
  if (titleTopScreenHudTabRefreshes != 0U) {
    --titleTopScreenHudTabRefreshes;
    using Page = Oot3dNativeGame::NativeA32TopScreenPage;
    touch = titleTopScreenHudStart.LastPage == Page::Gear  ? &titleTopScreenHud->Gear
            : titleTopScreenHudStart.LastPage == Page::Map ? &titleTopScreenHud->Map
                                                           : &titleTopScreenHud->Items;
  } else if (held(ThreeDsRecomp::Input::Button::Zr, TopScreenDpadAction::ItemZr)) touch = &titleTopScreenHud->ItemZr;
  else if (held(ThreeDsRecomp::Input::Button::Zl, TopScreenDpadAction::ItemZl)) touch = &titleTopScreenHud->ItemZl;
  else if (actions.IsHeld(TopScreenDpadAction::View)) touch = &titleTopScreenHud->View;
  else if (actions.IsHeld(TopScreenDpadAction::Ocarina)) touch = &titleTopScreenHud->Ocarina;
  if (touch != nullptr) {
    inputFrame.Hid.TouchPressed = true;
    inputFrame.Hid.TouchX = touch->X;
    inputFrame.Hid.TouchY = touch->Y;
  }
  return actions;
}

// The guest input of one refresh: touch and TopScreen routing state, the input timeline or the polled
// frame. False when the input asked to close the window.
bool NativeA32WindowSession::SampleGuestRefreshInput(
    const uint32_t &guestRefreshIndex,
    bool &nativeFrontendTouchEnabled,
    uint32_t &topScreenNativeGameMode,
    bool &topScreenStartRoutingEligible,
    Oot3dNativeGame::NativeA32InputFrame &physicalInputFrame,
    Oot3dNativeGame::NativeA32InputFrame &inputFrame) {
  auto &process = *processStorage;
  auto &uiLifecycleBridge = *uiLifecycleBridgeStorage;
  auto &window = *windowPointer;
  if (guestRefreshIndex != 0U) {
    nativeFrontendTouchEnabled = ResolveTouchInputEnabled();
    nativeCandidateDispatch.TopScreenHostTouchPage = nativeFrontendTouchEnabled;
    topScreenNativeGameMode = UINT32_MAX;
    const bool refreshedTopScreenGameplayInputMode =
        process.Memory().Read32(nativeGameModeAddress,
                                &topScreenNativeGameMode) &&
        Oot3dNativeGame::IsTopScreenGameplayInputMode(
            topScreenNativeGameMode);
    topScreenStartRoutingEligible =
        uiLifecycleBridge.NativeGameplayPresentationActive() &&
        refreshedTopScreenGameplayInputMode &&
        Oot3dNativeGame::IsTopScreenStartRoutingMode(topScreenNativeGameMode);
    picaCompositionDomain =
        refreshedTopScreenGameplayInputMode
            ? Oot3dNativeGame::Oot3dPicaCompositionDomain::Scene
            : Oot3dNativeGame::Oot3dPicaCompositionDomain::Unknown;
  }
  // Re-arm after any state restore: RestoreState replaces the memory
  // image, and the watch is diagnostic state that must not disappear with
  // it. Cheap when the trapped page set is unchanged.
  if (!rawCopyWatchRanges.empty() &&
      !process.Memory().RangeWatchActive()) {
    process.Memory().SetRangeWatch(rawCopyWatchRanges);
  }
  inputFrame = ResolveNativeA32GuestInput(
      physicalInputFrame, inputTimeline, frameCount, runFrameCount,
      nativeFrontendTouchEnabled, topScreenStartRoutingEligible,
      nativeCandidateDispatch.TopScreenUiProfile,
      nativeCandidateDispatch.StartButtonLatch,
      nativeCandidateDispatch.TopScreenStartRouting);
  if (nativeCandidateDispatch.TopScreenUiProfile &&
      Oot3dNativeGame::ApplyTopScreenVersionChoiceReveal(
          inputFrame, uiLifecycleBridge.NativeVersionChoiceAwaitingReveal(),
          uiLifecycleBridge.NativeVersionChoicePrompting(),
          nativeCandidateDispatch.TopScreenVersionChoiceReveal)) {
    uiLifecycleBridge.RevealNativeVersionChoice();
  }
  inputDiagnostics.Observe(inputFrame);
  if (inputFrame.Exit) {
    window.Close();
    return false;
  }
  return true;
}

// Before the guest runs a refresh: TopScreen input routing, the structural scenario, the guest clock to the
// next vblank, HID and DSP audio. False when the scenario closed the window.
bool NativeA32WindowSession::UpdateGuestServicesForRefresh(
    bool &topScreenStartRoutingEligible,
    Oot3dNativeGame::NativeA32InputFrame &inputFrame) {
  auto &hostServices = *hostServicesStorage;
  auto &process = *processStorage;
  auto &uiLifecycleBridge = *uiLifecycleBridgeStorage;
  auto &window = *windowPointer;
  auto &dspHle = *dspHleStorage;
  // Scripted runs only: a timeline's host_frame_delay_ms stalls the host to
  // stress the frame limiter; a live (unscripted) frame never carries it.
  if (inputFrame.Scripted && inputFrame.HostFrameDelayMs != 0U)
    std::this_thread::sleep_for(std::chrono::milliseconds(inputFrame.HostFrameDelayMs));
  QueueScriptedMenuPresses(inputFrame);
  const bool scriptedLowerScreen = (inputFrame.HostKeys & Oot3dNativeGame::kNativeHostKeyLowerScreen) != 0U;
  if (scriptedLowerScreen && !scriptedLowerScreenHeld)
    lowerScreenSize = Oot3dNativeGame::NextLowerScreenSize(lowerScreenSize);
  scriptedLowerScreenHeld = scriptedLowerScreen;
  UpdateDevFreeCamera(inputFrame);
  const uint32_t topScreenButtons = inputFrame.Hid.Buttons;
  const uint32_t topScreenPressed =
      topScreenButtons &
      ~nativeCandidateDispatch.PreviousTopScreenButtons;
  const auto topScreenButton =
      [](Oot3dNativeGame::NativeA32HidButton value) {
        return Oot3dNativeGame::NativeA32HidButtonMask(value);
      };
  Oot3dNativeGame::TopScreenDpadActionState topScreenDpadActions;
  Oot3dNativeGame::TopScreenOcarinaState ocarinaOwner;
  const bool ocarinaOwnsDpad = (nativeCandidateDispatch.TopScreenUiProfile || TitleTopScreenHudShown()) &&
      Oot3dNativeGame::ReadTopScreenOcarinaState(process.Memory(), &ocarinaOwner) &&
      ocarinaOwner.Active;
  // Gameplay D-pad mappings apply only while the native controller is in
  // gameplay (2); in the pause pages the D-pad navigates the native cursor.
  std::uint32_t topScreenController = 0U;
  const bool topScreenGameplayDpad =
      process.Memory().Read32(kTopScreenPauseState, &topScreenController) &&
      topScreenController == 2U;
  if (nativeCandidateDispatch.TopScreenUiProfile &&
      topScreenStartRoutingEligible && topScreenGameplayDpad && !ocarinaOwnsDpad) {
    bool childLink = false;
    std::string childLinkError;
    if (!Oot3dNativeGame::ReadTopScreenChildLink(
            process.Memory(), &childLink, &childLinkError)) {
      throw std::runtime_error("TopScreen Link age decode failed: " +
                               childLinkError);
    }
    Oot3dNativeGame::TopScreenDpadPhysicalState dpadPhysical;
    dpadPhysical.ChildLink = childLink;
    constexpr std::array<Oot3dNativeGame::NativeA32HidButton, 4>
        kDpadButtons{Oot3dNativeGame::NativeA32HidButton::DpadUp,
                     Oot3dNativeGame::NativeA32HidButton::DpadDown,
                     Oot3dNativeGame::NativeA32HidButton::DpadLeft,
                     Oot3dNativeGame::NativeA32HidButton::DpadRight};
    for (std::size_t direction = 0U;
         direction < kDpadButtons.size(); ++direction) {
      const auto mask = topScreenButton(kDpadButtons[direction]);
      dpadPhysical.Pressed[direction] =
          (topScreenPressed & mask) != 0U;
      dpadPhysical.Held[direction] =
          (topScreenButtons & mask) != 0U;
    }
    topScreenDpadActions = Oot3dNativeGame::ResolveTopScreenDpadActions(
        activeTopScreenConfig, dpadPhysical);
  }
  if (titleTopScreenHud != nullptr) {
    topScreenDpadActions = RouteTitleTopScreenHudInput(inputFrame);
    ApplyTitleTopScreenHudActions(topScreenDpadActions);
  }
  const bool zrHeld = ThreeDsRecomp::Input::IsButtonHeld(
      inputFrame, ThreeDsRecomp::Input::Button::Zr);
  const bool zlHeld = ThreeDsRecomp::Input::IsButtonHeld(
      inputFrame, ThreeDsRecomp::Input::Button::Zl);
  Oot3dNativeGame::TopScreenExtendedInputFrame sampledTopScreenInput = {
      .ZrHeld =
          zrHeld ||
          topScreenDpadActions.IsHeld(
              Oot3dNativeGame::TopScreenDpadAction::ItemZr),
      .ZlHeld =
          zlHeld ||
          topScreenDpadActions.IsHeld(
              Oot3dNativeGame::TopScreenDpadAction::ItemZl),
      .DpadLeftHeld =
          (inputFrame.Hid.Buttons &
           Oot3dNativeGame::NativeA32HidButtonMask(
               Oot3dNativeGame::NativeA32HidButton::DpadLeft)) != 0U,
      .DpadRightHeld =
          (inputFrame.Hid.Buttons &
           Oot3dNativeGame::NativeA32HidButtonMask(
               Oot3dNativeGame::NativeA32HidButton::DpadRight)) != 0U};
  sampledTopScreenInput.DpadUpHeld =
      (inputFrame.Hid.Buttons & topScreenButton(
          Oot3dNativeGame::NativeA32HidButton::DpadUp)) != 0U;
  if (ocarinaOwnsDpad) {
    inputFrame.Hid.Buttons &= ~(topScreenButton(Oot3dNativeGame::NativeA32HidButton::DpadLeft) |
                               (ocarinaOwner.Page == 12 ? topScreenButton(
                                   Oot3dNativeGame::NativeA32HidButton::DpadUp) : 0U) |
                               topScreenButton(Oot3dNativeGame::NativeA32HidButton::DpadRight));
  }
  sampledTopScreenInput.XHeld =
      (topScreenButtons &
       topScreenButton(Oot3dNativeGame::NativeA32HidButton::X)) != 0U;
  sampledTopScreenInput.YHeld =
      (topScreenButtons &
       topScreenButton(Oot3dNativeGame::NativeA32HidButton::Y)) != 0U;
  sampledTopScreenInput.GameplayDpadActionsOwned = true;
  sampledTopScreenInput.RestorationLayout =
      activeTopScreenConfig.HudLayout ==
      Oot3dNativeGame::TopScreenHudLayout::Restoration;
  nativeCandidateDispatch.TopScreenInputClock.ObserveGuest(sampledTopScreenInput);
  if ((nativeCandidateDispatch.TopScreenUiProfile || TitleTopScreenHudShown()) &&
      activeTopScreenConfig.FreeCameraEnabled &&
      (nativeControlPollingState.GameplayMouseOwned ||
       nativeControlPollingState.GameplayTouchLookOwned)) {
    nativeCandidateDispatch.TopScreenCameraInput.Observe(
        inputFrame.CStick);
  } else if (inputFrame.CStick.Kind ==
             Oot3dNativeGame::NativeFreeCameraInputKind::Absolute) {
    nativeCandidateDispatch.TopScreenCameraInput.Observe(
        inputFrame.CStick);
  } else {
    nativeCandidateDispatch.TopScreenCameraInput.Reset();
  }
  if (nativeCandidateDispatch.TopScreenUiProfile) {
    const uint32_t buttons = inputFrame.Hid.Buttons;
    const uint32_t pressed =
        buttons & ~nativeCandidateDispatch.PreviousTopScreenButtons;
    const auto button = [](Oot3dNativeGame::NativeA32HidButton value) {
      return Oot3dNativeGame::NativeA32HidButtonMask(value);
    };
    const bool gameplayViewPressed = topScreenDpadActions.WasPressed(
        Oot3dNativeGame::TopScreenDpadAction::View);
    const bool gameplayOcarinaPressed =
        topScreenDpadActions.WasPressed(
            Oot3dNativeGame::TopScreenDpadAction::Ocarina);
    const bool leftShoulderHeld =
        (buttons &
         button(Oot3dNativeGame::NativeA32HidButton::L)) != 0U;
    const bool rightShoulderHeld =
        (buttons &
         button(Oot3dNativeGame::NativeA32HidButton::R)) != 0U;
    bool selectPressed =
        (pressed &
         button(Oot3dNativeGame::NativeA32HidButton::Select)) != 0U;
    // R6 (2.1.1 0x005D5730..5BC0): on an open Items/Gear page SELECT toggles
    // the item description; it reaches the gameplay routes (minimap, Save)
    // only while the pause controller is in its gameplay state.
    if (Oot3dNativeGame::TopScreenItemDescriptionInputs description;
        Oot3dNativeGame::ReadTopScreenItemDescriptionInputs(process.Memory(), &description)) {
      auto &descriptionRuntime = *nativeCandidateDispatch.ItemDescription;
      if (Oot3dNativeGame::UpdateTopScreenItemDescription(
              description, selectPressed, descriptionRuntime.VisibleState())) {
        descriptionRuntime.CountToggle();
        std::string soundError;
        if (!Oot3dNativeGame::PlayTopScreenUiSound(process, 0x01000498U,
                                                   kTopScreenDirectCallReturn, &soundError))
          throw std::runtime_error("TopScreen description sound failed: " + soundError);
      }
      if (selectPressed && Oot3dNativeGame::TopScreenItemDescriptionOwnsSelect(description)) {
        selectPressed = false;
        inputFrame.Hid.Buttons &= ~button(Oot3dNativeGame::NativeA32HidButton::Select);
      }
    }
    if (topScreenDpadActions.WasPressed(
            Oot3dNativeGame::TopScreenDpadAction::MinimapToggle) ||
        (selectPressed &&
         activeTopScreenConfig.SelectAction ==
             Oot3dNativeGame::TopScreenSelectAction::MinimapToggle)) {
      SetTopScreenSessionMinimapVisible(
          !activeTopScreenConfig.MinimapVisible);
    }
    if (selectPressed &&
        activeTopScreenConfig.SelectAction ==
            Oot3dNativeGame::TopScreenSelectAction::MinimapToggle) {
      inputFrame.Hid.Buttons &=
          ~button(Oot3dNativeGame::NativeA32HidButton::Select);
    }
    // 2.1.1 0x005D5BC0..0x005D5C70 (issue 80): the source port disables the
    // native Save route at 0x0042EC2C, so SELECT opens Save/Quit through the
    // pause transaction, delivered at the native UI input boundary.
    if (selectPressed &&
        activeTopScreenConfig.SelectAction ==
            Oot3dNativeGame::TopScreenSelectAction::SaveScreen) {
      nativeCandidateDispatch.PauseTransaction->RequestSelectSave();
      nativeCandidateDispatch.ItemDescription->Hide();
      inputFrame.Hid.Buttons &=
          ~button(Oot3dNativeGame::NativeA32HidButton::Select);
    }

    if (gameplayViewPressed || gameplayOcarinaPressed) {
      ++nativeCandidateDispatch.TopScreenGameplayDpadAttempts;
      Oot3dNativeGame::TopScreenGameplayDpadResult dpadResult;
      std::string dpadError;
      if (!Oot3dNativeGame::PrepareTopScreenGameplayDpadGuest(
              process.Memory(),
              {.ViewPressed = gameplayViewPressed,
               .OcarinaPressed = gameplayOcarinaPressed,
               .LeftShoulderHeld = leftShoulderHeld,
               .RightShoulderHeld = rightShoulderHeld},
              &dpadResult, &dpadError)) {
        throw std::runtime_error(
            "TopScreen gameplay D-pad prepare failed: " + dpadError);
      }
      nativeCandidateDispatch.TopScreenNaviViewActivations +=
          dpadResult.NaviViewActivated ? 1U : 0U;
      if (dpadResult.OcarinaQueryRequired) {
        ++nativeCandidateDispatch.TopScreenOcarinaQueries;
        uint32_t nativeEligibility = 0U;
        constexpr std::array<std::uint32_t, 0> kNoArguments{};
        if (!process.InvokeFunctionWithResult(
                kTopScreenOcarinaEligibility, kNoArguments,
                kTopScreenDirectCallReturn, &nativeEligibility,
                &dpadError) ||
            !Oot3dNativeGame::CommitTopScreenGameplayOcarinaGuest(
                process.Memory(), nativeEligibility, &dpadResult,
                &dpadError)) {
          throw std::runtime_error(
              "TopScreen ocarina D-pad route failed: " + dpadError);
        }
        nativeCandidateDispatch.TopScreenOcarinaActivations +=
            dpadResult.OcarinaActivated ? 1U : 0U;
      }
    }
    std::string gameplayActionError;
    if (const auto sound = uiLifecycleBridge.TakeOcarinaGuideSound(); sound != 0U) {
      if (!Oot3dNativeGame::PlayTopScreenUiSound(
              process, sound, kTopScreenDirectCallReturn, &gameplayActionError)) {
        throw std::runtime_error("TopScreen ocarina guide sound failed: " + gameplayActionError);
      }
    }
    if (!Oot3dNativeGame::ConsumeTopScreenGameplayActions(
            process, topScreenDpadActions,
            nativeCandidateDispatch.TopScreenInput.ZrPressed ||
                nativeCandidateDispatch.TopScreenInput.ZlPressed,
            kTopScreenDirectCallReturn,
            &nativeCandidateDispatch.TopScreenGameplayActionRuntime,
            &nativeCandidateDispatch.TopScreenGameplayActions,
            &gameplayActionError)) {
      throw std::runtime_error(
          "TopScreen gameplay action failed: " +
          gameplayActionError);
    }
    nativeCandidateDispatch.PreviousTopScreenButtons = buttons;
    nativeCandidateDispatch.TopScreenItems.DirectItemId =
        nativeCandidateDispatch.TopScreenGameplayActionRuntime.DirectItem.ActiveItemId;
    nativeCandidateDispatch.PauseTransaction->AgeUndelivered();
    Oot3dNativeGame::TopScreenPauseDrawInputs pauseInputs;
    if (!Oot3dNativeGame::ReadTopScreenPauseDrawInputs(process.Memory(),
                                                       &pauseInputs)) {
      nativeCandidateDispatch.TopScreenPauseAotBarrier = true;
    } else {
      // ChildStates: [0] Gear 0x00504484, [1] Items 0x0050672C,
      // [2] Dungeon/World Map 0x00506CE8.
      Oot3dNativeGame::ObserveTopScreenStartRoutingPage(
          pauseInputs.ChildStates[1] != 0U, pauseInputs.ChildStates[0] != 0U,
          pauseInputs.ChildStates[2] != 0U,
          nativeCandidateDispatch.TopScreenStartRouting);
      const auto closePlan =
          Oot3dNativeGame::ResolveTopScreenPauseStartClose(
              pauseInputs,
              (pressed &
               button(Oot3dNativeGame::NativeA32HidButton::Start)) != 0U);
      // The transactions run inside this refresh's native UI update
      // (oot3d_top_screen_pause_transaction.h), not here: the guest may be
      // suspended inside a routine whose tail would undo them.
      if (closePlan.Page !=
          Oot3dNativeGame::TopScreenPauseClosePage::None) {
        nativeCandidateDispatch.PauseTransaction->RequestStartClose();
        Oot3dNativeGame::MarkTopScreenStartCloseGestureConsumed(
            nativeCandidateDispatch.TopScreenStartRouting);
        inputFrame.Hid.Buttons &=
            ~button(Oot3dNativeGame::NativeA32HidButton::Start);
        // START wins: a pending Save/Quit of the same page is dropped.
        nativeCandidateDispatch.TopScreenPauseSystemOpen = {};
      } else if (nativeCandidateDispatch.TopScreenStartRouting.OpenRequested) {
        nativeCandidateDispatch.PauseTransaction->RequestOpenLastPage(
            nativeCandidateDispatch.TopScreenStartRouting.LastPage);
      } else if (activeTopScreenConfig.ExitItemsToSaveScreen) {
        const auto systemOpenPlan =
            Oot3dNativeGame::ResolveTopScreenPauseBSystemOpen(
                pauseInputs,
                (pressed &
                 button(Oot3dNativeGame::NativeA32HidButton::B)) != 0U,
                nativeCandidateDispatch.TopScreenPauseSystemOpen);
        if (systemOpenPlan.Page !=
            Oot3dNativeGame::TopScreenPauseClosePage::None) {
          nativeCandidateDispatch.PauseTransaction->RequestSystemOpen(
              systemOpenPlan);
          // 0x005D5478..5558: B-to-Save clears the description.
          nativeCandidateDispatch.ItemDescription->Hide();
        }
      }
      const bool sceneRuntimeRoute = pauseInputs.HasScene &&
                                     pauseInputs.SceneMode == 3U &&
                                     (pauseInputs.RuntimeMode == 1U ||
                                      pauseInputs.RuntimeMode == 2U);
      nativeCandidateDispatch.TopScreenPauseAotBarrier =
          sceneRuntimeRoute ||
          Oot3dNativeGame::ResolveTopScreenPauseRouteActive(
              pauseInputs,
              &nativeCandidateDispatch.TopScreenAotPauseRoute);
    }
  }
  nativeCandidateDispatch.TopScreenStartRouting.OpenRequested = false;
  if (scenarioBootstrap.has_value() && !scenarioBootstrap->Finished()) {
    std::string scenarioError;
    if (!scenarioBootstrap->Advance(
            process, sceneViewProbe.Stats().LastPlayStateAddress,
            frameCount, &scenarioError)) {
      std::cerr << "oot3d_native_game: structural scenario failed: "
                << scenarioError << '\n';
      if (launch.ScenarioStrict) {
        window.Close();
        return false;
      }
    }
    if (launch.ScenarioAutoExit && scenarioBootstrap->Complete()) {
      window.Close();
      return false;
    }
  }
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
  // F1 > Dev Tools warps run at the same guest-frame boundary as the
  // structural scenarios, through the same native transition request.
  if (devWarp != nullptr) {
    if (devWarpGuest == nullptr) devWarpGuest = Oot3dNativeGame::MakeDevWarpProcessGuest(process, devWarpCode);
    devWarp->Advance(*devWarpGuest, sceneViewProbe.Stats().LastPlayStateAddress, frameCount);
    UpdateDevFreeCameraTour(frameCount);
    if (devLab) UpdateDevLab(frameCount);
  }
  // TRIAEVUM_SURFACE_TRACE=PATH,HOST_FRAME,FRAMES: the surface-lighting
  // candidates of FRAMES frames from that host frame on (any title).
  if (devSurfaceTraceFrame != 0U && widescreenProjection.CurrentHostFrame >= devSurfaceTraceFrame) {
    Fast::Renderer3ds::PicaSurfaceDebug::Instance().RequestTrace(devSurfaceTracePath, devSurfaceTraceFrames);
    std::fprintf(stderr, "TRIAEVUM_SURFACE_TRACE requested host_frame=%u frames=%u\n",
                 widescreenProjection.CurrentHostFrame, devSurfaceTraceFrames);
    devSurfaceTraceFrame = 0U;
  }
#endif
  // Rumble facts belong to the title; Input owns strength and playback.
  // Keep the existing OoT reader/sequence unchanged. Optional producers reset
  // without guest reads while Off, disconnected, unfocused or in the host menu.
  if (titleSession) {
    const auto& admission = nativeControlPollingState.RumbleAdmission;
    if (titleRumbleContextRevision != admission.Revision) {
      (void)titleSession->RumblePulses(process.Memory(), false);
      titleRumbleContextRevision = admission.Revision;
    }
    const bool enabled = admission.Allowed && SDL_GetKeyboardFocus() != nullptr &&
                         (!inGameMenuStorage || !inGameMenuStorage->IsOpen());
    for (const auto& pulse : titleSession->RumblePulses(process.Memory(), enabled))
      nativeControlPollingState.Rumble.Request(pulse);
  }
  if (titleAdapter == Oot3dNativeGame::TitleAdapter::Oot3dEur &&
      nativeControlPollingState.RumbleStrength != ThreeDsRecomp::Input::RumbleStrength::Off) {
    Oot3dNativeGame::Oot3dRumbleSample rumbleSample;
    (void)Oot3dNativeGame::ReadOot3dRumbleSample(process.Memory(), sceneViewProbe.Stats().LastPlayStateAddress,
                                                 &rumbleSample);
    for (const auto &event : oot3dRumbleEvents.Observe(rumbleSample))
      nativeControlPollingState.Rumble.Request(Oot3dNativeGame::Oot3dRumblePulse(event));
  } else {
    oot3dRumbleEvents.Reset();
  }
  refreshTickRemainder += kCtrArm11TicksPerSecond;
  nextVblankTick += refreshTickRemainder / kGuestDisplayRefreshRate;
  refreshTickRemainder %= kGuestDisplayRefreshRate;
  const auto clockStart = std::chrono::steady_clock::now();
  // Profile runs: the dispatch inside the clock advance is counted apart.
  process.BeginClockPhase();
  const auto clockResolution = AdvanceGuestClockTo(
      process, hostServices, processResult, nextVblankTick,
      launch.WholeAotBlockBudget);
  process.EndClockPhase();
  const double clockSeconds = SecondsSince(clockStart);
  phaseTiming.GuestClockSeconds += clockSeconds;
  phaseTiming.GuestSeconds += clockSeconds;
  if (clockResolution.OvershootTicks != 0U) {
    ++lateVblankDeadlineCount;
    maximumVblankDeadlineOvershootTicks =
        std::max(maximumVblankDeadlineOvershootTicks,
                 clockResolution.OvershootTicks);
  }
  const auto hidUpdate = hostServices.AdvanceHidToCurrentTick(
      process.Memory(), inputFrame.Hid);
  if (hidUpdate.Status ==
      Oot3dNativeGame::NativeA32CtrHidUpdateStatus::Failed) {
    throw std::runtime_error(
        "native HID sample could not be written to shared memory");
  }
  // The Circle Pad Pro / New 3DS channel (ir:USER): ZL, ZR and an absolute
  // C-stick; a relative (mouse) camera sample is not a stick position.
  auto extraHid = ThreeDsRecomp::Input::ProjectExtraHid(
      inputFrame, ThreeDsRecomp::Input::HardwareProfile::New3ds);
  if (inputFrame.CStick.Kind !=
      Oot3dNativeGame::NativeFreeCameraInputKind::Absolute) {
    extraHid.CStickX = 0;
    extraHid.CStickY = 0;
  }
  const bool irSignaled =
      hostServices.AdvanceIrToCurrentTick(process.Memory(), extraHid);
  if ((hidUpdate.EventsSignaled || irSignaled) &&
      processResult.Kind !=
          Oot3dNativeGame::NativeA32ProcessRunKind::Terminated) {
    phaseStart = std::chrono::steady_clock::now();
    processResult =
        RunUntilGuestWait(process, launch.WholeAotBlockBudget);
    phaseTiming.GuestSeconds += SecondsSince(phaseStart);
    RequireRunnableGuest(processResult);
  }
  const uint32_t dspAudioFrames =
      hostServices.TakePendingDspAudioFrames();
  std::vector<int16_t> audioSamples;
  audioSamples.reserve(static_cast<size_t>(dspAudioFrames) * 320U);
  for (uint32_t audioFrame = 0; audioFrame < dspAudioFrames;
       ++audioFrame) {
    const size_t frameSampleOffset = audioSamples.size();
    const auto dspMixStart = std::chrono::steady_clock::now();
    CpuProbe::Scope cpuDsp(CpuProbe::Phase::Dsp);
    if (!dspHle.ProcessFrame(process.Memory(), audioSamples, &error)) {
      throw std::runtime_error("native DSP HLE mix failed: " + error);
    }
    phaseTiming.DspMixSeconds += SecondsSince(dspMixStart);
    cpuDsp.Stop();
    pcmContinuityDiagnostics.ObserveFrame(
        dspStats.FramesMixed, std::span<const int16_t>(audioSamples)
                            .subspan(frameSampleOffset));
    ++dspStats.FramesMixed;
    dspStats.FramesSuppressed += launch.DisableAudio ? 1U : 0U;
    if (!hostServices.SignalDspAudioFrame()) {
      break;
    }
    phaseStart = std::chrono::steady_clock::now();
    processResult =
        RunUntilGuestWait(process, launch.WholeAotBlockBudget);
    phaseTiming.GuestSeconds += SecondsSince(phaseStart);
    RequireRunnableGuest(processResult);
  }
  for (const int16_t sample : audioSamples) {
    const int32_t magnitude = std::abs(static_cast<int32_t>(sample));
    dspStats.PeakMagnitude = std::max(dspStats.PeakMagnitude, magnitude);
    dspStats.NonzeroSamples += sample != 0 ? 1U : 0U;
    const uint16_t bits = static_cast<uint16_t>(sample);
    dspStats.PcmFnv1a64 ^= static_cast<uint8_t>(bits);
    dspStats.PcmFnv1a64 *= 1099511628211ULL;
    dspStats.PcmFnv1a64 ^= static_cast<uint8_t>(bits >> 8U);
    dspStats.PcmFnv1a64 *= 1099511628211ULL;
  }
  dspStats.SamplesMixed += audioSamples.size() / 2U;
  if (!launch.AudioPcmDumpPath.empty()) {
    pcmDumpSamples.insert(pcmDumpSamples.end(), audioSamples.begin(),
                          audioSamples.end());
  }
  if (!launch.DisableAudio && audioPlayer != nullptr &&
      audioPlayer->IsInitialized() && !audioSamples.empty()) {
    const auto audioOutputStart = std::chrono::steady_clock::now();
    CpuProbe::Scope cpuAudio(CpuProbe::Phase::AudioOutput);
    const int32_t bufferedBefore = audioPlayer->Buffered();
    audioPlayer->Play(
        reinterpret_cast<const uint8_t *>(audioSamples.data()),
        audioSamples.size() * sizeof(int16_t));
    audioOutputDiagnostics.Observe(
        frameCount, bufferedBefore, audioPlayer->Buffered(),
        audioSamples.size() / 2U, audioPlayer->GetDesiredBuffered());
    phaseTiming.AudioOutputSeconds += SecondsSince(audioOutputStart);
  }
  if (!hostServices.SignalVBlank(process.Memory())) {
    throw std::runtime_error(
        "native VBlank could not enter the GSP relay queue");
  }
  ++vblankCount;
  return true;
}

// Runs the guest until it waits and drains the PICA work it submitted during the refresh.
void NativeA32WindowSession::RunGuestRefresh() {
  if (titleSession && controlConfigRuntime)
    titleSession->ConfigureButtonOverlay(controlConfigRuntime->Snapshot().Config, controlConfigRuntime->ActivePromptSet());
  auto &hostServices = *hostServicesStorage;
  auto &process = *processStorage;
  auto &uiLifecycleBridge = *uiLifecycleBridgeStorage;
  const auto &picaMemoryView = *picaMemoryViewStorage;
  auto &submissionQueue = *submissionQueueStorage;
  auto &picaSemanticTrace = *picaSemanticTraceStorage;
  // PPF unblocks the current guest refresh, not the next presentation.
  // The dependency capture keeps its plans for the complete visual frame.
  (void)FlushNativeDependencies();
  sceneViewProbe.BeginGuestRefresh();
  phaseStart = std::chrono::steady_clock::now();
  processResult =
      RunUntilGuestWait(process, launch.WholeAotBlockBudget);
  phaseTiming.GuestSeconds += SecondsSince(phaseStart);
  RequireRunnableGuest(processResult);

  phaseStart = std::chrono::steady_clock::now();
  const auto picaSubmitStart = phaseStart;
  CpuProbe::Scope cpuQueue(CpuProbe::Phase::PicaQueue);
  size_t drainPassesThisRefresh = 0;
  bool refreshHadNativeDraws = false;
  while (drainPassesThisRefresh < kMaximumPicaDrainPassesPerRefresh) {
    PublishNativeSceneView();
    submissionQueue.TakePendingDraws(drainedDraws);
    auto &draws = drainedDraws;
    auto completions = submissionQueue.TakePendingCompletions();
    auto displayTransfers = submissionQueue.TakePendingDisplayTransfers();
    auto memoryFills = submissionQueue.TakePendingMemoryFills();
    if (draws.empty() && completions.empty() &&
        displayTransfers.empty() && memoryFills.empty()) {
      break;
    }
    ++drainPassesThisRefresh;
    ++picaStats.PicaDrainPassCount;
    refreshHadNativeDraws = refreshHadNativeDraws || !draws.empty();
    const bool suppressTopScreenFrontendBackdrop =
        Oot3dNativeGame::ShouldSuppressTopScreenFrontendBackdrop(
            launch.UiProfile,
            uiLifecycleBridge.NativeFrontendPresentationActive());
    // The native menu backdrops TopScreen removes: the shared
    // CommonBackground00 of File Select and Name Entry, and the version
    // choice's own background.
    std::array<std::optional<uint32_t>, 2> frontendBackdropPhysicalAddresses{};
    if (suppressTopScreenFrontendBackdrop) {
      const std::array<std::optional<uint32_t>, 2> frontendBackdropGuestAddresses{
          uiLifecycleBridge.NativePauseSharedTextureGuestAddress(
              oot3d::ui::UiPauseSharedTextureSlot::CommonBackground00),
          uiLifecycleBridge.NativeVersionChoiceBackdropGuestAddress()};
      for (size_t index = 0; index < frontendBackdropGuestAddresses.size();
           ++index) {
        if (frontendBackdropGuestAddresses[index].has_value()) {
          frontendBackdropPhysicalAddresses[index] =
              picaMemoryView.TranslateGuest(
                  *frontendBackdropGuestAddresses[index], 1U);
        }
      }
    }
    const auto usesFrontendBackdrop =
        [&](const Oot3dNativeGame::Oot3dPicaDecodedDrawState& state) {
          return std::any_of(
              state.Textures.begin(), state.Textures.end(),
              [&](const auto &texture) {
                return texture.Enabled &&
                       std::any_of(frontendBackdropPhysicalAddresses.begin(),
                                   frontendBackdropPhysicalAddresses.end(),
                                   [&](const auto &address) {
                                     return address.has_value() &&
                                            texture.PhysicalAddress == *address;
                                   });
              });
        };
    std::vector<Oot3dNativeGame::TopScreenFrontendCanvas>
        frontendBackdropCanvases;
    const auto rememberFrontendBackdropCanvas =
        [&](const Oot3dNativeGame::Oot3dPicaDecodedDrawState& state) {
          if (state.Framebuffer.ColorPhysicalAddress != 0U &&
              std::none_of(frontendBackdropCanvases.begin(),
                           frontendBackdropCanvases.end(),
                           [&](const auto& canvas) {
                             return canvas.Matches(state);
                           })) {
            frontendBackdropCanvases.push_back(
                {state.Framebuffer.ColorPhysicalAddress, state.Viewport});
          }
        };
    if (suppressTopScreenFrontendBackdrop) {
      for (const auto &draw : draws) {
        if (usesFrontendBackdrop(draw.State)) {
          rememberFrontendBackdropCanvas(draw.State);
        }
      }
    }
    bool signaledPicaCompletion = false;
    size_t completionIndex = 0;
    size_t memoryFillIndex = 0;
    size_t displayTransferIndex = 0;
    const auto submitMemoryFill =
        [&](const Oot3dNativeGame::Oot3dPicaMemoryFillSubmission &fill) {
          picaSemanticTrace.RecordMemoryFill(
              presentationFrameCount, frameCount, fill);
          picaPresentationScheduler.Capture(fill);
          if (fill.CompletionId != 0U) {
            if (!fill.Interrupt.has_value() ||
                !hostServices.SignalPicaInterrupt(process.Memory(),
                                                  *fill.Interrupt)) {
              throw std::runtime_error(
                  "native PICA memory fill completion "
                  "could not enter the GSP relay queue");
            }
            if (*fill.Interrupt ==
                Oot3dNativeGame::Oot3dPicaInterruptId::P3d) {
              ++picaStats.CompletedP3dCount;
            } else if (*fill.Interrupt ==
                       Oot3dNativeGame::Oot3dPicaInterruptId::Ppf) {
              ++picaStats.CompletedPpfCount;
            }
            ++picaStats.RecordedCompletionCount;
            signaledPicaCompletion = true;
          }
        };
    const auto submitDisplayTransfer =
        [&](const Oot3dNativeGame::Oot3dPicaDisplayTransferSubmission
                &transfer) {
          const auto topFramebuffer = hostServices.TopFramebuffer();
          const bool selectedForTop = topFramebuffer.has_value() &&
                                      (transfer.Transfer.OutputAddress ==
                                           topFramebuffer->AddressLeft ||
                                       transfer.Transfer.OutputAddress ==
                                           topFramebuffer->AddressRight);
          picaSemanticTrace.RecordDisplayTransfer(
              presentationFrameCount, frameCount, transfer,
              selectedForTop, suppressTopScreenFrontendBackdrop);
          if (transfer.RenderTargetCapture) {
            // Ordered GPU work only: no guest operation, completion or
            // display output exists for a colour-target capture.
            picaPresentationScheduler.Capture(transfer);
            return;
          }
          if (launch.ExtendedDiagnostics) {
            if (displayTransferEvents.size() == 64U) {
              displayTransferEvents.erase(displayTransferEvents.begin());
            }
            displayTransferEvents.push_back({
                {"input_address", transfer.Transfer.InputAddress},
                {"output_address", transfer.Transfer.OutputAddress},
                {"input_physical_address", transfer.InputPhysicalAddress},
                {"output_physical_address",
                 transfer.OutputPhysicalAddress},
                {"input_size", transfer.Transfer.InputSize},
                {"output_size", transfer.Transfer.OutputSize},
                {"flags", transfer.Transfer.Flags},
                {"texture_copy_bytes", transfer.Transfer.TextureCopyBytes},
                {"after_draw_submission_id",
                 transfer.AfterDrawSubmissionId},
                {"signals_guest_interrupt", transfer.SignalInterrupt},
                {"selected_for_top_at_submission", selectedForTop},
                {"topscreen_frontend_backdrop_suppression_active",
                 suppressTopScreenFrontendBackdrop},
            });
            if (transfer.Transfer.TextureCopyBytes != 0U) {
              // Same span the backend writes: byte count plus the per-row
              // gap, so every byte the copy materializes is inside the
              // watch. For a raw copy OutputSize carries the native
              // width/height pair in 16-byte units (see the bridge).
              const uint32_t copySize =
                  transfer.Transfer.TextureCopyBytes & ~15U;
              const uint32_t copyGap =
                  (transfer.Transfer.OutputSize >> 16U) * 16U;
              const uint32_t copyWidth =
                  copyGap == 0U
                      ? copySize
                      : (transfer.Transfer.OutputSize & 0xFFFFU) * 16U;
              if (copySize != 0U && copyWidth != 0U) {
                const uint64_t copyEnd =
                    uint64_t{transfer.OutputPhysicalAddress} + copySize +
                    uint64_t{(copySize - 1U) / copyWidth} * copyGap;
                const auto copySpan = static_cast<size_t>(
                    std::min<uint64_t>(copyEnd, uint64_t{1} << 32) -
                    transfer.OutputPhysicalAddress);
                // The memory object is indexed by guest addresses: the
                // transfer names a physical destination, so it has to be
                // translated before anything can be trapped. A span that
                // does not translate is skipped rather than watched at the
                // wrong address.
                const auto watchGuest = picaMemoryView.Translate(
                    transfer.OutputPhysicalAddress, copySpan);
                if (watchGuest.has_value()) {
                  const std::pair<uint32_t, uint32_t> watched{
                      *watchGuest,
                      *watchGuest + static_cast<uint32_t>(copySpan)};
                  if (std::find(rawCopyWatchRanges.begin(),
                                rawCopyWatchRanges.end(),
                                watched) == rawCopyWatchRanges.end()) {
                    rawCopyWatchRanges.push_back(watched);
                    process.Memory().SetRangeWatch(rawCopyWatchRanges);
                  } else if (!process.Memory().RangeWatchActive()) {
                    process.Memory().SetRangeWatch(rawCopyWatchRanges);
                  }
                }
              }
            }
          }
          picaPresentationScheduler.Capture(transfer);
          if (transfer.SignalInterrupt && transfer.Transfer.TextureCopyBytes == 0U) {
            if (!hostServices.SignalPicaInterrupt(
                    process.Memory(),
                    Oot3dNativeGame::Oot3dPicaInterruptId::Ppf)) {
              throw std::runtime_error(
                  "native PICA display transfer completion could not "
                  "enter the GSP relay queue");
            }
            ++picaStats.CompletedPpfCount;
            ++picaStats.RecordedCompletionCount;
            signaledPicaCompletion = true;
          }
          displayTransfersByOutput[transfer.Transfer.OutputAddress] =
              transfer;
          ++picaStats.DisplayTransferCount;
        };
    while (displayTransferIndex < displayTransfers.size() &&
           displayTransfers[displayTransferIndex].AfterDrawSubmissionId <=
               lastSubmittedDrawId) {
      submitDisplayTransfer(displayTransfers[displayTransferIndex++]);
    }
    for (auto &draw : draws) {
      while (memoryFillIndex < memoryFills.size() &&
             memoryFills[memoryFillIndex].BeforeDrawSubmissionId <=
                 draw.Id) {
        submitMemoryFill(memoryFills[memoryFillIndex++]);
      }
      const bool usesCommonBackground =
          suppressTopScreenFrontendBackdrop && usesFrontendBackdrop(draw.State);
      const bool targetsFrontendBackdrop =
          std::any_of(frontendBackdropCanvases.begin(),
                      frontendBackdropCanvases.end(),
                      [&](const auto& canvas) {
                        return canvas.Matches(draw.State);
                      });
      const bool isOpaqueTargetInitialization =
          IsNativeFrontendOpaqueTargetInitializationDraw(draw);
      const bool suppressNativeFrontendBackdropDraw =
          suppressTopScreenFrontendBackdrop &&
          targetsFrontendBackdrop &&
          (usesCommonBackground || isOpaqueTargetInitialization);
      Oot3dNativeGame::Oot3dPicaVulkanDrawPlan plan;
      auto drawPhaseStart = std::chrono::steady_clock::now();
      if (!Oot3dNativeGame::
              BuildOot3dPicaVulkanDrawPlanAndConsumeResources(
                  draw, plan, &error, &shaderSourceCache)) {
        throw std::runtime_error("native PICA Vulkan plan failed: " +
                                 error);
      }
      phaseTiming.PicaPlanSeconds += SecondsSince(drawPhaseStart);
      if (titleSession) {
        // A title that lays its interface out itself keeps its frame.
        if (const auto extension = titleSession->UiFrameExtensionY(plan.State.Viewport))
          plan.UiFrameExtensionY = *extension;
      }
      if (picaRawDrawRecorder.Enabled() &&
          !picaRawDrawRecorder.Seen(plan.CanonicalIdentity.PipelineId)) {
        const auto &vertex = plan.VertexShader.SourceIdentity;
        const auto &fragment = plan.FragmentShader.SourceIdentity;
        picaRawDrawRecorder.Observe(
            plan.CanonicalIdentity.PipelineId, draw.Packet,
            {plan.VertexShader.StateKey, plan.FragmentShader.StateKey, vertex.Id,
             vertex.SecondaryHash, vertex.Size, fragment.Id, fragment.SecondaryHash,
             fragment.Size});
      }
      picaSemanticTrace.RecordDraw(
          presentationFrameCount, frameCount, draw, plan,
          suppressNativeFrontendBackdropDraw, usesCommonBackground,
          isOpaqueTargetInitialization);
      if (suppressNativeFrontendBackdropDraw) {
        picaStats.NativeMenuBackdropDrawOmissionCount +=
            usesCommonBackground ? 1U : 0U;
        picaStats.NativeMenuClearDrawOmissionCount +=
            isOpaqueTargetInitialization ? 1U : 0U;
      }
      if (launch.ExtendedDiagnostics) {
        drawPhaseStart = std::chrono::steady_clock::now();
        if (drawEvents.size() == 128U) {
          drawEvents.erase(drawEvents.begin());
        }
        nlohmann::json textures = nlohmann::json::array();
        for (size_t slot = 0; slot < draw.State.Textures.size();
             ++slot) {
          const auto &texture = draw.State.Textures[slot];
          if (!texture.Enabled) {
            continue;
          }
          const auto planTexture = std::find_if(
              plan.Textures.begin(), plan.Textures.end(),
              [slot](const auto &candidate) {
                return candidate.Slot == slot;
              });
          const std::span<const uint8_t> nativeBytes =
              planTexture != plan.Textures.end()
                  ? std::span<const uint8_t>(planTexture->NativeBytes)
                  : std::span<const uint8_t>();
          textures.push_back({
              {"slot", slot},
              {"width", texture.Width},
              {"height", texture.Height},
              {"physical_address", texture.PhysicalAddress},
              {"format", texture.Format},
              {"type", texture.Type},
              {"native_byte_count", nativeBytes.size()},
              {"native_byte_hash", HashDiagnosticBytes(nativeBytes)},
              {"native_nonzero_bytes",
               std::count_if(nativeBytes.begin(), nativeBytes.end(),
                             [](const uint8_t byte) {
                               return byte != 0U;
                             })},
          });
        }
        nlohmann::json vertexBindings = nlohmann::json::array();
        for (const auto &binding : plan.VertexBindings) {
          constexpr size_t kDiagnosticByteLimit = 256U;
          const auto bindingBytes = binding.ResolvedBytes();
          const size_t byteCount =
              std::min(bindingBytes.size(), kDiagnosticByteLimit);
          vertexBindings.push_back({
              {"binding", binding.Binding},
              {"byte_stride", binding.ByteStride},
              {"per_instance",
               binding.InputRate ==
                   Oot3dNativeGame::Oot3dPicaVertexInputRate::
                       PerInstance},
              {"byte_count", bindingBytes.size()},
              {"prefix_bytes",
               std::vector<uint8_t>(bindingBytes.begin(),
                                    bindingBytes.begin() + byteCount)},
          });
        }
        nlohmann::json defaultAttributes = nlohmann::json::array();
        for (size_t attributeIndex = 0;
             attributeIndex < draw.State.VertexInput.AttributeCount;
             ++attributeIndex) {
          if (!draw.State.VertexInput.Attributes[attributeIndex]
                   .Default) {
            continue;
          }
          defaultAttributes.push_back({
              {"attribute", attributeIndex},
              {"input_register",
               draw.State.ShaderInterface
                   .InputRegisterByAttribute[attributeIndex]},
              {"value", draw.Packet.DefaultAttributes[attributeIndex]},
          });
        }
        constexpr std::array<uint16_t, 6> kTevStageRegisters{
            0x0C0U, 0x0C8U, 0x0D0U, 0x0D8U, 0x0F0U, 0x0F8U};
        nlohmann::json tevStages = nlohmann::json::array();
        for (const uint16_t base : kTevStageRegisters) {
          tevStages.push_back({
              {"base_register", base},
              {"sources", draw.Packet.Registers[base]},
              {"modifiers", draw.Packet.Registers[base + 1U]},
              {"operations", draw.Packet.Registers[base + 2U]},
              {"constant", draw.Packet.Registers[base + 3U]},
              {"scales", draw.Packet.Registers[base + 4U]},
          });
        }
        drawEvents.push_back({
            {"frame", frameCount},
            {"submission_id", draw.Id},
            {"command_list_address", draw.Packet.CommandListAddress},
            {"command_list_offset_words",
             draw.Packet.CommandListOffsetWords},
            {"topscreen_frontend_backdrop_suppressed",
             suppressNativeFrontendBackdropDraw},
            {"native_frontend_background_texture", usesCommonBackground},
            {"native_frontend_target_initialization",
             isOpaqueTargetInitialization},
            {"vertex_count", draw.State.VertexInput.VertexCount},
            {"vertex_offset", draw.State.VertexInput.VertexOffset},
            {"minimum_vertex_index", draw.MinimumVertexIndex},
            {"maximum_vertex_index", draw.MaximumVertexIndex},
            {"indexed", draw.State.VertexInput.Indexed},
            {"indices_are_16_bit",
             draw.State.VertexInput.IndicesAre16Bit},
            {"attribute_count", draw.State.VertexInput.AttributeCount},
            {"vulkan_base_vertex", plan.BaseVertex},
            {"vulkan_vertex_bindings", plan.VertexBindings.size()},
            {"vertex_shader_key", plan.VertexShader.StateKey},
            {"fragment_shader_key", plan.FragmentShader.StateKey},
            {"vertex_shader_source",
             std::string(plan.ResolvedVertexShaderSource())},
            {"fragment_shader_source",
             std::string(plan.ResolvedFragmentShaderSource())},
            {"vertex_uniform_floats", plan.VertexShader.Uniforms.Floats},
            {"shader_output_mask", draw.State.ShaderInterface.OutputMask},
            {"shader_output_total",
             draw.Packet.Registers[0x04FU] & 7U},
            {"geometry_shader_enabled",
             draw.State.ShaderInterface.GeometryShaderEnabled},
            {"geometry_shader_mode",
             draw.Packet.Registers[0x229U] & 3U},
            {"shader_output_maps",
             {draw.Packet.Registers[0x050U],
              draw.Packet.Registers[0x051U],
              draw.Packet.Registers[0x052U],
              draw.Packet.Registers[0x053U],
              draw.Packet.Registers[0x054U],
              draw.Packet.Registers[0x055U],
              draw.Packet.Registers[0x056U]}},
            {"framebuffer",
             {{"color_address",
               draw.State.Framebuffer.ColorPhysicalAddress},
              {"depth_address",
               draw.State.Framebuffer.DepthPhysicalAddress},
              {"width", draw.State.Framebuffer.Width},
              {"height", draw.State.Framebuffer.Height},
              {"color_format", draw.State.Framebuffer.ColorFormat},
              {"depth_format", draw.State.Framebuffer.DepthFormat},
              {"flipped", draw.State.Framebuffer.Flipped}}},
            {"viewport",
             {{"half_width", draw.State.Viewport.HalfWidth},
              {"half_height", draw.State.Viewport.HalfHeight},
              {"depth_range", draw.State.Viewport.DepthRange},
              {"near_plane", draw.State.Viewport.NearPlane},
              {"z_buffering", draw.State.Viewport.ZBuffering},
              {"corner_x", draw.State.Viewport.CornerX},
              {"corner_y", draw.State.Viewport.CornerY}}},
            {"scissor",
             {{"mode", static_cast<uint32_t>(draw.State.Scissor.Mode)},
              {"x1", draw.State.Scissor.X1},
              {"y1", draw.State.Scissor.Y1},
              {"x2", draw.State.Scissor.X2},
              {"y2", draw.State.Scissor.Y2}}},
            {"topology", static_cast<uint32_t>(draw.State.Topology)},
            {"cull_mode", static_cast<uint32_t>(draw.State.CullMode)},
            {"output_merger",
             {{"fragment_operation_mode",
               plan.State.OutputMerger.FragmentOperationMode},
              {"color_write_mask",
               plan.State.OutputMerger.ColorWriteMask},
              {"logic_operation",
               static_cast<uint32_t>(
                   plan.State.OutputMerger.LogicOperation)},
              {"blend_enabled", plan.State.OutputMerger.Blend.Enabled},
              {"blend_color_equation",
               static_cast<uint32_t>(
                   plan.State.OutputMerger.Blend.ColorEquation)},
              {"blend_source_color",
               static_cast<uint32_t>(
                   plan.State.OutputMerger.Blend.SourceColor)},
              {"blend_destination_color",
               static_cast<uint32_t>(
                   plan.State.OutputMerger.Blend.DestinationColor)},
              {"depth_test_enabled",
               plan.State.OutputMerger.Depth.TestEnabled},
              {"depth_write_enabled",
               plan.State.OutputMerger.Depth.WriteEnabled},
              {"depth_compare",
               static_cast<uint32_t>(
                   plan.State.OutputMerger.Depth.Compare)}}},
            {"textures", std::move(textures)},
            {"vertex_bindings", std::move(vertexBindings)},
            {"default_attributes", std::move(defaultAttributes)},
            {"tev_stages", std::move(tevStages)},
            {"combiner_buffer_color", draw.Packet.Registers[0x0FDU]},
        });
        phaseTiming.PicaDiagnosticsSeconds +=
            SecondsSince(drawPhaseStart);
      }
      if (!suppressNativeFrontendBackdropDraw) {
        picaPresentationScheduler.Capture(std::move(plan));
      }
      while (completionIndex < completions.size() &&
             completions[completionIndex].AfterDrawSubmissionId ==
                 draw.Id) {
        const auto &completion = completions[completionIndex++];
        if (!hostServices.SignalPicaInterrupt(process.Memory(),
                                              completion.Interrupt)) {
          throw std::runtime_error(
              "native PICA draw completion could not "
              "enter the GSP relay queue");
        }
        if (completion.Interrupt ==
            Oot3dNativeGame::Oot3dPicaInterruptId::P3d) {
          ++picaStats.CompletedP3dCount;
        } else if (completion.Interrupt ==
                   Oot3dNativeGame::Oot3dPicaInterruptId::Ppf) {
          ++picaStats.CompletedPpfCount;
        }
        ++picaStats.RecordedCompletionCount;
        signaledPicaCompletion = true;
      }
      lastSubmittedDrawId = draw.Id;
      while (
          displayTransferIndex < displayTransfers.size() &&
          displayTransfers[displayTransferIndex].AfterDrawSubmissionId ==
              draw.Id) {
        submitDisplayTransfer(displayTransfers[displayTransferIndex++]);
      }
      ++picaStats.DrawCount;
    }
    if (completionIndex != completions.size()) {
      throw std::runtime_error(
          "native PICA completion did not match a submitted draw");
    }
    while (memoryFillIndex < memoryFills.size()) {
      submitMemoryFill(memoryFills[memoryFillIndex++]);
    }
    if (displayTransferIndex != displayTransfers.size()) {
      throw std::runtime_error("native PICA display transfer did not "
                               "match a submitted draw");
    }
    signaledPicaCompletion =
        FlushNativeDependencies(true) || signaledPicaCompletion;
    if (!signaledPicaCompletion) {
      break;
    }
    phaseStart = std::chrono::steady_clock::now();
    processResult =
        RunUntilGuestWait(process, launch.WholeAotBlockBudget);
    const double resumedGuestSeconds = SecondsSince(phaseStart);
    phaseTiming.GuestSeconds += resumedGuestSeconds;
    phaseTiming.GuestInsidePicaSubmitSeconds += resumedGuestSeconds;
    RequireRunnableGuest(processResult);
  }
  if (drainPassesThisRefresh == kMaximumPicaDrainPassesPerRefresh &&
      (!submissionQueue.PendingDraws().empty() ||
       !submissionQueue.PendingCompletions().empty() ||
       !submissionQueue.PendingDisplayTransfers().empty() ||
       !submissionQueue.PendingMemoryFills().empty())) {
    throw std::runtime_error("native PICA completion chain exceeded "
                             "the per-refresh drain limit");
  }
  picaStats.MaximumPicaDrainPassesPerRefresh = std::max<uint64_t>(
      picaStats.MaximumPicaDrainPassesPerRefresh, drainPassesThisRefresh);
  picaStats.RefreshesWithNativeDraws += refreshHadNativeDraws ? 1U : 0U;
  // The native letters of this update (the state its draws are built from),
  // kept for the frame that presents them.
  if (refreshHadNativeDraws) {
    RecordNativeButtonLabels();
  }
  phaseTiming.PicaSubmitSeconds += SecondsSince(picaSubmitStart);
}

void NativeA32WindowSession::RecordNativeButtonLabels() {
  // Off (Original 3DS), with touch or without TopScreen: nothing is read.
  if ((launch.UiProfile != Oot3dNativeGame::Oot3dUiProfile::TopScreen && !TitleTopScreenHudShown()) ||
      !controlConfigRuntime ||
      !Oot3dNativeGame::TopScreenHudButtonGlyphsActive(activeTopScreenConfig.HudButtonLabels,
                                                       controlConfigRuntime->ActivePromptSet())) {
    nativeLabelFrames.Reset();
    nativeLabelActionLetters.Reset();
    if (uiLifecycleBridgeStorage) (void)uiLifecycleBridgeStorage->TakeTopScreenActionLetters();
    if (wideItemsStorage) wideItemsStorage->SetHiddenItemsLabels({});
    return;
  }
  // The Items labels a glyph replaces are hidden in the native draw (the
  // ones without a binding keep their letter).
  if (wideItemsStorage) {
    const auto glyphs = Oot3dNativeGame::ResolveTopScreenHudButtonGlyphs(controlConfigRuntime->ActivePromptSet(),
                                                                        controlConfigRuntime->Snapshot().Config);
    const auto has = [&](Oot3dNativeGame::TopScreenHudButton button) {
      return glyphs[static_cast<std::size_t>(button)].has_value();
    };
    wideItemsStorage->SetHiddenItemsLabels({has(Oot3dNativeGame::TopScreenHudButton::X),
                                            has(Oot3dNativeGame::TopScreenHudButton::Y),
                                            has(Oot3dNativeGame::TopScreenHudButton::Zr),
                                            has(Oot3dNativeGame::TopScreenHudButton::Zl)});
  }
  auto &process = *processStorage;
  auto &uiLifecycleBridge = *uiLifecycleBridgeStorage;
  Oot3dNativeGame::TopScreenNativeLabelRecord record;
  record.ThroughDraw = lastSubmittedDrawId;
  if (!(titleTopScreenHud != nullptr
            ? titleTopScreenHud->MessageContext != 0U &&
                  Oot3dNativeGame::ReadTopScreenOcarinaStaffNotes(process.Memory(), &record.StaffNotes, nullptr,
                                                                  titleTopScreenHud->MessageContext,
                                                                  titleTopScreenHud->MessageContextInserted)
            : Oot3dNativeGame::ReadTopScreenOcarinaStaffNotes(process.Memory(), &record.StaffNotes)))
    record.StaffNotes.clear();
  // The Items labels while the page is redrawn on the upper screen.
  if (widescreenProjection.TopScreenPausePageRedrawActive &&
      !Oot3dNativeGame::ReadTopScreenItemsPageButtonLabels(process.Memory(), &record.ItemsLabels))
    record.ItemsLabels.clear();
  // The A ring's letter only from a Quest materialization that ran (a letter
  // read for an earlier frame is not this frame's), paired with the records
  // in order: an update split across two refreshes leaves one record without
  // its materialization and the neighbouring one with two.
  auto actionLetters = nativeLabelActionLetters.Next(uiLifecycleBridge.TakeTopScreenActionLetters());
  if (actionLetters.FillsPrevious) nativeLabelFrames.SetLatestActionLetter(std::move(actionLetters.Previous));
  record.ActionLetter = std::move(actionLetters.Current);
  nativeLabelFrames.Record(std::move(record));
}

// Presents the host frame: selects the top-screen transfer and replays the visual frame or its samples.
void NativeA32WindowSession::PresentVisualFrame(
    const double &presentationElapsedSeconds,
    const float &visualInterpolationAlpha) {
  auto &hostServices = *hostServicesStorage;
  auto &process = *processStorage;
  auto &uiLifecycleBridge = *uiLifecycleBridgeStorage;
  auto &api = *apiPointer;
  auto &picaSemanticTrace = *picaSemanticTraceStorage;
  CpuProbe::Scope cpuVisual(CpuProbe::Phase::VisualPresentation);
  const auto visualPresentationStart = std::chrono::steady_clock::now();
  constexpr auto presentationRenderTargetNamespace =
      kVisualInterpolationRenderTargetNamespace;
  const bool lcdForceBlack = hostServices.LcdForceBlack();
  const auto topFramebuffer = hostServices.TopFramebuffer();
  const Oot3dNativeGame::Oot3dPicaDisplayTransferSubmission
      *traceSelectedTopTransfer = nullptr;
  if (topFramebuffer.has_value()) {
    auto traceSelected =
        displayTransfersByOutput.find(topFramebuffer->AddressLeft);
    if (traceSelected == displayTransfersByOutput.end() &&
        topFramebuffer->AddressRight != topFramebuffer->AddressLeft) {
      traceSelected =
          displayTransfersByOutput.find(topFramebuffer->AddressRight);
    }
    if (traceSelected != displayTransfersByOutput.end()) {
      traceSelectedTopTransfer = &traceSelected->second;
    }
  }
  picaSemanticTrace.RecordPresentationSelection(
      presentationFrameCount, frameCount, lcdForceBlack,
      topFramebuffer.has_value()
          ? std::optional<uint32_t>(topFramebuffer->AddressLeft)
          : std::nullopt,
      topFramebuffer.has_value()
          ? std::optional<uint32_t>(topFramebuffer->AddressRight)
          : std::nullopt,
      traceSelectedTopTransfer);
  if (!lcdForceBlack) {
    if (topFramebuffer.has_value()) {
      auto selected =
          displayTransfersByOutput.find(topFramebuffer->AddressLeft);
      if (selected == displayTransfersByOutput.end() &&
          topFramebuffer->AddressRight != topFramebuffer->AddressLeft) {
        selected =
            displayTransfersByOutput.find(topFramebuffer->AddressRight);
      }
      if (selected != displayTransfersByOutput.end()) {
        // Guest side: transfer selection, frame completion and the
        // guest-memory reads the renderer needs. The rest runs as one
        // render command, in renderer order.
        const auto topSelection = selected->second;
        std::shared_ptr<Oot3dNativeGame::Oot3dPicaVisualFrame>
            completedFrame;
        // Guest frames completed before the selected one while the host
        // fell behind: canonical work and interpolation history only.
        std::shared_ptr<std::vector<Oot3dNativeGame::Oot3dPicaVisualFrame>>
            supersededFrames;
        std::vector<Fast::Extension::GrassInteractor> frameActors;
        bool suppressTopScreenBackdrop = false;
        if (topSelection.CompletionId !=
            lastSelectedTopTransferCompletionId) {
          lastSelectedTopTransferCompletionId =
              topSelection.CompletionId;
          ++picaStats.SelectedTopTransferCount;
          // TopScreen draws the relocated lower menu onto the upper target
          // after the upper snapshot: that work completes the same frame.
          // Reframed's file selection draws inside the upper pass instead.
          const bool relocatedFrontend =
              Oot3dNativeGame::ShouldSuppressTopScreenFrontendBackdrop(
                  launch.UiProfile,
                  uiLifecycleBridge.NativeFrontendPresentationActive()) &&
              !Oot3dNativeGame::TopScreenReframedFileSelect::Active(process.Memory());
          const auto frontendMenuCanvases =
              Oot3dNativeGame::TopScreenFrontendMenuCanvases();
          auto finishedFrames = picaPresentationScheduler.FinishFrames(
              topSelection, topDisplayOutputs,
              relocatedFrontend
                  ? std::span<const Oot3dNativeGame::Oot3dPicaViewportState>(
                        frontendMenuCanvases)
                  : std::span<const Oot3dNativeGame::Oot3dPicaViewportState>());
          if (std::find(topDisplayOutputs.begin(), topDisplayOutputs.end(),
                        topSelection.OutputPhysicalAddress) == topDisplayOutputs.end()) {
            if (topDisplayOutputs.size() == 4U)
              topDisplayOutputs.erase(topDisplayOutputs.begin());
            topDisplayOutputs.push_back(topSelection.OutputPhysicalAddress);
          }
          std::optional<Oot3dNativeGame::Oot3dPicaVisualFrame> finished;
          if (!finishedFrames.empty()) {
            finished = std::move(finishedFrames.back());
            finishedFrames.pop_back();
            if (!finishedFrames.empty())
              supersededFrames = std::make_shared<
                  std::vector<Oot3dNativeGame::Oot3dPicaVisualFrame>>(
                  std::move(finishedFrames));
          }
          if (finished.has_value()) {
            // The native letters of the frame now presented (button labels).
            presentedNativeLabels.reset();
            if (nativeLabelFrames.Size() != 0U && !finished->Draws.empty()) {
              const auto lastDraw = finished->Draws.back().SubmissionId;
              if (const auto *labels = nativeLabelFrames.ForFrame(lastDraw)) {
                presentedNativeLabels = *labels;
                // The Items page leaves its rest (slides) in the update that
                // submits this frame: no glyph on a moving page.
                const auto *decoding = nativeLabelFrames.Decoding(lastDraw);
                if (decoding != nullptr && decoding->ItemsLabels.empty())
                  presentedNativeLabels->ItemsLabels.clear();
              }
            }
            if (titleSession && titleSession->HasButtonOverlay()) {
              std::vector<uint64_t> overlayDraws;
              overlayDraws.reserve(finished->Draws.size());
              for(const auto& draw:finished->Draws)overlayDraws.push_back(draw.SubmissionId);
              titleSession->SelectButtonOverlay(overlayDraws);
            }
            frameActors = titleSession
                ? titleSession->ActorInteractions(process.Memory(), finished->Sequence)
                : Oot3dNativeGame::CollectNativeActorInteractions(
                      process.Memory(), sceneViewProbe.Stats().LastPlayStateAddress,
                      finished->Sequence);
            ++visualStats.SnapshotCount;
            suppressTopScreenBackdrop = relocatedFrontend;
            completedFrame =
                std::make_shared<Oot3dNativeGame::Oot3dPicaVisualFrame>(
                    std::move(*finished));
          }
        }
        renderStream.Submit([&, topSelection, completedFrame, supersededFrames,
                             frameActors, suppressTopScreenBackdrop,
                             presentationElapsedSeconds,
                             visualInterpolationAlpha, frameCount = frameCount,
                             guestReferences =
                                 CollectGuestCopyReferences()] {
        if (rendererFrameSkipped) return;
        guestCopyReferences = guestReferences;
        bool presentedVisualSample = false;
        bool selectedNewVisualFrame = false;
        {
          if (completedFrame != nullptr && supersededFrames != nullptr) {
            for (auto &superseded : *supersededFrames) {
              auto &sample = visualFrameSampleScratch;
              (void)Oot3dNativeGame::ViewOot3dPicaVisualFrame(
                  superseded, sample, true);
              const auto nativeTemporalSample =
                  Fast::Extension::BuildNativeFrameTemporalSample(
                      frameCompositionPolicy,
                      Fast::Extension::NativeFrameTemporalSampleKind::
                          Authoritative,
                      superseded.Sequence, superseded.Sequence,
                      visualContinuityEpoch, 1.0F,
                      static_cast<float>(presentationElapsedSeconds));
              ExecuteVisualSample(
                  sample,
                  Oot3dNativeGame::Oot3dPicaPresentationExecutionKind::
                      NativeFrame,
                  false, nativeTemporalSample,
                  kNativeDependencyRenderTargetNamespace);
              if (visualInterpolationEnabled) {
                Oot3dNativeGame::ComposeTopScreenFrontendFrame(
                    superseded, suppressTopScreenBackdrop);
                preparedVisualTransition.Reset();
                if (latestVisualFrame.has_value())
                  previousVisualFrame = std::move(latestVisualFrame);
                latestVisualFrame = std::move(superseded);
              }
            }
          }
          if (completedFrame != nullptr) {
            std::optional<Oot3dNativeGame::Oot3dPicaVisualFrame>
                currentVisualFrame(std::move(*completedFrame));
            Fast::Extension::GrassInteractionBridge::Instance().PublishFrame(
                currentVisualFrame->Sequence, frameActors);
            selectedNewVisualFrame = true;
            auto &sample = visualFrameSampleScratch;
            // Keep the canonical target complete independently of the
            // delayed visual target. Raw-copy prefixes have already
            // executed; only the native suffix remains here.
            (void)Oot3dNativeGame::ViewOot3dPicaVisualFrame(
                *currentVisualFrame, sample, true);
            const auto nativeTemporalSample =
                Fast::Extension::BuildNativeFrameTemporalSample(
                    frameCompositionPolicy,
                    Fast::Extension::NativeFrameTemporalSampleKind::
                        Authoritative,
                    currentVisualFrame->Sequence,
                    currentVisualFrame->Sequence, visualContinuityEpoch,
                    1.0F, static_cast<float>(presentationElapsedSeconds));
            ExecuteVisualSample(
                sample,
                Oot3dNativeGame::Oot3dPicaPresentationExecutionKind::
                    NativeFrame,
                false, nativeTemporalSample,
                kNativeDependencyRenderTargetNamespace);
            Oot3dNativeGame::ComposeTopScreenFrontendFrame(
                *currentVisualFrame, suppressTopScreenBackdrop);
            if (!visualInterpolationEnabled) {
              if (Oot3dNativeGame::ViewOot3dPicaVisualFrame(
                      *currentVisualFrame, sample)) {
                const auto temporalSample =
                    Fast::Extension::BuildNativeFrameTemporalSample(
                        frameCompositionPolicy,
                        Fast::Extension::NativeFrameTemporalSampleKind::
                            Authoritative,
                        currentVisualFrame->Sequence,
                        currentVisualFrame->Sequence,
                        visualContinuityEpoch, 1.0F,
                        static_cast<float>(
                            presentationElapsedSeconds));
                ExecuteVisualSample(
                    sample,
                    Oot3dNativeGame::
                        Oot3dPicaPresentationExecutionKind::CurrentFrame,
                    true, temporalSample);
                ++visualStats.DirectFramesPresented;
                ++visualStats.SamplesPresented;
                visualStats.SampleDrawCount += sample.Draws.size();
                presentedVisualSample = true;
              }
              // Direct gameplay modes retain no cross-frame matching
              // history. The scheduler keeps only the executed scanout
              // snapshot needed if presentation temporarily outruns
              // simulation.
              preparedVisualTransition.Reset();
              previousVisualFrame.reset();
              latestVisualFrame.reset();
              latestVisualTransitionContinuous = false;
            } else {
              bool resynchronizeVisualNamespace =
                  !latestVisualFrame.has_value();
              if (latestVisualFrame.has_value()) {
                const bool transitionPrepared =
                    preparedVisualTransition.Prepare(
                        *latestVisualFrame, *currentVisualFrame,
                        &visualInterpolationTiming);
                const auto &transition =
                    preparedVisualTransition.Stats();
                const float sampleAlpha =
                    visualSampleCadence.Resolve(
                        true, visualInterpolationAlpha);
                const bool visualSampleReady =
                    transitionPrepared &&
                    preparedVisualTransition.Sample(
                        *latestVisualFrame, *currentVisualFrame,
                        sampleAlpha, sample,
                        &visualInterpolationTiming);
                ++visualStats.TransitionCount;
                visualStats.MatchedDrawCount += transition.MatchedDraws;
                visualStats.StrictUniqueMatchedDrawCount +=
                    transition.StrictUniqueMatchedDraws;
                visualStats.StrictOrdinalMatchedDrawCount +=
                    transition.StrictOrdinalMatchedDraws;
                visualStats.StructuralOrdinalMatchedDrawCount +=
                    transition.StructuralOrdinalMatchedDraws;
                visualStats.PipelineOrdinalMatchedDrawCount +=
                    transition.PipelineOrdinalMatchedDraws;
                visualStats.ChangedContinuousDrawCount +=
                    transition.ChangedContinuousDraws;
                visualStats.ChangedPerInstanceVertexDrawCount +=
                    transition.ChangedPerInstanceVertexDraws;
                visualStats.ChangedPerVertexDrawCount +=
                    transition.ChangedPerVertexDraws;
                visualStats.AmbiguousPreviousDrawCount +=
                    transition.AmbiguousPreviousDraws;
                visualStats.AmbiguousCurrentDrawCount +=
                    transition.AmbiguousCurrentDraws;
                visualStats.UnmatchedPreviousDrawCount +=
                    transition.UnmatchedPreviousDraws;
                visualStats.UnmatchedCurrentDrawCount +=
                    transition.UnmatchedCurrentDraws;
                const double continuityThreshold =
                    visualContinuityTracker.CurrentThreshold();
                const bool continuousTransition =
                    transitionPrepared &&
                    visualContinuityTracker.Accept(transition);
                latestVisualTransitionContinuous = continuousTransition;
                visualStats.DiscontinuityCount +=
                    continuousTransition ? 0U : 1U;
                if (launch.ExtendedDiagnostics) {
                  if (visualTransitionEvents.size() == 1024U) {
                    visualTransitionEvents.erase(
                        visualTransitionEvents.begin());
                  }
                  visualTransitionEvents.push_back({
                      {"host_frame", frameCount},
                      {"previous_sequence",
                       latestVisualFrame->Sequence},
                      {"current_sequence",
                       currentVisualFrame->Sequence},
                      {"matched_draws", transition.MatchedDraws},
                      {"strict_unique_matched_draws",
                       transition.StrictUniqueMatchedDraws},
                      {"strict_ordinal_matched_draws",
                       transition.StrictOrdinalMatchedDraws},
                      {"structural_ordinal_matched_draws",
                       transition.StructuralOrdinalMatchedDraws},
                      {"pipeline_ordinal_matched_draws",
                       transition.PipelineOrdinalMatchedDraws},
                      {"changed_per_instance_vertex_draws",
                       transition.ChangedPerInstanceVertexDraws},
                      {"changed_per_vertex_draws",
                       transition.ChangedPerVertexDraws},
                      {"unmatched_previous_draws",
                       transition.UnmatchedPreviousDraws},
                      {"unmatched_current_draws",
                       transition.UnmatchedCurrentDraws},
                      {"top_target_matched_draws",
                       transition.TopTargetMatchedDraws},
                      {"matched_draw_coverage",
                       transition.MatchedDrawCoverage},
                      {"median_normalized_continuous_delta",
                       transition.MedianNormalizedContinuousDelta},
                      {"p90_normalized_continuous_delta",
                       transition.P90NormalizedContinuousDelta},
                      {"continuity_threshold", continuityThreshold},
                      {"continuous", continuousTransition},
                  });
                }
                if (continuousTransition && visualSampleReady) {
                  const auto temporalSample =
                      Fast::Extension::BuildNativeFrameTemporalSample(
                          frameCompositionPolicy,
                          Fast::Extension::NativeFrameTemporalSampleKind::
                              Transition,
                          latestVisualFrame->Sequence,
                          currentVisualFrame->Sequence,
                          visualContinuityEpoch, sampleAlpha,
                          static_cast<float>(
                              presentationElapsedSeconds));
                  ExecuteVisualSample(
                      sample,
                      Oot3dNativeGame::
                          Oot3dPicaPresentationExecutionKind::
                              InterpolatedFrame,
                      true, temporalSample);
                  ++visualStats.SamplesPresented;
                  visualStats.SampleDrawCount += sample.Draws.size();
                  visualStats.InterpolatedDrawCount +=
                      sample.InterpolatedDraws;
                  visualStats.InterpolatedPerInstanceVertexDrawCount +=
                      sample.InterpolatedPerInstanceVertexDraws;
                  visualStats.InterpolatedPerVertexDrawCount +=
                      sample.InterpolatedPerVertexDraws;
                  presentedVisualSample = true;
                } else {
                  resynchronizeVisualNamespace = true;
                }
              }
              if (resynchronizeVisualNamespace &&
                  Oot3dNativeGame::ViewOot3dPicaVisualFrame(
                      *currentVisualFrame, sample)) {
                preparedVisualTransition.Reset();
                ++visualContinuityEpoch;
                const auto temporalSample =
                    Fast::Extension::BuildNativeFrameTemporalSample(
                        frameCompositionPolicy,
                        Fast::Extension::NativeFrameTemporalSampleKind::
                            Resynchronized,
                        currentVisualFrame->Sequence,
                        currentVisualFrame->Sequence,
                        visualContinuityEpoch, 1.0F,
                        static_cast<float>(
                            presentationElapsedSeconds));
                ExecuteVisualSample(
                    sample,
                    Oot3dNativeGame::
                        Oot3dPicaPresentationExecutionKind::CurrentFrame,
                    true, temporalSample);
                ++visualStats.NamespaceResyncCount;
                ++visualStats.SamplesPresented;
                visualStats.SampleDrawCount += sample.Draws.size();
                presentedVisualSample = true;
              }
              if (latestVisualFrame.has_value()) {
                previousVisualFrame = std::move(latestVisualFrame);
              } else {
                latestVisualTransitionContinuous = false;
              }
              latestVisualFrame = std::move(currentVisualFrame);
            }
          }
        }
        if (!selectedNewVisualFrame && !presentedVisualSample &&
            visualInterpolationEnabled &&
            latestVisualTransitionContinuous &&
            previousVisualFrame.has_value() &&
            latestVisualFrame.has_value() &&
            preparedVisualTransition.Ready()) {
          auto &sample = visualFrameSampleScratch;
          const float sampleAlpha =
              visualSampleCadence.Resolve(
                  false, visualInterpolationAlpha);
          if (preparedVisualTransition.Sample(
                  *previousVisualFrame, *latestVisualFrame, sampleAlpha,
                  sample, &visualInterpolationTiming)) {
            const auto temporalSample =
                Fast::Extension::BuildNativeFrameTemporalSample(
                    frameCompositionPolicy,
                    Fast::Extension::NativeFrameTemporalSampleKind::
                        Transition,
                    previousVisualFrame->Sequence,
                    latestVisualFrame->Sequence,
                    visualContinuityEpoch, sampleAlpha,
                    static_cast<float>(presentationElapsedSeconds));
            ExecuteVisualSample(
                sample,
                Oot3dNativeGame::
                    Oot3dPicaPresentationExecutionKind::RepeatedFrame,
                true, temporalSample);
            ++visualStats.SamplesPresented;
            visualStats.SampleDrawCount += sample.Draws.size();
            visualStats.InterpolatedDrawCount += sample.InterpolatedDraws;
            visualStats.InterpolatedPerInstanceVertexDrawCount +=
                sample.InterpolatedPerInstanceVertexDraws;
            visualStats.InterpolatedPerVertexDrawCount +=
                sample.InterpolatedPerVertexDraws;
            presentedVisualSample = true;
          }
        }
        if (!presentedVisualSample &&
            picaPresentationScheduler.HasSnapshot(
                topSelection,
                presentationRenderTargetNamespace)) {
          const auto started = std::chrono::steady_clock::now();
          if (!picaPresentationScheduler.PresentExisting(
                  api, topSelection,
                  presentationRenderTargetNamespace, &renderError)) {
            throw std::runtime_error(
                "native top-screen scheduled scanout failed: " +
                renderError);
          }
          rendererTiming->VisualReplaySeconds += SecondsSince(started);
          ++visualStats.ReusedSnapshotPresentations;
        }
        });
      }
    }

    const bool presentNativeBottomFrontend =
        lowerScreen.Visible ||
        Oot3dNativeGame::ShouldPresentNativeBottomFrontend(
            launch.UiProfile,
            uiLifecycleBridge.NativeFrontendPresentationActive());
    const auto bottomFramebuffer = hostServices.BottomFramebuffer();
    if (presentNativeBottomFrontend &&
        bottomFramebuffer.has_value()) {
      ++picaStats.NativeFrontendPresentationActiveCount;
      auto selectedBottom =
          displayTransfersByOutput.find(bottomFramebuffer->AddressLeft);
      if (selectedBottom == displayTransfersByOutput.end() &&
          bottomFramebuffer->AddressRight != 0U &&
          bottomFramebuffer->AddressRight !=
              bottomFramebuffer->AddressLeft) {
        selectedBottom = displayTransfersByOutput.find(
            bottomFramebuffer->AddressRight);
      }
      picaStats.NativeFrontendBottomTransferHitCount +=
          selectedBottom != displayTransfersByOutput.end() ? 1U : 0U;
      if (selectedBottom != displayTransfersByOutput.end()) {
        renderStream.Submit(
            [&, bottomSelection = selectedBottom->second, inset = lowerScreen] {
              if (rendererFrameSkipped ||
                  !picaPresentationScheduler.HasSnapshot(
                      bottomSelection,
                      presentationRenderTargetNamespace)) {
                return;
              }
              if (!(inset.Visible
                        ? picaPresentationScheduler.PresentExistingInset(
                              api, bottomSelection,
                              presentationRenderTargetNamespace, inset.Rect, &renderError)
                        : picaPresentationScheduler.PresentExisting(
                              api, bottomSelection,
                              presentationRenderTargetNamespace, &renderError))) {
                throw std::runtime_error(
                    "native bottom-screen frontend presentation "
                    "failed: " + renderError);
              }
              ++picaStats.NativeBottomFrontendPresentationCount;
            });
      }
    }
  }
  phaseTiming.VisualPresentationSeconds +=
      SecondsSince(visualPresentationStart);
}

#if defined(TRIAEVUM_DEVELOPER_TOOLS)
void NativeA32WindowSession::UpdateDevFreeCameraTour(uint64_t guestFrame) {
  if (devTourPoses.empty() || devTourIndex >= static_cast<int>(devTourPoses.size()) || devWarp == nullptr) return;
  constexpr uint32_t kStartFrames = 90U;  // the scene's title card fades
  // Held for 45 frames in which the game took the free view (an intro or
  // other cutscene camera does not count), at most 900 frames.
  constexpr uint32_t kHoldFrames = 45U;
  constexpr uint32_t kGiveUpFrames = 900U;
  constexpr float kRadians = 3.14159265F / 180.0F;
  const auto status = devWarp->Status();
  const auto pose = [&](int index) {
    const auto &p = devTourPoses[static_cast<size_t>(index)];
    const float yaw = devTourAnchorYaw * kRadians;
    const std::array<float, 3> forward{std::sin(yaw), 0.0F, std::cos(yaw)};
    const std::array<float, 3> right{std::cos(yaw), 0.0F, -std::sin(yaw)};
    std::array<float, 3> eye{p.Forward, p.Right, p.Up};
    if (!p.Absolute)
      for (size_t axis = 0; axis < 3; ++axis)
        eye[axis] = devTourAnchor[axis] + forward[axis] * p.Forward + right[axis] * p.Right + (axis == 1 ? p.Up : 0.0F);
    const float viewYaw = p.Absolute ? p.Yaw : devTourAnchorYaw + p.Yaw;
    nativeCandidateDispatch.DevFreeCamera->SetPose(eye, viewYaw, p.Pitch);
    devTourAppliedAtPose = nativeCandidateDispatch.DevFreeCamera->AppliedCount();
    std::fprintf(stderr, "TRIAEVUM_DEV_FREECAM_TOUR pose=%d eye=%.1f,%.1f,%.1f yaw=%.1f pitch=%.1f frame=%llu\n", index,
                 eye[0], eye[1], eye[2], viewYaw, p.Pitch, static_cast<unsigned long long>(guestFrame));
  };
  if (devTourIndex < 0) {
    // A boot warp point is requested once gameplay starts: wait for it too.
    if (status.Phase != Oot3dNativeGame::DevWarpPhase::Idle) devTourAfterWarp = true;
    const bool ready = devTourAfterWarp ? status.Phase == Oot3dNativeGame::DevWarpPhase::Arrived
                                        : status.Observation.Gameplay && status.Observation.Player;
    if (!ready) {
      devTourFrames = 0;
      return;
    }
    if (++devTourFrames < kStartFrames) return;
    devTourAnchor = {status.Observation.Position[0], status.Observation.Position[1], status.Observation.Position[2]};
    devTourAnchorYaw = static_cast<float>(status.Observation.RotY) * (180.0F / 32768.0F);
    devTourIndex = 0;
    devTourFrames = 0;
    pose(0);
    return;
  }
  ++devTourFrames;
  // Only frames drawn from the main camera count: PlayState +0xA64 is the
  // active camera's index (cameras at +0xA54), 0 the main camera.
  int16_t activeCamera = -1;
  const uint32_t playState = sceneViewProbe.Stats().LastPlayStateAddress;
  if (playState != 0U) (void)processStorage->Memory().Read16(playState + 0xA64U, reinterpret_cast<uint16_t *>(&activeCamera));
  const uint64_t appliedNow = nativeCandidateDispatch.DevFreeCamera->AppliedCount();
  if (activeCamera != 0) devTourAppliedAtPose = appliedNow;
  const uint64_t applied = appliedNow - devTourAppliedAtPose;
  if (applied < kHoldFrames && devTourFrames < kGiveUpFrames) return;
  char name[32];
  std::snprintf(name, sizeof(name), "tour-%02d.bmp", devTourIndex);
  pendingForcedScreenshot = devTourDirectory / name;
  std::fprintf(stderr, "TRIAEVUM_DEV_FREECAM_TOUR capture=%s applied=%llu%s\n",
               pendingForcedScreenshot.string().c_str(), static_cast<unsigned long long>(applied),
               applied < kHoldFrames ? " not-applied" : "");
  devTourFrames = 0;
  if (++devTourIndex < static_cast<int>(devTourPoses.size()))
    pose(devTourIndex);
  else
    std::fprintf(stderr, "TRIAEVUM_DEV_FREECAM_TOUR done\n");
}

void NativeA32WindowSession::UpdateDevLab(uint64_t guestFrame) {
  using Json = nlohmann::json;
  auto &camera = *nativeCandidateDispatch.DevFreeCamera;
  const auto status = devWarp->Status();
  const auto &seen = status.Observation;
  const auto place = [&] {
    return Json{{"frame", guestFrame},
                {"scene", seen.Scene},
                {"room", seen.Room},
                {"position", {seen.Position[0], seen.Position[1], seen.Position[2]}},
                {"yaw", static_cast<float>(seen.RotY) * (180.0F / 32768.0F)},
                {"gameplay", seen.Gameplay}};
  };
  const auto finish = [&](std::string_view result, Json detail) {
    devLab->Answer(*devLabCommand, result, detail);
    devLabCommand.reset();
  };
  const auto vector3 = [](const Json &value) {
    return std::array<float, 3>{value.at(0).get<float>(), value.at(1).get<float>(), value.at(2).get<float>()};
  };
  // The in-game menu as the agent sees it: open, tab, focused row and value,
  // pane, status line and modal title.
  const auto menuState = [&] {
    const auto &model = inGameMenuStorage->Model();
    Json state{{"frame", guestFrame},
               {"open", model.IsOpen()},
               {"cardOnly", model.CardOnly()},
               {"hostFrame", presentationFrameCount},
               {"tabIndex", model.TabIndex()},
               {"rowIndex", model.RowIndex()},
               {"statusLine", model.Status()},
               {"statusError", model.StatusIsError()}};
    if (model.TabIndex() < model.Doc().Tabs.size()) state["tab"] = model.Doc().Tabs[model.TabIndex()].Title;
    if (const auto *row = model.FocusedRow(); row != nullptr) {
      state["row"] = row->Key;
      state["value"] = row->ValueText();
      state["enabled"] = row->Enabled;
      state["modified"] = row->IsModified;
    }
    switch (model.FocusPane()) {
      case Oot3dNativeGame::Menu::Pane::Rows: state["pane"] = "rows"; break;
      case Oot3dNativeGame::Menu::Pane::Choices: state["pane"] = "choices"; break;
      case Oot3dNativeGame::Menu::Pane::Modal: state["pane"] = "modal"; break;
    }
    if (model.CurrentModal()) state["modal"] = model.CurrentModal()->Title;
    // The pointer's targets as last drawn, in canvas units, when asked for.
    if (devLabCommand && devLabCommand->value("regions", false)) {
      Json regions = Json::array();
      for (const auto &region : model.CurrentLayout().Regions) {
        regions.push_back({{"kind", Oot3dNativeGame::Menu::MenuHitKindName(region.Kind)},
                           {"index", region.Index},
                           {"x", region.Area.X},
                           {"y", region.Area.Y},
                           {"width", region.Area.Width},
                           {"height", region.Area.Height}});
      }
      state["regions"] = std::move(regions);
    }
    return state;
  };
  if (!devLabCommand) {
    devLabCommand = devLab->Next();
    if (!devLabCommand) return;
    devLabFrames = 0;
    devLabSawArrival = false;
    const auto &command = *devLabCommand;
    const std::string op = command["op"].get<std::string>();
    // Another title's guest (MM3D): the ops below read OoT3D's actors,
    // cameras and tables, so only the title-neutral ones are offered
    // ("graphics" applies a partial Graphics block through the shared settings
    // runtime, as the corpus sweep needs for each title's profiles).
    static constexpr std::array<std::string_view, 7> kTitleOps{"script", "capture", "panel", "status",
                                                              "wait",   "quit",    "graphics"};
    if (devToolsTitle && std::find(kTitleOps.begin(), kTitleOps.end(), op) == kTitleOps.end()) {
      finish("rejected", {{"reason", "op unavailable for this title"}});
      return;
    }
    try {
      if (op == "script") {
        // The title's TRIAEVUM_DEV_WARP script (MM3D: mm3d:<entrance>|zone=<id>
        // with arrival options): the same requests as F1 > Dev Tools' Warp
        // buttons; settled like "warp".
        if (!devToolsTitle || !titleSession) throw std::invalid_argument("no title warp script");
        titleSession->RunDevWarpScript(command.at("script").get<std::string>(), *devWarp);
      } else if (op == "panel") {
        // F1 shown or hidden, on a top-level tab ("Dev Tools"), for captures.
        if (fast3dGui == nullptr) throw std::invalid_argument("no settings window");
        if (command.contains("tab")) Fast::Extension::RequestGraphicsSettingsTab(command["tab"].get<std::string>());
        fast3dGui->SetOot3dGraphicsWindowVisible(command.value("open", true));
        finish("ok", {{"frame", guestFrame}});
      } else if (op == "warp" && command.contains("better")) {
        // An entrance of the Debug Warp Screen's Better list ([scene, entrance]
        // indices), with age ("child"/"adult") and time ("day"/"night").
        const auto scenes = Oot3dNativeGame::DevWarpBetterScenes();
        const auto scene = command["better"].at(0).get<size_t>();
        const auto entrance = command["better"].at(1).get<size_t>();
        if (scene >= scenes.size() || entrance >= scenes[scene].Count)
          throw std::out_of_range("no such Better scene/entrance");
        devWarp->WarpTo(Oot3dNativeGame::DevWarpBetterEntrances()[scenes[scene].First + entrance],
                        command.value("age", std::string("child")) == "adult" ? Oot3dNativeGame::DevWarpAge::Adult
                                                                               : Oot3dNativeGame::DevWarpAge::Child,
                        command.value("time", std::string("day")) == "night");
      } else if (op == "warp") {
        // Link respawns at the position in the room (SoH's warp point), facing yaw.
        Oot3dNativeGame::DevWarpPoint point;
        point.EntranceId = command.value("entrance", 0);
        point.RoomNum = static_cast<int8_t>(command.value("room", 0));
        const auto position = vector3(command.at("position"));
        std::copy(position.begin(), position.end(), point.Position);
        point.RotY = static_cast<int16_t>(std::lround(command.value("yaw", 0.0) * 32768.0 / 180.0));
        devWarp->WarpToPlace("lab " + command.value("id", Json()).dump(), point);
      } else if (op == "camera") {
        camera.SetPose(vector3(command.at("eye")), command.value("yaw", 0.0F), command.value("pitch", 0.0F));
        devLabAppliedAt = camera.AppliedCount();
      } else if (op == "camera_off") {
        camera.SetActive(false);
        finish("ok", place());
      } else if (op == "capture") {
        // Written by the render stream with this frame; the file appears shortly after.
        pendingForcedScreenshot = command.at("path").get<std::string>();
        finish("ok", {{"frame", guestFrame}, {"path", pendingForcedScreenshot.string()}});
      } else if (op == "status") {
        const auto environment = sceneEnvironment->Snapshot();
        auto detail = place();
        detail["playState"] = sceneViewProbe.Stats().LastPlayStateAddress;
        detail["warp"] = status.Message;
        detail["profile"] = {{"file", environment.FileExists ? environment.Path.string() : std::string()},
                             {"enabled", environment.Profile.Enabled},
                             {"revision", environment.Revision},
                             {"error", environment.Error}};
        finish("ok", detail);
      } else if (op == "graphics") {
        // A partial "Graphics" block, applied like an F1 commit (not saved),
        // as the qualification schedule does.
        auto &graphicsSettings = Fast::Extension::GraphicsSettingsRuntime::Instance();
        const auto current = graphicsSettings.Snapshot();
        const auto decoded = Fast::Extension::DeserializeGraphicsSettings(
            Oot3dNativeGame::MergeScheduledGraphics(Fast::Extension::SerializeGraphicsSettings(current),
                                                    command.at("graphics")),
            current);
        const auto applied = graphicsSettings.Apply(decoded.Value, false);
        const auto issueDetails = [](const auto& issues, const char* phase) {
          auto details = Json::array();
          for (const auto& issue : issues) {
            details.push_back({{"field", issue.Field}, {"message", issue.Message}, {"corrected", issue.Corrected}});
            std::fprintf(stderr, "TRIAEVUM_DEV_LAB_GRAPHICS_ISSUE phase=%s field=\"%s\" corrected=%d message=\"%s\"\n",
                         phase, issue.Field.c_str(), issue.Corrected, issue.Message.c_str());
          }
          return details;
        };
        const auto effective = graphicsSettings.SnapshotForRendering();
        const auto effectiveJson = Fast::Extension::SerializeGraphicsSettings(effective.Value);
        finish(applied.Accepted() && !decoded.UnsupportedFutureVersion ? "ok" : "failed",
               {{"frame", guestFrame}, {"decodeIssues", decoded.Issues.size()},
                {"applyIssues", applied.Issues.size()},
                {"decodeIssueDetails", issueDetails(decoded.Issues, "decode")},
                {"applyIssueDetails", issueDetails(applied.Issues, "apply")},
                {"effectiveSurfaceLighting", effectiveJson["Effects"]["SurfaceLighting"]},
                {"effectiveDirectionalShadows", effectiveJson["Effects"]["DirectionalShadows"]["Mode"]},
                {"effectiveCasterFaces", static_cast<unsigned>(effective.Environment.CasterFaces)}});
      } else if (op == "surface_trace") {
        // The surface-lighting candidates of the next frames, one JSON line each.
        Fast::Renderer3ds::PicaSurfaceDebug::Instance().RequestTrace(command.at("path").get<std::string>(),
                                                                     command.value("frames", 1U),
                                                                     command.value("census", false));
        finish("ok", {{"frame", guestFrame}});
      } else if (op == "surface_exempt") {
        // Candidates first..last keep their native appearance ({} clears).
        Fast::Renderer3ds::PicaSurfaceDebug::Instance().SetExemptRange(command.value("first", 1U),
                                                                       command.value("last", 0U));
        finish("ok", {{"frame", guestFrame}});
      } else if (op == "peek") {
        // Guest memory as hex (at most 4 KiB): finding actor fields.
        const uint32_t address = command.at("address").get<uint32_t>();
        const uint32_t size = std::min(command.value("size", 256U), 4096U);
        std::string hex;
        hex.reserve(size * 2U);
        static constexpr char kDigits[] = "0123456789abcdef";
        bool readable = true;
        for (uint32_t i = 0; i < size && readable; ++i) {
          uint8_t byte = 0;
          readable = processStorage->Memory().Read8(address + i, &byte);
          hex += kDigits[byte >> 4U];
          hex += kDigits[byte & 15U];
        }
        finish(readable ? "ok" : "failed", {{"frame", guestFrame}, {"address", address}, {"hex", hex}});
      } else if (op == "poke16") {
        // One halfword written into guest memory (developer experiments only).
        const uint32_t address = command.at("address").get<uint32_t>();
        const uint16_t value = static_cast<uint16_t>(command.at("value").get<int>());
        const bool written = processStorage->Memory().Write16(address, value);
        finish(written ? "ok" : "failed", {{"frame", guestFrame}, {"address", address}});
      } else if (op == "water") {
        // The scene's water boxes as the renderer receives them.
        const auto water = Oot3dNativeGame::CaptureNativeWaterBodies(sceneViewProbe.Stats().LastPlayStateAddress, processStorage->Memory());
        Json bodies = Json::array();
        for (uint32_t i = 0; i < water.Count; ++i) {
          const auto &body = water.Bodies[i];
          bodies.push_back({{"min", {body.MinimumXZ[0], body.MinimumXZ[1]}},
                            {"max", {body.MaximumXZ[0], body.MaximumXZ[1]}},
                            {"y", body.SurfaceY},
                            {"properties", body.Properties}});
        }
        auto detail = place();
        detail["water"] = std::move(bodies);
        finish("ok", detail);
      } else if (op == "actors") {
        // The live actors (optionally only some ids): id, params, instance,
        // room, world position and scale.
        Json actors = Json::array();
        std::vector<uint16_t> only;
        if (command.contains("ids"))
          for (const auto &id : command["ids"]) only.push_back(id.get<uint16_t>());
        for (const auto &a : Oot3dNativeGame::CaptureNativeActors(sceneViewProbe.Stats().LastPlayStateAddress,
                                                                  processStorage->Memory())) {
          if (!only.empty() && std::find(only.begin(), only.end(), a.Id) == only.end()) continue;
          actors.push_back({{"id", a.Id},
                            {"params", a.Params},
                            {"category", a.Category},
                            {"room", a.Room},
                            {"address", a.Address},
                            {"position", {a.Position[0], a.Position[1], a.Position[2]}},
                            {"scale", {a.Scale[0], a.Scale[1], a.Scale[2]}}});
        }
        auto detail = place();
        detail["actors"] = std::move(actors);
        finish("ok", detail);
      } else if (op == "emitters") {
        // The native lights linked now (LightContext), with their owners.
        Json lights = Json::array();
        const uint32_t playState = sceneViewProbe.Stats().LastPlayStateAddress;
        for (const auto &e : Oot3dNativeGame::CaptureNativeEmitters(playState, processStorage->Memory())) {
          Json light = {{"type", e.Type},
                        {"position", {e.Position[0], e.Position[1], e.Position[2]}},
                        {"direction", {e.Direction[0], e.Direction[1], e.Direction[2]}},
                        {"color", {e.Color[0], e.Color[1], e.Color[2]}},
                        {"radius", e.Radius}};
          if (e.Owner && e.Owner->Kind == "actor")
            light["owner"] = {{"kind", "actor"},
                              {"actorId", e.Owner->ActorId},
                              {"actor", e.Owner->ActorAddress},
                              {"params", e.Owner->Params},
                              {"offset", e.Owner->Offset}};
          else if (e.Owner)
            light["owner"] = {{"kind", e.Owner->Kind}, {"offset", e.Owner->Offset}};
          lights.push_back(std::move(light));
        }
        auto detail = place();
        detail["lights"] = std::move(lights);
        finish("ok", detail);
      } else if (op == "gizmos") {
        sceneEnvironment->ShowLightGizmos(command.value("shown", true));
        finish("ok", {{"frame", guestFrame}});
      } else if (op == "menu") {
        // The in-game menu driven by synthetic presses ("steps": toggle, up,
        // down, left, right, confirm, back, tab_prev, tab_next), each held
        // one guest frame at the start of a "stepFrames" period (default 4);
        // answered with the menu's state once the last press was released.
        // Pointer steps: "move:<kind>[:<index>]" places the mouse on that
        // region's centre, "click:..." presses it one frame, "press:..."
        // holds it for the period, "wheel:<notches>", "pointer_out".
        static constexpr std::array<std::string_view, 9> kMenuSteps{
            "toggle", "up", "down", "left", "right", "confirm", "back", "tab_prev", "tab_next"};
        static constexpr std::array<std::string_view, 5> kMenuPointerSteps{"move", "click", "press", "wheel",
                                                                           "pointer_out"};
        devLabMenuSteps.clear();
        for (const auto &step : command.value("steps", Json::array())) {
          const auto name = step.get<std::string>();
          const std::string verb = name.substr(0, name.find(':'));
          if (std::find(kMenuSteps.begin(), kMenuSteps.end(), name) == kMenuSteps.end() &&
              std::find(kMenuPointerSteps.begin(), kMenuPointerSteps.end(), verb) == kMenuPointerSteps.end())
            throw std::invalid_argument("unknown menu step " + name);
          devLabMenuSteps.push_back(name);
        }
        // The pointer keeps its place from the previous command; only the
        // presses start clear.
        Oot3dNativeGame::InGameMenuHostInput pointerOnly;
        pointerOnly.PointerPresent = devLabMenuInput.PointerPresent;
        pointerOnly.PointerX = devLabMenuInput.PointerX;
        pointerOnly.PointerY = devLabMenuInput.PointerY;
        pointerOnly.PictureX = devLabMenuInput.PictureX;
        pointerOnly.PictureY = devLabMenuInput.PictureY;
        pointerOnly.PictureWidth = devLabMenuInput.PictureWidth;
        pointerOnly.PictureHeight = devLabMenuInput.PictureHeight;
        pointerOnly.PictureHeightMillimetres = devLabMenuInput.PictureHeightMillimetres;
        devLabMenuInput = pointerOnly;
        devLabMenuMissingTarget.clear();
        devLabMenuDriving = true;
      } else if (op == "quit") {
        finish("ok", place());
        devLabQuit = true;
      } else if (op != "wait") {
        finish("rejected", {{"reason", "unknown op"}});
      }
    } catch (const std::exception &error) {
      finish("rejected", {{"reason", error.what()}});
    }
    return;
  }
  ++devLabFrames;
  const auto &command = *devLabCommand;
  const std::string op = command["op"].get<std::string>();
  if (op == "warp" || op == "script") {
    // Settled: the given frames after arriving (title cards and fades). A
    // title's warp also reports its arrival state (day, time, form, health).
    const auto titlePlace = [&] {
      auto detail = place();
      if (devToolsTitle) {
        detail["entrance"] = seen.Entrance;
        detail["state"] = devWarp->Describe(seen);
      }
      return detail;
    };
    if (status.Phase == Oot3dNativeGame::DevWarpPhase::Failed) {
      auto detail = titlePlace();
      detail["reason"] = status.Message;
      finish("failed", detail);
    } else if (status.Phase == Oot3dNativeGame::DevWarpPhase::Arrived && status.InCutscene) {
      // Arrived, but the entrance cutscene outlasted the runtime's wait:
      // distinct from settled, as the arrival options were not checked.
      auto detail = titlePlace();
      detail["reason"] = status.Message;
      finish("arrived-in-cutscene", detail);
    } else if (status.Phase == Oot3dNativeGame::DevWarpPhase::Arrived) {
      if (!devLabSawArrival) {
        devLabSawArrival = true;
        devLabFrames = 0;
      } else if (devLabFrames >= command.value("settleFrames", 60U)) {
        finish("ok", titlePlace());
      }
    } else if (!status.InCutscene && devLabFrames >= command.value("timeoutFrames", 3600U)) {
      // While an arrived warp waits out its entrance cutscene the runtime
      // bounds the wait itself (and then reports arrived in a cutscene).
      auto detail = titlePlace();
      detail["reason"] = status.Message;
      finish("timeout", detail);
    }
  } else if (op == "camera") {
    // Held until the game took the free view for the given frames from the
    // main camera (PlayState +0xA64, 0): a cutscene camera does not count.
    int16_t activeCamera = -1;
    const uint32_t playState = sceneViewProbe.Stats().LastPlayStateAddress;
    if (playState != 0U)
      (void)processStorage->Memory().Read16(playState + 0xA64U, reinterpret_cast<uint16_t *>(&activeCamera));
    if (activeCamera != 0) devLabAppliedAt = camera.AppliedCount();
    const uint64_t applied = camera.AppliedCount() - devLabAppliedAt;
    if (applied >= command.value("holdFrames", 45U))
      finish("ok", {{"frame", guestFrame}, {"applied", applied}});
    else if (devLabFrames >= command.value("timeoutFrames", 900U))
      finish("timeout", {{"frame", guestFrame}, {"applied", applied}, {"activeCamera", activeCamera}});
  } else if (op == "wait") {
    if (devLabFrames >= command.value("frames", 30U)) finish("ok", place());
  } else if (op == "menu") {
    const uint32_t period = std::max(command.value("stepFrames", 4U), 2U);
    const uint32_t elapsed = devLabFrames - 1U;
    const size_t step = elapsed / period;
    Oot3dNativeGame::InGameMenuHostInput input;
    // The pointer keeps its place between steps (a "move" or "click" sets it
    // on a region's centre, as the menu last laid it out); the other steps
    // are one-frame presses.
    input.PointerPresent = devLabMenuInput.PointerPresent;
    input.PointerX = devLabMenuInput.PointerX;
    input.PointerY = devLabMenuInput.PointerY;
    input.PictureX = devLabMenuInput.PictureX;
    input.PictureY = devLabMenuInput.PictureY;
    input.PictureWidth = devLabMenuInput.PictureWidth;
    input.PictureHeight = devLabMenuInput.PictureHeight;
    if (input.PictureWidth == 0U || input.PictureHeight == 0U) {
      // The menu's canvas follows the picture the host poll reported.
      const auto &hostMenu = nativeControlPollingState.Menu;
      input.PictureX = hostMenu.PictureX;
      input.PictureY = hostMenu.PictureY;
      input.PictureWidth = hostMenu.PictureWidth;
      input.PictureHeight = hostMenu.PictureHeight;
    }
    input.PictureHeightMillimetres = nativeControlPollingState.Menu.PictureHeightMillimetres;
    if (step < devLabMenuSteps.size()) {
      if (elapsed % period == 0U) {
        const std::string &name = devLabMenuSteps[step];
        input.Toggle = name == "toggle";
        input.Up = name == "up";
        input.Down = name == "down";
        input.Left = name == "left";
        input.Right = name == "right";
        input.Confirm = name == "confirm";
        input.Back = name == "back";
        input.TabPrevious = name == "tab_prev";
        input.TabNext = name == "tab_next";
        // "move:<kind>[:<index>]", "click:<kind>[:<index>]", "press:<kind>[:<index>]"
        // (held for the whole period), "wheel:<notches>", "pointer_out".
        const auto colon = name.find(':');
        const std::string verb = name.substr(0, colon);
        const std::string target = colon == std::string::npos ? "" : name.substr(colon + 1);
        if (verb == "move" || verb == "click" || verb == "press") {
          const auto second = target.find(':');
          const std::string kind = target.substr(0, second);
          const size_t index = second == std::string::npos ? 0U : std::stoul(target.substr(second + 1));
          bool found = false;
          for (const auto &region : inGameMenuStorage->Model().CurrentLayout().Regions) {
            if (Oot3dNativeGame::Menu::MenuHitKindName(region.Kind) != kind || region.Index != index) continue;
            // Canvas units to window pixels through the same fit the menu
            // uses, in the presentation picture the host poll last reported.
            const auto &hostMenu = nativeControlPollingState.Menu;
            const float canvasWidth = inGameMenuStorage->CanvasWidth();
            const float canvasHeight = Oot3dNativeGame::InGameMenu::kCanvasHeight;
            const auto fit = Oot3d::Renderer::FitUiPresentation(hostMenu.PictureWidth, hostMenu.PictureHeight,
                                                                canvasWidth, canvasHeight);
            input.PointerPresent = true;
            input.PictureX = hostMenu.PictureX;
            input.PictureY = hostMenu.PictureY;
            input.PictureWidth = hostMenu.PictureWidth;
            input.PictureHeight = hostMenu.PictureHeight;
            input.PointerX = static_cast<float>(hostMenu.PictureX) + fit.X +
                             (region.Area.X + region.Area.Width * 0.5F) * fit.Width / canvasWidth;
            input.PointerY = static_cast<float>(hostMenu.PictureY) + fit.Y +
                             (region.Area.Y + region.Area.Height * 0.5F) * fit.Height / canvasHeight;
            found = true;
            break;
          }
          if (!found) devLabMenuMissingTarget = name;
          input.PointerPressed = found && verb != "move";
        } else if (verb == "wheel") {
          input.PointerWheel = std::stof(target);
        } else if (verb == "pointer_out") {
          input.PointerPresent = false;
        }
      } else if (devLabMenuSteps[step].rfind("press:", 0) == 0) {
        input.PointerPressed = devLabMenuInput.PointerPressed;
      }
      devLabMenuInput = input;
    } else {
      devLabMenuInput = input;
      // One more period after the last release: the menu's refresh and the
      // presentation of the final state are then behind the answer.
      if (elapsed >= (devLabMenuSteps.size() + 1U) * period) {
        // The lab keeps driving the menu between commands (its pointer stays
        // where the last step put it, no press held), so the host's real
        // mouse over the window cannot refocus a row behind the lab's back.
        auto state = menuState();
        if (!devLabMenuMissingTarget.empty()) state["missingTarget"] = devLabMenuMissingTarget;
        finish(devLabMenuMissingTarget.empty() ? "ok" : "missing_target", std::move(state));
      }
    }
  }
}
#endif

void NativeA32WindowSession::QueueScriptedMenuPresses(const Oot3dNativeGame::NativeA32InputFrame &inputFrame) {
  if (!inputFrame.Scripted || inputFrame.ScriptSegmentIndex == nativeControlPollingState.ScriptedMenu.Segment) return;
  nativeControlPollingState.ScriptedMenu.Segment = inputFrame.ScriptSegmentIndex;
  for (uint32_t index = 0; index < inputFrame.MenuPressCount; ++index) {
    nativeControlPollingState.ScriptedMenu.Steps.push_back(Oot3dNativeGame::NativeA32MenuPressAt(inputFrame.MenuPresses, index));
    ++nativeControlPollingState.ScriptedMenu.PressesQueued;
  }
}

void NativeA32WindowSession::ApplyScriptedMenuStep(Oot3dNativeGame::InGameMenuHostInput &input) {
  if (nativeControlPollingState.ScriptedMenu.Steps.empty()) {
    nativeControlPollingState.ScriptedMenu.Tick = 0U;
    return;
  }
  // One presented frame pressed, three released: every press is an edge.
  const uint32_t phase = nativeControlPollingState.ScriptedMenu.Tick++ % 4U;
  if (phase == 0U) {
    using namespace Oot3dNativeGame;
    switch (nativeControlPollingState.ScriptedMenu.Steps.front()) {
      case kNativeMenuPressToggle: input.Toggle = true; break;
      case kNativeMenuPressUp: input.Up = true; break;
      case kNativeMenuPressDown: input.Down = true; break;
      case kNativeMenuPressLeft: input.Left = true; break;
      case kNativeMenuPressRight: input.Right = true; break;
      case kNativeMenuPressConfirm: input.Confirm = true; break;
      case kNativeMenuPressBack: input.Back = true; break;
      case kNativeMenuPressTabPrevious: input.TabPrevious = true; break;
      case kNativeMenuPressTabNext: input.TabNext = true; break;
      default: break;
    }
    ++nativeControlPollingState.ScriptedMenu.PressesApplied;
  } else if (phase == 3U) {
    nativeControlPollingState.ScriptedMenu.Steps.pop_front();
  }
}

void NativeA32WindowSession::UpdateDevFreeCamera(Oot3dNativeGame::NativeA32InputFrame &inputFrame) {
  auto &freeCamera = *nativeCandidateDispatch.DevFreeCamera;
  const Uint8 *keys = SDL_GetKeyboardState(nullptr);
  const auto &io = ImGui::GetIO();
  const bool keyboard = keys != nullptr && !io.WantCaptureKeyboard;
  // A scripted run holds the same host keys through its timeline's
  // "host_keys" (oot3d_native_a32_input.h), so acceptance does not depend on
  // window focus; they reach only these host features, never the guest.
  const uint32_t hostKeys = inputFrame.HostKeys;
  const bool toggle = (keyboard && keys[SDL_SCANCODE_F6] != 0U) ||
      (hostKeys & Oot3dNativeGame::kNativeHostKeyPhotoCamera) != 0U;
  const bool hideHud = (hostKeys & Oot3dNativeGame::kNativeHostKeyHideHud) != 0U;
  if (hideHud && !scriptedHideHudHeld && photoMode)
    photoMode->HideHud.store(!photoMode->HideHud.load(std::memory_order_relaxed), std::memory_order_relaxed);
  scriptedHideHudHeld = hideHud;
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
  const bool cameraAvailable = !devToolsTitle || devToolsTitle->CameraAvailable();
#else
  const bool cameraAvailable = true;
#endif
  if (toggle && !devFreeCameraToggleHeld && cameraAvailable) freeCamera.SetActive(!freeCamera.Active());
  devFreeCameraToggleHeld = toggle;
  const auto now = std::chrono::steady_clock::now();
  const float seconds = devFreeCameraLastRefresh.time_since_epoch().count() == 0
      ? 0.0F
      : std::min(std::chrono::duration<float>(now - devFreeCameraLastRefresh).count(), 0.1F);
  devFreeCameraLastRefresh = now;
  // Physical sources, not the game's bindings (its R is the right mouse
  // button): the mouse motion since the last refresh, the pad as it is.
  auto &sources = nativeControlPollingState;
  const float mouseX = static_cast<float>(sources.DevMouseDeltaX);
  const float mouseY = static_cast<float>(sources.DevMouseDeltaY);
  sources.DevMouseDeltaX = sources.DevMouseDeltaY = 0;
  if (!freeCamera.Active()) return;
  const auto productOwns = titleSession
      ? titleSession->PhotoCameraOwnsInput(processStorage->Memory()) : std::nullopt;
  if (productOwns) {
    const bool owns = *productOwns;
    if (!owns && devFreeCameraOwnedInput) freeCamera.ResetToGame();
    devFreeCameraOwnedInput = owns;
    if (!owns) return;
  }
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
  if (!productOwns && devToolsTitle) {
    if (!devWarpGuest) devWarpGuest = Oot3dNativeGame::MakeDevWarpProcessGuest(*processStorage, devWarpCode);
    const bool owns = devToolsTitle->CameraOwnsInput(*devWarpGuest);
    if (!owns && devFreeCameraOwnedInput) freeCamera.ResetToGame();
    devFreeCameraOwnedInput = owns;
    if (!owns) return;
  }
#endif
  // Pad: left stick moves, right stick looks (120 degrees per second), L/R
  // shoulders down/up.
  float forward = sources.DevPadLeftStick[1];
  float right = sources.DevPadLeftStick[0];
  float up = (sources.DevPadRightShoulder ? 1.0F : 0.0F) - (sources.DevPadLeftShoulder ? 1.0F : 0.0F);
  float yaw = sources.DevPadRightStick[0] * 120.0F * seconds;
  float pitch = sources.DevPadRightStick[1] * 120.0F * seconds;
  float multiplier = 1.0F;
  if (keyboard) {
    // WASD moves, Q/E down/up, Shift faster, Ctrl slower.
    forward += (keys[SDL_SCANCODE_W] ? 1.0F : 0.0F) - (keys[SDL_SCANCODE_S] ? 1.0F : 0.0F);
    right += (keys[SDL_SCANCODE_D] ? 1.0F : 0.0F) - (keys[SDL_SCANCODE_A] ? 1.0F : 0.0F);
    up += (keys[SDL_SCANCODE_E] ? 1.0F : 0.0F) - (keys[SDL_SCANCODE_Q] ? 1.0F : 0.0F);
    if (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) multiplier = 4.0F;
    if (keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL]) multiplier = 0.25F;
  }
  {
    using namespace Oot3dNativeGame;
    const auto held = [&](uint32_t key) { return (hostKeys & key) != 0U ? 1.0F : 0.0F; };
    forward += held(kNativeHostKeyCameraForward) - held(kNativeHostKeyCameraBack);
    right += held(kNativeHostKeyCameraRight) - held(kNativeHostKeyCameraLeft);
    up += held(kNativeHostKeyCameraUp) - held(kNativeHostKeyCameraDown);
  }
  // Left or right mouse button held: drag to look (0.15 degrees per pixel).
  // Not io.WantCaptureMouse: the full-window "Main Game" ImGui surface always
  // sets it, so looking never worked; only an open host menu or window
  // (DevMouseLookHeld is false then) owns the mouse.
  if (sources.DevMouseLookHeld) {
    yaw += mouseX * 0.15F;
    pitch -= mouseY * 0.15F;
  }
  const auto clampAxis = [](float value) { return std::clamp(value, -1.0F, 1.0F); };
  freeCamera.Move(clampAxis(forward), clampAxis(right), clampAxis(up), yaw, pitch, seconds, multiplier);
  // Link stays still: the game sees no pad, sticks or touch.
  inputFrame.Hid.Buttons = 0U;
  inputFrame.Hid.CirclePadX = inputFrame.Hid.CirclePadY = 0;
  inputFrame.Hid.TouchPressed = false;
  inputFrame.CStick = {};
}

void NativeA32WindowSession::PublishNativeSceneView() {
  auto &process = *processStorage;
  // Guest memory is read here; the scene environment, the duplicate check
  // and the publish belong to the renderer and run in its order.
  auto snapshot = sceneViewProbe.Capture(process.Memory());
  if (titleSession && snapshot && snapshot->Environment &&
      !titleSession->SceneEnvironmentStillCurrent(process.Memory(), *snapshot->Environment)) {
    sceneViewProbe.ObserveExternalSceneEnvironment(std::nullopt);
    snapshot = sceneViewProbe.Capture(process.Memory());
  }
  // OoT3D's PlayState, SaveContext and actor layout: another title's memory
  // there is something else, so its time and player come from its adapter.
  auto environmentTime = snapshot && Oot3dNativeGame::TitleReadsOot3dSceneTime(titleAdapter) &&
                                 !snapshot->FileSelect
      ? Oot3dNativeGame::CaptureSceneEnvironmentTime(snapshot->PlayStateAddress, process.Memory())
      : std::nullopt;
  if (environmentTime)
    environmentTime->Group = Oot3dNativeGame::CaptureNativeEnvironmentGroup(
        snapshot->PlayStateAddress, process.Memory(), &environmentTime->AuthoredScene);
  // The file select's title scene is not read for time or headers (the title
  // demo's PlayState may still be updating behind the cards, or the block may
  // read scene 0): fixed time, no group, one profile (scene-00FF).
  if (snapshot && snapshot->FileSelect)
    environmentTime = Oot3dNativeGame::SceneEnvironmentTime{
        .TimeDriven = false, .Clock = 0x8000, .Night = false, .Owner = snapshot->PlayStateAddress};
  {
    // TRIAEVUM_SCENE_VIEW_TRACE=1: per presentation frame, what the probes
    // hold when the scene view is captured (the PlayState and player the
    // Player_Update entry supplied, the snapshot's scene, camera and time).
    static const bool sceneViewTrace = std::getenv("TRIAEVUM_SCENE_VIEW_TRACE") != nullptr;
    static unsigned long sceneViewTraceFrames = 0;
    if (sceneViewTrace) {
      std::fprintf(stderr,
                   "TRIAEVUM_SCENE_VIEW frame=%lu playState=%08x timingPlayState=%08x player=%08x snapshot=%d sceneId=%d camera=%d eye=%.1f,%.1f,%.1f time=%d night=%d clock=%u driven=%d\n",
                   ++sceneViewTraceFrames, sceneViewProbe.Stats().LastPlayStateAddress,
                   playerTimingProbe.Stats().LastPlayStateAddress, playerTimingProbe.Stats().LastPlayerAddress,
                   snapshot ? 1 : 0, snapshot && snapshot->SceneId ? static_cast<int>(*snapshot->SceneId) : -1,
                   snapshot && snapshot->CameraAvailable ? 1 : 0, snapshot ? snapshot->Eye[0] : 0.0F,
                   snapshot ? snapshot->Eye[1] : 0.0F, snapshot ? snapshot->Eye[2] : 0.0F,
                   environmentTime ? 1 : 0, environmentTime && environmentTime->Night ? 1 : 0,
                   environmentTime ? static_cast<unsigned>(environmentTime->Clock) : 0U,
                   environmentTime && environmentTime->TimeDriven ? 1 : 0);
    }
  }
  // Where Link is (world position +0x28, shape yaw +0xBE: 0 faces +Z,
  // 0x4000 +X), for lights placed from F1.
  std::optional<Oot3dNativeGame::ScenePlayerPlacement> player;
  if (const uint32_t actor = Oot3dNativeGame::TitleReadsOot3dPlayerActor(titleAdapter)
                                 ? playerTimingProbe.Stats().LastPlayerAddress
                                 : 0U;
      actor != 0U) {
    Oot3dNativeGame::ScenePlayerPlacement placement;
    uint32_t bits[3]{};
    uint16_t yaw = 0;
    if (process.Memory().Read32(actor + 0x28U, &bits[0]) &&
        process.Memory().Read32(actor + 0x2CU, &bits[1]) &&
        process.Memory().Read32(actor + 0x30U, &bits[2]) &&
        process.Memory().Read16(actor + 0xBEU, &yaw)) {
      for (size_t axis = 0; axis < 3; ++axis)
        placement.Position[axis] = std::bit_cast<float>(bits[axis]);
      placement.Yaw = static_cast<float>(static_cast<int16_t>(yaw)) * (180.0F / 32768.0F);
      if (std::isfinite(placement.Position[0]) && std::isfinite(placement.Position[1]) &&
          std::isfinite(placement.Position[2]))
        player = placement;
    }
    // With TRIAEVUM_SCENE_VIEW_TRACE, also the raw placement words (oracle
    // fixtures put Link at the same spot).
    static const bool placementTrace = std::getenv("TRIAEVUM_SCENE_VIEW_TRACE") != nullptr;
    if (placementTrace) {
      uint32_t rotation[2]{};
      process.Memory().Read32(actor + 0x34U, &rotation[0]);
      process.Memory().Read32(actor + 0x38U, &rotation[1]);
      std::fprintf(stderr, "TRIAEVUM_SCENE_VIEW_PLAYER actor=%08x pos=%08x,%08x,%08x rot34=%08x,%08x yaw=%04x\n",
                   actor, bits[0], bits[1], bits[2], rotation[0], rotation[1], yaw);
    }
  }
  // A title session's environment supplies the time and the player.
  if (titleSession && snapshot)
    titleSession->SceneEnvironmentInputs(*snapshot, environmentTime, player);
  // Light gizmos also show while the developer free camera looks around.
  bool freeCamera = false;
#if defined(TRIAEVUM_DEVELOPER_TOOLS)
  freeCamera = nativeCandidateDispatch.DevFreeCamera->Active();
  if (devEmitterLog && snapshot)
    devEmitterLog->Observe(++devEmitterFrames, snapshot->PlayStateAddress, snapshot->SceneId, process.Memory());
#endif
  renderStream.Submit([&, snapshot, environmentTime, player, freeCamera] {
  sceneEnvironment->ObserveScene(snapshot ? snapshot->SceneId : std::nullopt,
      environmentTime.value_or(Oot3dNativeGame::SceneEnvironmentTime{}), player);
  sceneEnvironment->PollProfileFiles();
  const auto shadowSettings = Fast::Extension::GraphicsSettingsRuntime::Instance().SnapshotForRendering();
  picaCompositionTracker.SetRoomShadowShellsEnabled(
      shadowSettings.Environment.CasterFaces == Fast::Renderer3ds::ShadowCasterFaces::InteriorShells &&
      shadowSettings.Value.Effects.DirectionalShadows.Mode == Fast::Extension::DirectionalShadowMode::VirtualShadowMaps);
  sceneEnvironment->PublishLightGizmo(
      snapshot && snapshot->CameraAvailable ? std::optional(snapshot->Eye) : std::nullopt, freeCamera);
  if (!snapshot.has_value() ||
      snapshot->Serial == lastPublishedSceneViewSerial) {
    return;
  }
  const Fast::Extension::TitleSceneViewSubmission view{
      snapshot->GuestFunction,
      snapshot->GuestReturnAddress,
      snapshot->Left,
      snapshot->Right,
      snapshot->Bottom,
      snapshot->Top,
      snapshot->NearPlane,
      snapshot->FarPlane,
      snapshot->Eye,
      snapshot->At,
      snapshot->CameraAvailable,
      // Rooms share their scene's coordinates; another scene is another world.
      snapshot->WorldIdentity != 0U ? snapshot->WorldIdentity :
          snapshot->SceneId.has_value() ? uint64_t{*snapshot->SceneId} + 1U : 0U,
  };
  if (titleRenderBackend != nullptr &&
      titleRenderBackend->PublishSceneView(view)) {
    lastPublishedSceneViewSerial = snapshot->Serial;
    ++publishedSceneViewCount;
  }
  });
}

// Guest memory and guest interrupts belong to the guest. The renderer
// reaches them only from a command the guest waits for (inline or Run);
// anything else would race the running guest, so it fails instead.
void NativeA32WindowSession::RequireStoppedGuest(const char *access) {
  if (renderStream.InCommand() && !renderStream.InSynchronousCommand()) {
    throw std::runtime_error(
        std::string("renderer reached guest state while the guest was running (") + access + ")");
  }
}

std::vector<Fast::Renderer3ds::PicaTextureCopyReference> NativeA32WindowSession::CollectGuestCopyReferences() {
  auto &submissionQueue = *submissionQueueStorage;
  std::vector<Fast::Renderer3ds::PicaTextureCopyReference> references;
  submissionQueue.CollectLiveCopyReferences(references);
  for (const auto& draw : submissionQueue.PendingDraws()) {
    for (const auto& resource : draw.Resources) {
      references.insert(references.end(), resource.CopyReferences.begin(),
                        resource.CopyReferences.end());
    }
  }
  for (const auto& plan : picaPresentationScheduler.PendingDraws()) {
    Oot3dNativeGame::CollectOot3dPicaPlanCopyReferences(plan, references);
  }
  return references;
}

void NativeA32WindowSession::PinGpuCopyResources(const Oot3dNativeGame::Oot3dPicaVisualFrameViewSample& sample) {
  auto &api = *apiPointer;
  pinnedCopyReferences = guestCopyReferences;
  if (previousVisualFrame) {
    Oot3dNativeGame::CollectOot3dPicaFrameCopyReferences(
        *previousVisualFrame, pinnedCopyReferences);
  }
  if (latestVisualFrame) {
    Oot3dNativeGame::CollectOot3dPicaFrameCopyReferences(
        *latestVisualFrame, pinnedCopyReferences);
  }
  // The active sample may already have left the accumulator, or may be
  // the new frame before it replaces latestVisualFrame.
  for (const auto& draw : sample.Draws) {
    if (draw.BasePlan != nullptr) {
      Oot3dNativeGame::CollectOot3dPicaPlanCopyReferences(
          *draw.BasePlan, pinnedCopyReferences);
    }
  }
  // Copy versions a superseded visual frame produced only natively are
  // imported from the native dependency namespace, never the reverse.
  api.SetCanonicalPicaRenderTargetNamespace(kNativeDependencyRenderTargetNamespace);
  if (!api.SetPinnedPicaTextureCopies(pinnedCopyReferences, &renderError)) {
    throw std::runtime_error("native PICA copy retention failed: " + renderError);
  }
}

NativeA32FrameWaits NativeA32WindowSession::FrameWaitValues() const {
  const auto stream = renderStream.Waits();
  constexpr double ns = 1.0e-9;
  // The order of kNativeA32FrameWaitNames.
  return {framesInFlightWaitSeconds,
          frameStartDrainSeconds,
          static_cast<double>(rendererStartFrameNanoseconds.load(std::memory_order_relaxed)) * ns,
          dependencyFlushDrainSeconds[0],
          dependencyFlushExecuteSeconds[0],
          dependencyFlushDrainSeconds[1],
          dependencyFlushExecuteSeconds[1],
          static_cast<double>(stream.FrameEndBackPressureNanoseconds) * ns,
          static_cast<double>(stream.DrainNanoseconds) * ns,
          static_cast<double>(stream.RunCommandNanoseconds) * ns,
          static_cast<double>(stream.FramesInFlightWaits),
          static_cast<double>(synchronousFrameStarts),
          static_cast<double>(rendererStartFrames.load(std::memory_order_relaxed)),
          static_cast<double>(dependencyFlushes[0]),
          static_cast<double>(dependencyFlushes[1]),
          static_cast<double>(stream.FrameEndSubmits),
          static_cast<double>(stream.Drains)};
}

bool NativeA32WindowSession::FlushNativeDependencies(bool duringSubmit) {
  auto &api = *apiPointer;
  // The accumulator is guest-owned, so whether there is dependency work is
  // known here; only real work waits for the renderer.
  if (!picaPresentationScheduler.ViewDependencyWork(dependencySampleScratch))
    return false;
  // PERF profile: the wait for the worker and the flush itself, per call site.
  const auto flushStart = std::chrono::steady_clock::now();
  const uint64_t drainBefore = renderStream.Waits().DrainNanoseconds;
  struct FlushTiming {
    NativeA32WindowSession& Session;
    std::chrono::steady_clock::time_point Start;
    uint64_t DrainBefore;
    size_t Site;
    ~FlushTiming() {
      const double drain =
          static_cast<double>(Session.renderStream.Waits().DrainNanoseconds - DrainBefore) * 1.0e-9;
      const double total = std::chrono::duration<double>(std::chrono::steady_clock::now() - Start).count();
      Session.dependencyFlushDrainSeconds[Site] += drain;
      Session.dependencyFlushExecuteSeconds[Site] += total > drain ? total - drain : 0.0;
      ++Session.dependencyFlushes[Site];
    }
  } flushTiming{*this, flushStart, drainBefore, duringSubmit ? size_t{1} : size_t{0}};
  // Synchronous: raw copies read and write guest memory and signal PPF
  // while the guest waits.
  bool flushed = false;
  renderStream.Run([&] {
    // Without an acquired image the flush waits; PPF arrives later, as it
    // may on hardware.
    if (rendererFrameSkipped) return;
    guestCopyReferences = CollectGuestCopyReferences();
    PinGpuCopyResources(dependencySampleScratch);
    if (!picaPresentationScheduler.Execute(
            api, dependencySampleScratch, kNativeDependencyRenderTargetNamespace,
            Oot3dNativeGame::Oot3dPicaPresentationExecutionKind::DependencyFlush,
            false, &renderError)) {
      throw std::runtime_error("native PICA dependency flush failed: " + renderError);
    }
    flushed = true;
  });
  return flushed;
}

void NativeA32WindowSession::ExecuteVisualSample(const Oot3dNativeGame::Oot3dPicaVisualFrameViewSample &sample, Oot3dNativeGame::Oot3dPicaPresentationExecutionKind kind, bool present, const Fast::Extension::NativeFrameTemporalSample& temporalSample, uint64_t renderTargetNamespace) {
  auto &api = *apiPointer;
  const auto started = std::chrono::steady_clock::now();
  (void)api.PublishPicaFrameTemporalSample(temporalSample);
  // Only displayed samples advance the grass colliders: the authoritative
  // replay of a new frame is not shown, and taking it as the previous position
  // gave the next displayed sample a backward sweep.
  if (present) Fast::Extension::GrassInteractionBridge::Instance().SelectSample(temporalSample);
  PinGpuCopyResources(sample);
  if (!picaPresentationScheduler.Execute(
          api, sample, renderTargetNamespace, kind,
          present, &renderError)) {
    throw std::runtime_error(
        "native PICA scheduled presentation failed: " + renderError);
  }
  const double elapsed = SecondsSince(started);
  if (present) {
    capturedTemporalSample = temporalSample;
  }
  rendererTiming->PicaBackendSeconds += elapsed;
  rendererTiming->VisualReplaySeconds += elapsed;
}

} // namespace Oot3dA32Window
