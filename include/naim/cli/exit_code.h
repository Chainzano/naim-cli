#pragma once

namespace naim::cli {

enum class ExitCode {
  kDone = 0,
  // The controller refused the operation.
  kRefused = 1,
  // The command or its input is wrong. Nothing was sent.
  kWrongCommand = 2,
  // The controller gave no complete answer. The operation can be done or not.
  kNoAnswer = 3,
};

}  // namespace naim::cli
