#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace naim::cli {

// What a local command made. The program writes `text`, or `answer` with
// --output json.
struct LocalResult {
  // null: the command has no result, for example a server that stopped.
  nlohmann::json answer;
  // Empty if the library wrote the text during the work.
  std::string text;
  // Why the work is not complete.
  std::optional<std::string> failure;
};

}  // namespace naim::cli
