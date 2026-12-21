#include "naim/cli/event_writer.h"

#include <nlohmann/json.hpp>
#include <ostream>
#include <utility>

#include "naim/cli/terminal_text.h"

namespace naim::cli {

using nlohmann::json;

namespace {

std::string TextField(const json& object, const char* field) {
  const auto found = object.find(field);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

std::string FailureReason(const json& data) {
  const auto error = data.find("error");
  if (error != data.end()) {
    if (error->is_string()) {
      return error->get<std::string>();
    }
    const auto message = TextField(*error, "message");
    if (!message.empty()) {
      return message;
    }
  }
  const auto message = TextField(data, "message");
  if (!message.empty()) {
    return message;
  }
  const auto stop = TextField(data, "stop_reason");
  if (!stop.empty()) {
    return stop;
  }
  return error != data.end() ? TextField(*error, "code") : std::string{};
}

}  // namespace

bool EventWriter::OnEvent(const client::ServerEvent& event) {
  seen_event_ = true;
  auto data = json::parse(event.data, nullptr, false);
  const auto status = event.name == "complete" || event.name == "response.completed"
                          ? TextField(data, "completion_status")
                          : std::string{};
  const bool valid_text = event.name != "response.completed" ||
                          (data.contains("text") && data.at("text").is_string());
  completed_ = completed_ || (status == "completed" && valid_text);
  tool_required_ = tool_required_ || event.name == "response.tool_required" ||
                   (status == "completed" && TextField(data, "finish_reason") == "tool_calls");
  const bool failed = event.name == "error" || event.name == "office.error" ||
                      event.name == "session_failed" || event.name == "response.failed" ||
                      status == "failed";
  const bool incomplete = event.name == "incomplete" ||
                          (!status.empty() && status != "completed" && !failed);
  if ((failed || incomplete) &&
      (result_ == ExitCode::kDone || (failed && result_ == ExitCode::kNoAnswer))) {
    result_ = failed ? ExitCode::kRefused : ExitCode::kNoAnswer;
    reason_ = TerminalText::Line(FailureReason(data));
  }
  if (!write_) {
    return out_.good();
  }
  if (data.is_discarded()) {
    data = event.data;
  }
  json line{{"event", event.name}, {"data", std::move(data)}};
  if (!event.id.empty()) {
    line["id"] = event.id;
  }
  // A reader must get an event before the next one comes.
  out_ << line.dump(-1, ' ', false, json::error_handler_t::replace) << std::endl;
  return out_.good();
}

ExitCode EventWriter::Finish(std::ostream& error, End expected) const {
  if (!seen_event_) {
    error << "error: The controller did not return an event stream.\n";
    return ExitCode::kNoAnswer;
  }
  if (result_ == ExitCode::kDone) {
    if (expected == End::kChatAnswer && tool_required_) {
      error << "error: The model requires a client tool before it can finish the answer.\n";
      return ExitCode::kNoAnswer;
    }
    if (expected != End::kTransport && !completed_ && !tool_required_) {
      error << "error: The chat stream ended before a completion event.\n";
      return ExitCode::kNoAnswer;
    }
    return result_;
  }
  error << (result_ == ExitCode::kRefused
                ? "error: The controller reported a stream failure"
                : "error: The controller did not complete the stream");
  error << (reason_.empty() ? "." : ": " + reason_) << '\n';
  return result_;
}

}  // namespace naim::cli
