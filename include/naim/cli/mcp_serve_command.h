#pragma once

#include <iosfwd>
#include <optional>

#include "naim/cli/exit_code.h"
#include "naim/cli/global_options.h"

namespace CLI {
class App;
}

namespace naim::cli {

// The command "mcp serve --stdio": an MCP server for a program that starts its
// servers as processes. The tools run in the controller with the access key of
// the user.
class McpServeCommand final {
 public:
  explicit McpServeCommand(CLI::App& app);
  McpServeCommand(const McpServeCommand&) = delete;
  McpServeCommand& operator=(const McpServeCommand&) = delete;

  // nullopt: the command line has another command. Only MCP messages go to
  // `out`.
  std::optional<ExitCode> Run(const GlobalOptions& options, std::istream& in,
                              std::ostream& out) const;

 private:
  CLI::App* command_ = nullptr;
};

}  // namespace naim::cli
