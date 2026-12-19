#pragma once

#include <iosfwd>
#include <string>

#include "naim/cli/exit_code.h"
#include "naim/client/client_response.h"

namespace naim::cli {

// Writes the answer of an operation to `out`, or a refusal to `error`.
class AnswerWriter final {
 public:
  AnswerWriter(std::ostream& out, std::ostream& error) : out_(out), error_(error) {}

  ExitCode Write(const client::ClientResponse& response) const;

 private:
  static std::string Reason(const client::ClientResponse& response);

  std::ostream& out_;
  std::ostream& error_;
};

}  // namespace naim::cli
