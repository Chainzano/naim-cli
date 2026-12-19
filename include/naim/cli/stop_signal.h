#pragma once

#include <stop_token>
#include <thread>

namespace naim::cli {

// Asks for a stop when the program gets SIGTERM or Ctrl+C. Work that does not
// end in 5 seconds is cut: the program ends with the exit code 0. This is usual
// for the node agent, because it waits up to 30 seconds for an assignment. Not
// more than one object can live.
class StopSignal final {
 public:
  StopSignal();
  ~StopSignal();
  StopSignal(const StopSignal&) = delete;
  StopSignal& operator=(const StopSignal&) = delete;

  std::stop_token Token() const { return stop_.get_token(); }

 private:
  void Watch(std::stop_token end);

  std::stop_source stop_;
  std::jthread watch_;
};

}  // namespace naim::cli
