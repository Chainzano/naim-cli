#pragma once

#include <string>

namespace naim::cli {

// Text of a controller for a terminal.
class TerminalText final {
 public:
  // One line without control characters, which can change the terminal.
  static std::string Line(std::string text);
  // The same, but with the ends of the lines and the tabs.
  static std::string Text(std::string text);
  // The number of characters of a UTF-8 text.
  static std::size_t Width(const std::string& text);
  // Not more than `limit` characters. A shorter text ends with "...".
  static std::string Short(const std::string& text, std::size_t limit);

 private:
  static std::string Clean(std::string text, bool keep_lines);
};

}  // namespace naim::cli
