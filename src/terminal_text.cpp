#include "naim/cli/terminal_text.h"

#include <algorithm>
#include <utility>

namespace naim::cli {

std::string TerminalText::Line(std::string text) { return Clean(std::move(text), false); }

std::string TerminalText::Text(std::string text) { return Clean(std::move(text), true); }

std::string TerminalText::Clean(std::string text, const bool keep_lines) {
  for (std::size_t at = 0; at < text.size(); ++at) {
    const auto letter = static_cast<unsigned char>(text[at]);
    if (keep_lines && (letter == '\n' || letter == '\t')) {
      continue;
    }
    // In UTF-8, the control characters U+0080 to U+009F start with 0xC2.
    const bool second_set = letter == 0xc2 && at + 1 < text.size() &&
                            static_cast<unsigned char>(text[at + 1]) < 0xa0;
    if (letter < 0x20 || letter == 0x7f || second_set) {
      text.replace(at, second_set ? 2 : 1, " ");
    }
  }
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
