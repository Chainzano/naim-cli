#pragma once

#include <nlohmann/json.hpp>

namespace naim::cli {

// Makes a JSON merge patch (RFC 7396).
class MergePatch final {
 public:
  // The patch that changes `before` to `after`: an empty object if they are
  // equal. Both are objects. A merge patch cannot set a field to null.
  static nlohmann::json Build(const nlohmann::json& before, const nlohmann::json& after);
};

}  // namespace naim::cli
