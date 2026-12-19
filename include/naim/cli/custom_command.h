#pragma once

#include <iosfwd>
#include <optional>
#include <string>

#include "naim/cli/answer_writer.h"
#include "naim/cli/exit_code.h"
#include "naim/client/client.h"

namespace naim::cli {

// What a custom command uses.
struct CommandContext {
  const client::Client& client;
  const AnswerWriter& answer;
  // The user wants JSON.
  bool json;
  // The person for whom a service account calls.
  const std::optional<std::string>& subject;
  std::istream& in;
  std::ostream& out;
  std::ostream& error;
};

// A command that runs more than one operation.
class CustomCommand {
 public:
  virtual ~CustomCommand() = default;

  virtual bool Selected() const = 0;
  virtual ExitCode Run(const CommandContext& context) const = 0;
};

}  // namespace naim::cli
