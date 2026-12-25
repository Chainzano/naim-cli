#pragma once

#include <cstdio>
#include <filesystem>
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
  // Starts a program with arguments that can contain native file paths.
  static int RunNative(const std::vector<std::filesystem::path>& arguments, std::FILE* in = nullptr,
                       std::FILE* out = nullptr);
  // Runs the command configured by the user to edit a file.
  static int RunEditor(const std::string& command, const std::filesystem::path& file);
};

}  // namespace naim::cli
