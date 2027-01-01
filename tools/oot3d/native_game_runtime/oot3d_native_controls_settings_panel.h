#pragma once

#include "fast/extension/graphics_settings_window.h"
#include "oot3d_native_control_config.h"
#include "oot3d_top_screen_config.h"
#include "triaevum_title_presentation.h"

#include <memory>

namespace Oot3dNativeGame {

// `topScreenHudOnly`: `topScreen` is that of a title with TopScreen's HUD,
// shortcuts and camera alone, without the profile's gameplay options.
std::shared_ptr<Fast::Extension::GraphicsSettingsPanelTab>
CreateNativeControlsSettingsPanel(
    std::shared_ptr<NativeControlConfigRuntime> controls,
    std::shared_ptr<TopScreenUiConfigRuntime> topScreen,
    TitleGameplayOptionSet titleGameplay = {},
    bool nativeButtonOverlay = false,
    bool topScreenHudOnly = false);

} // namespace Oot3dNativeGame
