#include "naim/cli/mcp_serve_command.h"

#include <CLI/CLI.hpp>
#include <stop_token>
#include <utility>

#include "naim/cli/controller_connection.h"
#include "naim/cli/controller_tool_runner.h"
#include "naim/cli/mcp_stdio_server.h"
#include "naim/client/client_request_error.h"

namespace naim::cli {

McpServeCommand::McpServeCommand(CLI::App& app) {
  auto* mcp = app.add_subcommand("mcp", "Model Context Protocol");
  mcp->require_subcommand(1);
  command_ = mcp->add_subcommand(
      "serve",
      "Run an MCP server for an AI program on this computer. It needs an access key of NAIM: the "
      "variable NAIM_CONTROLLER_BEARER_TOKEN or --key-file");
  command_->subcommand_fallthrough(false);
  command_->add_flag("--stdio", "Use the standard input and output. Each line is one message")
      ->required();
}

std::optional<ExitCode> McpServeCommand::Run(const GlobalOptions& options, std::istream& in,
                                             std::ostream& out) const {
  if (!command_->parsed()) {
    return std::nullopt;
  }
  const auto address = ControllerConnection::Address(options);
  const auto credentials = ControllerConnection::Credentials(options.key_file, address);
  if (!credentials.Header() || credentials.Header()->first != "Authorization") {
    throw client::ClientRequestError(
        "MCP needs an access key. Use the variable NAIM_CONTROLLER_BEARER_TOKEN without another "
        "credential variable, or --key-file.");
  }
  const std::stop_source stop;
  auto connection = ControllerConnection::Options(options);
  connection.stop = stop.get_token();
  ControllerToolRunner tools(address, credentials, std::move(connection));
  McpStdioServer(in, out, tools, stop).Run();
  return ExitCode::kDone;
}

}  // namespace naim::cli
