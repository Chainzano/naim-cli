#include "naim/cli/chat_answer.h"

#include <nlohmann/json.hpp>
#include <ostream>

#include "naim/cli/interrupt.h"
#include "naim/cli/terminal_text.h"

namespace naim::cli {

using nlohmann::json;

bool ChatAnswer::OnEvent(const client::ServerEvent& event) {
  if (!events_.OnEvent(event)) {
    return false;
  }
  const auto data = json::parse(event.data, nullptr, false);
  const auto field = [](const json& object, const char* key) {
    const auto found = object.find(key);
    return found == object.end() || !found->is_string() ? std::string{}
                                                        : found->get<std::string>();
  };
  const auto append = [&](const std::string& part) {
    text_ += part;
    if (!json_) {
      out_ << TerminalText::Text(part) << std::flush;
    }
  };
  if (event.name == "delta") {
    append(field(data, "delta"));
  } else if (event.name == "complete" && text_.empty() && data.is_object()) {
    append(field(data.value("message", json()), "content"));
  } else if (event.name == "response.delta") {
    // public-v1 can replace provisional text when it retries a response.
    public_text_ += field(data, "delta");
  } else if (event.name == "response.reset") {
    public_text_ = field(data, "text");
  } else if (event.name == "response.completed") {
    append(field(data, "text"));
  } else if (event.name == "response.failed" || event.name == "response.tool_required") {
    append(public_text_);
  }
  return out_.good() && KeepWaiting();
}

bool ChatAnswer::KeepWaiting() { return !Interrupt::Requested(); }

}  // namespace naim::cli
