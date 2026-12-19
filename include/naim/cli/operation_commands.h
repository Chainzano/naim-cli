#pragma once

#include <iosfwd>
#include <list>
#include <optional>

#include "naim/cli/operation_call.h"
#include "naim/cli/operation_command.h"

namespace naim::cli {

// One command for each operation of the registry: "planes start" runs the
// operation planes.start. A module also has its name in the singular: "plane".
class OperationCommands final {
 public:
  explicit OperationCommands(CLI::App& app);

  // nullopt: the command line has another command.
  std::optional<OperationCall> Call(std::istream& input) const;

 private:
  // The command for one word of the name of an operation.
  static CLI::App& Word(CLI::App& parent, const std::string& word, const std::string& path);

  // A command must not move.
  std::list<OperationCommand> commands_;
};

}  // namespace naim::cli
