#include "naim/cli/output_to_error.h"

#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <iostream>
#include <system_error>

namespace naim::cli {

OutputToError::OutputToError() : buffer_(std::cout.rdbuf()), output_(dup(STDOUT_FILENO)) {
  std::cout.flush();
  std::fflush(stdout);
  if (output_ < 0 || dup2(STDERR_FILENO, STDOUT_FILENO) < 0) {
    const int reason = errno;
    if (output_ >= 0) {
      close(output_);
    }
    throw std::system_error(reason, std::generic_category(), "cannot change the output");
  }
  std::cout.rdbuf(std::cerr.rdbuf());
}

OutputToError::~OutputToError() {
  std::cout.flush();
  std::fflush(stdout);
  dup2(output_, STDOUT_FILENO);
  close(output_);
  std::cout.rdbuf(buffer_);
}

}  // namespace naim::cli
