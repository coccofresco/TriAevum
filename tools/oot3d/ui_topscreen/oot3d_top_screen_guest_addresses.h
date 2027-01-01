#pragma once

#include <cstdint>
#include <span>

// The guest addresses the TopScreen HUD reads and hooks, for a revision of the
// game other than the EUR one they are written for. The HUD names each object
// by its EUR address; a later compilation keeps the same objects, laid out the
// same, elsewhere. Its title adapter lists where.
namespace Oot3dNativeGame {

// One object, or one run of objects that kept their distances.
struct TopScreenGuestAddressRange {
  std::uint32_t Eur = 0U;
  std::uint32_t Size = 0U;
  std::uint32_t Title = 0U;
};

// The game's functions a song's name is drawn into a texture with, as EUR has
// them: allocate, create, destroy and free a text, and where the interface's
// update calls them from.
struct TopScreenSongTextCode {
  std::uint32_t Allocate = 0x00313CE0U;
  std::uint32_t Create = 0x002F57F0U;
  std::uint32_t Destroy = 0x002F6944U;
  std::uint32_t Free = 0x003525D4U;
  std::uint32_t Update = 0x0041E988U;
  // A word of code that holds the address of what has the language, or 0 in a
  // game of one language.
  std::uint32_t LanguageOwner = 0x003448C8U;
};

// The game's functions an equipment shortcut calls, and the Player's two words
// that start the use of an item slot (which one, and that it is to be used), as
// EUR has them.
struct TopScreenGameplayActionCode {
  // r0 = the kind of equipment, r1 = which; 0 takes the UI action contract's.
  std::uint32_t ChangeEquipment = 0U;
  std::uint32_t PlayerSetEquipmentData = 0x0034913CU;
  std::uint32_t PlayerPlaySfx = 0x0036F59CU;
  std::uint32_t PlayerUsedSlot = 0x29E4U;
  std::uint32_t PlayerUsesSlot = 0x29E8U;
};

namespace Detail {
inline std::span<const TopScreenGuestAddressRange> TopScreenGuestAddressRanges{};
} // namespace Detail

// Chosen once, before the HUD reads the guest; an empty table is EUR's. The
// ranges must outlive every reader.
inline void SelectTopScreenGuestAddresses(std::span<const TopScreenGuestAddressRange> ranges) noexcept {
  Detail::TopScreenGuestAddressRanges = ranges;
}

// Where the running title keeps what EUR has at this address, or 0 (never
// mapped, so reading it fails) for what its adapter does not list. Only for
// the fixed addresses written in the code: a pointer read from the guest is
// the title's own already.
[[nodiscard]] inline std::uint32_t TopScreenGuestAddress(std::uint32_t eur) noexcept {
  const auto ranges = Detail::TopScreenGuestAddressRanges;
  if (ranges.empty()) return eur;
  for (const auto &range : ranges)
    if (eur - range.Eur < range.Size) return range.Title + (eur - range.Eur);
  return 0U;
}

} // namespace Oot3dNativeGame
