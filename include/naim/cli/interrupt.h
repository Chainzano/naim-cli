#pragma once

namespace naim::cli {

// While this object lives, the first Ctrl+C does not end the program: it only
// sets Requested. The second ends it. Not more than one object can live.
class Interrupt final {
 public:
  Interrupt();
  ~Interrupt();
  Interrupt(const Interrupt&) = delete;
  Interrupt& operator=(const Interrupt&) = delete;

  static bool Requested();

 private:
  void (*before_)(int);
};

}  // namespace naim::cli
