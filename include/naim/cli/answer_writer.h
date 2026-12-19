#pragma once

#include <iosfwd>
#include <nlohmann/json_fwd.hpp>
#include <string>

#include "naim/cli/exit_code.h"
#include "naim/client/client_response.h"

namespace naim::cli {

// Writes the answer of an operation to `out`, or a refusal to `error`.
class AnswerWriter final {
 public:
  // json: the complete answer. Without it, see TableWriter.
  AnswerWriter(bool json, std::ostream& out, std::ostream& error)
      : json_(json), out_(out), error_(error) {}

  ExitCode Write(const client::ClientResponse& response) const;
  void Write(const nlohmann::json& answer) const;

 private:
  static std::string Reason(const client::ClientResponse& response);

  bool json_;
  std::ostream& out_;
  std::ostream& error_;
};

}  // namespace naim::cli
