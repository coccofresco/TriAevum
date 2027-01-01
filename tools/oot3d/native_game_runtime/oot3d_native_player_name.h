#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

// The text the system software keyboard returns. The runtime has no such
// keyboard, so the player keeps the name in player_name.txt beside the
// configuration (UTF-8, first line); it is read each time a game asks.
namespace Oot3dNativeGame {

// The first line without a byte order mark or surrounding blanks, as UTF-16.
// Empty when it is not valid UTF-8, holds a control character or one outside
// the basic plane: the games' fonts have none.
inline std::u16string DecodePlayerName(std::string_view text) {
  if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
  text = text.substr(0, text.find_first_of("\r\n"));
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
  std::u16string name;
  for (std::size_t index = 0; index < text.size();) {
    const auto lead = static_cast<std::uint8_t>(text[index]);
    const std::size_t length = lead < 0x80U ? 1U : (lead & 0xE0U) == 0xC0U ? 2U : (lead & 0xF0U) == 0xE0U ? 3U : 0U;
    if (length == 0U || index + length > text.size()) return {};
    std::uint32_t code = length == 1U ? lead : lead & (0xFFU >> (length + 1U));
    for (std::size_t next = 1; next < length; ++next) {
      const auto trail = static_cast<std::uint8_t>(text[index + next]);
      if ((trail & 0xC0U) != 0x80U) return {};
      code = (code << 6U) | (trail & 0x3FU);
    }
    constexpr std::uint32_t kLowest[]{0U, 0U, 0x80U, 0x800U};
    if (code < kLowest[length] || code < 0x20U || code == 0x7FU || (code >= 0xD800U && code <= 0xDFFFU)) return {};
    name.push_back(static_cast<char16_t>(code));
    index += length;
  }
  return name;
}

inline std::u16string ReadPlayerName(const std::filesystem::path& path, std::u16string fallback) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return fallback;
  const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  auto name = DecodePlayerName(text);
  return name.empty() ? std::move(fallback) : std::move(name);
}

}  // namespace Oot3dNativeGame
