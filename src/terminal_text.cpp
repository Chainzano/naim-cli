#include "naim/cli/terminal_text.h"

#include <unicode/utf8.h>

#include <algorithm>
#include <utility>

namespace naim::cli {

std::string TerminalText::Line(std::string text) { return Clean(std::move(text), false); }

std::string TerminalText::Text(std::string text) { return Clean(std::move(text), true); }

std::string TerminalText::Clean(std::string text, const bool keep_lines) {
  // Raw responses can contain invalid UTF-8. Decode before checking C1
  // controls, since a continuation byte can also be part of ordinary text.
  std::size_t written = 0;
  for (std::size_t at = 0; at < text.size();) {
    const auto start = at;
    UChar32 code;
    U8_NEXT(text.data(), at, text.size(), code);
    const bool layout = keep_lines && (code == '\n' || code == '\t');
    if (!layout && (code < 0x20 || (code >= 0x7f && code <= 0x9f))) {
      text[written++] = ' ';
    } else {
      for (auto index = start; index < at; ++index) {
        text[written++] = text[index];
      }
    }
  }
  text.resize(written);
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
