#pragma once

#include <nlohmann/json.hpp>

#include "naim/operations/operation.h"

namespace naim::cli {

// The operation that a command runs.
struct OperationCall {
  const operations::Operation& operation;
  // See OperationArguments.
  nlohmann::json arguments;
};

}  // namespace naim::cli
