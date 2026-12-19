#pragma once

namespace naim::cli {

enum class ExitCode {
  kDone = 0,
  // The controller answered with an error.
  kRefused = 1,
  // The command or its input is wrong. Nothing was sent.
  kWrongCommand = 2,
  // There is no complete answer, or the program cannot write it. The operation
  // can be done or not.
  kNoAnswer = 3,
};

}  // namespace naim::cli
