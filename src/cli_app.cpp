#include "naim/cli/cli_app.h"

#include <CLI/CLI.hpp>
#include <exception>
#include <ostream>

#include "naim/cli/answer_writer.h"
#include "naim/cli/api_command.h"
#include "naim/cli/command_line.h"
#include "naim/cli/custom_commands.h"
#include "naim/cli/controller_connection.h"
#include "naim/cli/event_writer.h"
#include "naim/cli/local_commands.h"
#include "naim/cli/mcp_serve_command.h"
#include "naim/cli/op_command.h"
#include "naim/cli/operation_arguments.h"
#include "naim/cli/operation_commands.h"
#include "naim/cli/session_command.h"
#include "naim/client/client_request_error.h"
#include "naim/client/client_transport_error.h"

namespace naim::cli {

using client::ClientRequestError;
using client::ClientTransportError;

CliApp::CliApp(std::istream& in, std::ostream& out, std::ostream& error)
    : in_(in), out_(out), error_(error) {}

int CliApp::Run(const int argc, const char* const* argv) {
  auto code = ExitCode::kDone;
  try {
    code = Execute(argc, argv);
  } catch (const ClientTransportError& error) {
    error_ << "error: " << error.what() << "\n";
    code = ExitCode::kNoAnswer;
  } catch (const std::exception& error) {
    error_ << "error: " << error.what() << "\n";
    code = ExitCode::kWrongCommand;
  }
  out_.flush();
  if (!out_ && code == ExitCode::kDone) {
    error_ << "error: Cannot write the answer.\n";
    code = ExitCode::kNoAnswer;
  }
  return static_cast<int>(code);
}

ExitCode CliApp::Execute(const int argc, const char* const* argv) {
  CLI::App app("The command line client and the node program of NAIM.", "naim-cli");
  // API paths start with '/', which CLI11 can interpret as an option on Windows.
  app.allow_windows_style_options(false);
  app.set_version_flag("--version", NAIM_CLI_VERSION);
  app.require_subcommand(1);
  GlobalOptions options;
  options.AddTo(app);
  const OpCommand op(app);
  const SessionCommand session(app);
  const ApiCommand api(app);
  const OperationCommands commands(app);
  const CustomCommands custom(app);
  const LocalCommands local(app);
  const McpServeCommand mcp(app);
  AllowProgramOptions(app);
  try {
    app.parse(CommandLine::Arguments(argc, argv));
  } catch (const CLI::ParseError& error) {
    return Stop(app, error);
  }
  if (op.Show(options.Json(), out_)) {
    return ExitCode::kDone;
  }
  if (const auto code = local.Run(options, out_, error_)) {
    return *code;
  }
  if (const auto code = session.Run(options, AnswerWriter(options.Json(), out_, error_), in_)) {
    return *code;
  }
  if (const auto code = mcp.Run(options, in_, out_)) {
    return *code;
  }
  if (const auto* command = custom.Selected()) {
    const auto client = ControllerConnection::Open(options);
    const AnswerWriter answer(options.Json(), out_, error_);
    try {
      return command->Run({client, answer, options.Json(), options.subject, in_, out_, error_});
    } catch (const nlohmann::json::exception&) {
      throw ClientTransportError("The controller gave an answer with a wrong form.");
    }
  }
  for (const auto& call : {op.Call(in_), api.Call(in_), commands.Call(in_)}) {
    if (call) {
      return Call(*call, options);
    }
  }
  throw ClientRequestError("The command line has no command.");
}

void CliApp::AllowProgramOptions(CLI::App& app) {
  for (auto* command : app.get_subcommands([](const CLI::App*) { return true; })) {
    command->fallthrough();
    AllowProgramOptions(*command);
  }
}

ExitCode CliApp::Call(const OperationCall& call, const GlobalOptions& options) const {
  auto request = OperationArguments::Request(call.operation, call.arguments);
  request.subject_id = options.subject;
  const auto client = ControllerConnection::Open(options);
  const AnswerWriter answer(options.Json(), out_, error_);
  try {
    if (!call.operation.stream) {
      return answer.Write(client.Call(request));
    }
    EventWriter events(out_);
    const auto response = client.Stream(request, events);
    const auto expected = call.operation.name == "chat.stream" ? EventWriter::End::kChatResult
                                                               : EventWriter::End::kTransport;
    return response.Succeeded() ? events.Finish(error_, expected) : answer.Write(response);
  } catch (const ClientRequestError&) {
    throw;
  } catch (const std::exception& error) {
    // The request can have reached the controller.
    throw ClientTransportError(error.what());
  }
}

ExitCode CliApp::Stop(const CLI::App& app, const CLI::ParseError& error) const {
  if (dynamic_cast<const CLI::ExtrasError*>(&error) != nullptr) {
    // The text of these errors has the arguments, and one can be a secret.
    error_ << "error: The command line has an unknown command, argument or option.\n"
              "Run with --help for more information.\n";
    return ExitCode::kWrongCommand;
  }
  if (dynamic_cast<const CLI::ConversionError*>(&error) != nullptr) {
    error_ << "error: The value of an option is not a number.\n";
    return ExitCode::kWrongCommand;
  }
  return app.exit(error, out_, error_) == 0 ? ExitCode::kDone : ExitCode::kWrongCommand;
}

}  // namespace naim::cli
