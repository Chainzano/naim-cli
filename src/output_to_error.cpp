#include "naim/cli/output_to_error.h"

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include <cerrno>
#include <cstdio>
#include <iostream>
#include <system_error>

namespace naim::cli {
namespace {

#ifdef _WIN32
int close(int file) { return _close(file); }
int dup(int file) { return _dup(file); }
int dup2(int from, int to) { return _dup2(from, to); }

int Output() { return _fileno(stdout); }
int Error() { return _fileno(stderr); }
#else
using ::close;
using ::dup;
using ::dup2;

int Output() { return STDOUT_FILENO; }
int Error() { return STDERR_FILENO; }
#endif

}  // namespace

OutputToError::OutputToError() : buffer_(std::cout.rdbuf()), output_(dup(Output())) {
  std::cout.flush();
  std::fflush(stdout);
  if (output_ < 0 || dup2(Error(), Output()) < 0) {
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
  dup2(output_, Output());
  close(output_);
  std::cout.rdbuf(buffer_);
}

}  // namespace naim::cli
