#include "naim/cli/terminal_text.h"

#include <algorithm>

namespace naim::cli {

std::string TerminalText::Line(std::string text) {
  std::ranges::replace_if(
      text, [](const unsigned char letter) { return letter < 0x20 || letter == 0x7f; }, ' ');
  return text;
}

std::size_t TerminalText::Width(const std::string& text) {
  return static_cast<std::size_t>(std::ranges::count_if(
      text, [](const unsigned char letter) { return (letter & 0xc0) != 0x80; }));
}

std::string TerminalText::Short(const std::string& text, const std::size_t limit) {
  if (Width(text) <= limit) {
    return text;
  }
  std::size_t end = 0;
  for (std::size_t count = 0; end < text.size(); ++end) {
    const bool starts = (static_cast<unsigned char>(text[end]) & 0xc0) != 0x80;
    if (starts && count++ == limit - 3) {
      break;
    }
  }
  return text.substr(0, end) + "...";
}

}  // namespace naim::cli
