#include "naim/cli/interrupt.h"

#include <csignal>

namespace naim::cli {
namespace {

volatile std::sig_atomic_t requested = 0;

}  // namespace

Interrupt::Interrupt() {
  requested = 0;
  before_ = std::signal(SIGINT, [](int) {
    requested = 1;
    std::signal(SIGINT, SIG_DFL);
  });
}

Interrupt::~Interrupt() { std::signal(SIGINT, before_); }

bool Interrupt::Requested() { return requested != 0; }

}  // namespace naim::cli
