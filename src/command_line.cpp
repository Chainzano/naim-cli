#include "naim/cli/command_line.h"

#include <algorithm>

#include "naim/client/client_request_error.h"

namespace naim::cli {

std::vector<std::string> CommandLine::Arguments(const int argc, const char* const* argv) {
  std::vector<std::string> arguments;
  // The argument before this one is an option that needs a value.
  bool is_value = false;
  for (int at = 1; at < argc; ++at) {
    const std::string_view text = argv[at];
    const auto equal = text.find('=');
    if (is_value || !text.starts_with("--")) {
      arguments.push_back(Escape(text));
      is_value = false;
    } else if (equal == std::string_view::npos) {
      arguments.emplace_back(text);
      is_value = text != "--help" && text != "--version";
    } else if (equal + 1 == text.size()) {
      throw client::ClientRequestError("An option has no value after '='. Use --name \"\".");
    } else {
      arguments.push_back(std::string(text.substr(0, equal + 1)) + Escape(text.substr(equal + 1)));
    }
  }
  std::ranges::reverse(arguments);
  return arguments;
}

std::string CommandLine::Escape(const std::string_view value) {
  if (value.size() < 2 || !value.starts_with('[') || !value.ends_with(']')) {
    return std::string(value);
  }
  std::string escaped = "[[";
  for (const char letter : value.substr(1, value.size() - 2)) {
    escaped.append(2, letter);
  }
  return escaped + "]]";
}

}  // namespace naim::cli
