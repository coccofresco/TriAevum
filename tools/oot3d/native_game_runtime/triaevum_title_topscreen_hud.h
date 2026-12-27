#pragma once

#include "oot3d_top_screen_camera_guest.h"
#include "oot3d_top_screen_config.h"
#include "oot3d_top_screen_guest_addresses.h"

#include <array>
#include <cstdint>
#include <span>

// The TopScreen HUD in a title that is OoT3D in a compilation of its own and
// keeps its two-screen interface otherwise: in play the hearts, magic, rupees,
// buttons and minimap go to the upper screen, with the profile's D-pad
// shortcuts and free camera.
namespace Oot3dNativeGame {

struct TitleTopScreenHud {
  // A place of the 320x240 lower screen, touched for a button of the HUD.
  struct TouchPoint {
    std::uint16_t X = 0U;
    std::uint16_t Y = 0U;
  };

  // The objects the HUD reads, by their EUR addresses.
  std::span<const TopScreenGuestAddressRange> Addresses;
  // The Quest renderer: before its models are submitted, once its buffer is
  // built, and before it draws with r0 = the PlayState (EUR 0x0042B86C,
  // 0x0042B884 and 0x0042B9F4).
  std::uint32_t QuestSubmitModels = 0U;
  std::uint32_t QuestMaterialized = 0U;
  std::uint32_t QuestDraw = 0U;
  // The minimap's projection, and where its caller goes on (EUR 0x002FBC50
  // called at 0x0041EB28).
  std::uint32_t MinimapPrepare = 0U;
  std::uint32_t MinimapPrepareReturn = 0U;
  // The message window, for the notes on the staff it shows, and how many bytes
  // more it has before what it draws than EUR's at 0x005C1878.
  std::uint32_t MessageContext = 0U;
  std::uint32_t MessageContextInserted = 0U;
  // The song's name over the staff while the ocarina is played, and the sound
  // of putting the staff away (EUR 0x0037547C, with the gain and the reverb it
  // is passed the addresses of, 0x0054AC20 and 0x0054AC24).
  TopScreenSongTextCode SongText;
  std::uint32_t PlaySound = 0U;
  std::uint32_t SoundGain = 0U;
  std::uint32_t SoundReverb = 0U;
  // The equipment and direct item shortcuts, and the function that says which
  // item a slot holds (r1 = the slot; EUR 0x002C3970).
  TopScreenGameplayActionCode Actions;
  std::uint32_t SlotItem = 0U;
  // The free camera, in place of Camera_Update.
  TopScreenCameraCode Camera;
  // The camera's distance from Link as the game has just eased it (s0; EUR
  // 0x0023A930), where it is kept on the stack, and where the game goes on when
  // the camera's pitch follows Link's and when it may not.
  std::uint32_t CameraDistance = 0U;
  std::uint32_t CameraDistanceStack = 0U;
  std::uint32_t CameraDistanceFollow = 0U;
  std::uint32_t CameraDistanceKeep = 0U;
  // A view's projection (r4 = the view, its angle at +0x10; EUR 0x00478EB8),
  // before the angle is read and after it last is.
  std::uint32_t ViewAngle = 0U;
  std::uint32_t ViewAngleRead = 0U;
  TouchPoint View;
  TouchPoint Ocarina;
  TouchPoint ItemZr;
  TouchPoint ItemZl;
  // The tabs that open the pages from play.
  TouchPoint Items;
  TouchPoint Gear;
  TouchPoint Map;
};

// The player's TopScreen configuration as this HUD can carry it out.
inline TopScreenUiConfig ResolveTitleTopScreenHudConfig(TopScreenUiConfig config) noexcept {
  // The overlay's own controls belong to the full profile.
  config.TouchLayout = false;
  return config;
}

} // namespace Oot3dNativeGame
