#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace naim::cli {

// Prepares the arguments of the program for CLI11, so that each value comes to
// the command without a change.
class CommandLine final {
 public:
  // The arguments without the name of the program, the last one first. Throws
  // ClientRequestError for "--name=": CLI11 would use the next argument as the
  // value.
  static std::vector<std::string> Arguments(int argc, const char* const* argv);

 private:
  // CLI11 reads "[a,b]" as a list and "[[aa]]" as "[a]". The second form with
  // each character two times gives the first text.
  static std::string Escape(std::string_view value);
};

}  // namespace naim::cli
