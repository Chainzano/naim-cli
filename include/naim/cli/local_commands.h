#pragma once

#include <iosfwd>
#include <memory>
#include <optional>
#include <vector>

#include "naim/cli/exit_code.h"
#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// All commands for this computer as a node of the platform.
class LocalCommands final {
 public:
  // `app` must have the commands of OperationCommands.
  explicit LocalCommands(CLI::App& app);

  // nullopt: the command line has another command.
  std::optional<ExitCode> Run(const GlobalOptions& options,
                              std::ostream& out,
                              std::ostream& error) const;

 private:
  static LocalResult Work(const LocalCommand& command, const GlobalOptions& options);

  std::vector<std::unique_ptr<LocalCommand>> commands_;
};

}  // namespace naim::cli
