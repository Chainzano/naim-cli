#include "naim/cli/chat_answer.h"

#include <nlohmann/json.hpp>
#include <ostream>

#include "naim/cli/event_writer.h"
#include "naim/cli/interrupt.h"
#include "naim/cli/terminal_text.h"

namespace naim::cli {

using nlohmann::json;

bool ChatAnswer::OnEvent(const client::ServerEvent& event) {
  if (json_) {
    EventWriter(out_).OnEvent(event);
  }
  const auto data = json::parse(event.data, nullptr, false);
  if (event.name == "delta" && data.is_object()) {
    const auto part = data.value("delta", "");
    text_ += part;
    if (!json_) {
      out_ << TerminalText::Text(part) << std::flush;
    }
  } else if (event.name == "error") {
    const auto error = data.is_object() ? data.value("error", json()) : json();
    error_ = error.is_object() ? TerminalText::Line(error.value("message", "")) : "";
    error_ = error_.empty() ? "The plane could not answer." : error_;
  }
  return out_.good() && KeepWaiting();
}

bool ChatAnswer::KeepWaiting() { return !Interrupt::Requested(); }

}  // namespace naim::cli
