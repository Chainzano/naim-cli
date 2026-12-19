#pragma once

#include <iosfwd>

namespace naim::cli {

// While an object exists, the standard output of the program and of its child
// processes goes to the standard error. So a library and its tools can show
// their progress, and the output has only the answer of the command.
class OutputToError final {
 public:
  OutputToError();
  ~OutputToError();
  OutputToError(const OutputToError&) = delete;
  OutputToError& operator=(const OutputToError&) = delete;

 private:
  std::streambuf* buffer_;
  int output_;
};

}  // namespace naim::cli
