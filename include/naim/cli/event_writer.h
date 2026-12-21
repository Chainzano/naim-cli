#pragma once

#include <iosfwd>
#include <string>

#include "naim/cli/exit_code.h"

#include "naim/client/event_handler.h"

namespace naim::cli {

// Writes each event of a stream as one line of JSON.
class EventWriter final : public client::EventHandler {
 public:
  explicit EventWriter(std::ostream& out, bool write = true) : out_(out), write_(write) {}

  enum class End { kTransport, kChatResult, kChatAnswer };

  bool OnEvent(const client::ServerEvent& event) override;
  ExitCode Finish(std::ostream& error, End expected) const;

 private:
  std::ostream& out_;
  bool write_;
  bool seen_event_ = false;
  bool completed_ = false;
  bool tool_required_ = false;
  ExitCode result_ = ExitCode::kDone;
  std::string reason_;
};

}  // namespace naim::cli
