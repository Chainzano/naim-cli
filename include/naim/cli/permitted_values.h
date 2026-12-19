#pragma once

#include <string>
#include <utility>
#include <vector>

namespace naim::cli {

// The check of an option that has only some values. The error does not show the
// wrong value, as that of CLI::IsMember does.
class PermittedValues final {
 public:
  explicit PermittedValues(std::vector<std::string> values) : values_(std::move(values)) {}

  // The error, or an empty text.
  std::string operator()(const std::string& value) const;

 private:
  std::vector<std::string> values_;
};

}  // namespace naim::cli
