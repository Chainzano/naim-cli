#include "naim/cli/stop_signal.h"

#include <chrono>
#include <csignal>
#include <cstdlib>

namespace naim::cli {
namespace {

volatile std::sig_atomic_t requested = 0;

void Request(int) { requested = 1; }

}  // namespace

StopSignal::StopSignal() {
  requested = 0;
  std::signal(SIGINT, Request);
  std::signal(SIGTERM, Request);
  watch_ = std::jthread([this](std::stop_token end) { Watch(end); });
}

StopSignal::~StopSignal() {
  std::signal(SIGINT, SIG_DFL);
  std::signal(SIGTERM, SIG_DFL);
}

void StopSignal::Watch(std::stop_token end) {
  using namespace std::chrono_literals;
  while (requested == 0) {
    if (end.stop_requested()) {
      return;
    }
    std::this_thread::sleep_for(100ms);
  }
  stop_.request_stop();
  for (int step = 0; step < 50; ++step) {
    if (end.stop_requested()) {
      return;
    }
    std::this_thread::sleep_for(100ms);
  }
  std::_Exit(0);
}

}  // namespace naim::cli
