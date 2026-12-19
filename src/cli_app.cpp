#include "naim/cli/cli_app.h"

#include <CLI/CLI.hpp>
#include <exception>
#include <ostream>

#include "naim/cli/answer_writer.h"
#include "naim/cli/controller_connection.h"
#include "naim/cli/event_writer.h"
#include "naim/cli/operation_arguments.h"
#include "naim/cli/operation_catalog.h"
#include "naim/client/client_request_error.h"
#include "naim/client/client_transport_error.h"
#include "naim/operations/operation_registry.h"

namespace naim::cli {

CliApp::CliApp(std::istream& in, std::ostream& out, std::ostream& error)
    : in_(in), out_(out), error_(error) {}

int CliApp::Run(const int argc, const char* const* argv) {
  CLI::App app("The command line client of NAIM.", "naim-cli");
  app.set_version_flag("--version", NAIM_CLI_VERSION);
  app.require_subcommand(1);

  auto* op = app.add_subcommand("op", "All operations of the platform");
  op->require_subcommand(1);

  std::string module;
  std::string name;
  std::string output = "table";
  const auto add_output = [&](CLI::App& command) {
    command.add_option("--output", output, "table or json")
        ->check(CLI::IsMember({"table", "json"}))
        ->capture_default_str();
  };
  auto* list = op->add_subcommand("list", "List the operations");
  list->add_option("--module", module, "Only the operations of this module");
  add_output(*list);

  auto* describe = op->add_subcommand("describe", "Show the arguments of an operation");
  describe->add_option("operation", name, "For example planes.start")->required();
  add_output(*describe);

  std::string arguments = "{}";
  std::optional<std::string> subject;
  ConnectionOptions connection;
  auto* run = op->add_subcommand("run", "Run an operation on a controller");
  run->add_option("operation", name, "For example planes.start")->required();
  run->add_option("--args", arguments,
                  "A JSON object with the arguments, @file, or - for the standard input. A secret "
                  "must not be in the command line")
      ->capture_default_str();
  run->add_option("--subject", subject, "The person for whom a service account calls");
  run->add_option("--controller", connection.controller,
                  "The address. Default: NAIM_CONTROLLER or ~/.config/naim/controller");
  run->add_option("--key-file", connection.key_file,
                  "A file with an access key. Default: NAIM_CONTROLLER_BEARER_TOKEN, "
                  "NAIM_CONTROLLER_SESSION_TOKEN, NAIM_CONTROLLER_TOKEN or NAIM_CONTROLLER_COOKIE");
  run->add_option("--ca-file", connection.ca_file, "A PEM file with certificate authorities");
  run->add_option("--timeout", connection.timeout, "Seconds for the complete answer. 0: no limit")
      ->check(CLI::Range(0, 86400))
      ->capture_default_str();

  try {
    app.parse(argc, argv);
  } catch (const CLI::ParseError& error) {
    // The help and the version also come as an exception.
    const bool done = app.exit(error, out_, error_) == 0;
    return static_cast<int>(done ? ExitCode::kDone : ExitCode::kWrongCommand);
  }

  auto code = ExitCode::kDone;
  try {
    if (list->parsed()) {
      OperationCatalog::List(module, output == "json", out_);
    } else if (describe->parsed()) {
      OperationCatalog::Describe(Find(name), output == "json", out_);
    } else {
      code = RunOperation(Find(name), arguments, subject, connection);
    }
  } catch (const client::ClientTransportError& error) {
    error_ << "error: " << error.what() << "\n";
    code = ExitCode::kNoAnswer;
  } catch (const std::exception& error) {
    error_ << "error: " << error.what() << "\n";
    code = ExitCode::kWrongCommand;
  }
  return static_cast<int>(code);
}

ExitCode CliApp::RunOperation(const operations::Operation& operation, const std::string& arguments,
                              const std::optional<std::string>& subject,
                              const ConnectionOptions& connection) {
  auto request =
      OperationArguments::Request(operation, OperationArguments::Parse(arguments, in_));
  request.subject_id = subject;
  const auto client = ControllerConnection::Open(connection);
  const AnswerWriter answer(out_, error_);
  if (!operation.stream) {
    return answer.Write(client.Call(request));
  }
  EventWriter events(out_);
  const auto response = client.Stream(request, events);
  return response.Succeeded() && response.body.empty() ? ExitCode::kDone : answer.Write(response);
}

const operations::Operation& CliApp::Find(const std::string& name) {
  const auto* operation = operations::OperationRegistry::Find(name);
  if (operation == nullptr) {
    throw client::ClientRequestError("Unknown operation '" + name + "'. See: naim-cli op list");
  }
  return *operation;
}

}  // namespace naim::cli
