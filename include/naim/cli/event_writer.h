#pragma once

#include <iosfwd>

#include "naim/client/event_handler.h"

namespace naim::cli {

// Writes each event of a stream as one line of JSON.
class EventWriter final : public client::EventHandler {
 public:
  explicit EventWriter(std::ostream& out) : out_(out) {}

  bool OnEvent(const client::ServerEvent& event) override;

 private:
  std::ostream& out_;
};

}  // namespace naim::cli
