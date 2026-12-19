#include "naim/cli/permitted_values.h"

#include <algorithm>

namespace naim::cli {

std::string PermittedValues::operator()(const std::string& value) const {
  if (std::ranges::contains(values_, value)) {
    return {};
  }
  std::string error = "the value must be one of:";
  for (const auto& permitted : values_) {
    error += " " + permitted;
  }
  return error;
}

}  // namespace naim::cli
