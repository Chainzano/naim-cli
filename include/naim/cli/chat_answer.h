#pragma once

#include <iosfwd>
#include <string>

#include "naim/client/event_handler.h"

namespace naim::cli {

// Takes the answer of chat.stream, and writes its text while it comes.
class ChatAnswer final : public client::EventHandler {
 public:
  // json: write each event as a line of JSON. Without it, only the text.
  ChatAnswer(bool json, std::ostream& out) : json_(json), out_(out) {}

  bool OnEvent(const client::ServerEvent& event) override;
  bool KeepWaiting() override;

  const std::string& Text() const { return text_; }
  // The cause if the plane could not answer.
  const std::string& Error() const { return error_; }

 private:
  bool json_;
  std::ostream& out_;
  std::string text_;
  std::string error_;
};

}  // namespace naim::cli
