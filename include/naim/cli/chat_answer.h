#pragma once

#include <iosfwd>
#include <string>

#include "naim/cli/event_writer.h"
#include "naim/client/event_handler.h"

namespace naim::cli {

// Takes the answer of chat.stream, and writes its text while it comes.
class ChatAnswer final : public client::EventHandler {
 public:
  // json: write each event as a line of JSON. Without it, only the text.
  ChatAnswer(bool json, std::ostream& out) : json_(json), out_(out), events_(out, json) {}

  bool OnEvent(const client::ServerEvent& event) override;
  bool KeepWaiting() override;

  const std::string& Text() const { return text_; }
  ExitCode Finish(std::ostream& error) const {
    return events_.Finish(error, EventWriter::End::kChatAnswer);
  }

 private:
  bool json_;
  std::ostream& out_;
  EventWriter events_;
  std::string text_;
  std::string public_text_;
};

}  // namespace naim::cli
