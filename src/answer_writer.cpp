#include "naim/cli/answer_writer.h"

#include <unistd.h>

#include <iostream>
#include <nlohmann/json.hpp>
#include <ostream>

#include "naim/cli/table_writer.h"
#include "naim/cli/terminal_text.h"

namespace naim::cli {

using nlohmann::json;

ExitCode AnswerWriter::Write(const client::ClientResponse& response) const {
  if (!response.Succeeded()) {
    const auto reason = TerminalText::Line(Reason(response));
    error_ << "error: HTTP status " << response.status << (reason.empty() ? "" : ": ") << reason
           << "\n";
    if (response.status == 401) {
      error_ << "Sign in with naim-cli login, or use --key-file.\n";
    }
    return ExitCode::kRefused;
  }
  const auto answer = json::parse(response.body, nullptr, false);
  if (answer.is_discarded()) {
    // A redirected response can be a file. Preserve its bytes.
    if (&out_ == &std::cout && isatty(STDOUT_FILENO)) {
      out_ << TerminalText::Text(response.body);
    } else {
      out_ << response.body;
    }
  } else {
    Write(answer);
  }
  return ExitCode::kDone;
}

void AnswerWriter::Write(const json& answer) const {
  if (json_) {
    out_ << answer.dump(2) << "\n";
  } else {
    TableWriter::Write(answer, out_);
  }
}

std::string AnswerWriter::Reason(const client::ClientResponse& response) {
  const auto answer = json::parse(response.body, nullptr, false);
  for (const auto* path : {"/error/message", "/message", "/error"}) {
    const json::json_pointer pointer(path);
    if (answer.is_object() && answer.contains(pointer) && answer.at(pointer).is_string()) {
      return answer.at(pointer).get<std::string>();
    }
  }
  return answer.is_discarded() ? response.body.substr(0, 500) : answer.dump();
}

}  // namespace naim::cli
