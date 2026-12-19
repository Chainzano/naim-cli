#pragma once

#include <cstdio>
#include <string>
#include <vector>

namespace naim::cli {

class ChildProcess final {
 public:
  // Starts a program of $PATH and waits for its end. nullptr: the program uses
  // the terminal of this one. Gives the exit code, or 128 plus the number of
  // the signal. Throws ClientRequestError if the program does not start.
  static int Run(std::vector<std::string> arguments, std::FILE* in = nullptr,
                 std::FILE* out = nullptr);
};

}  // namespace naim::cli
