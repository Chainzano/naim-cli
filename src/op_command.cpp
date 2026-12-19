#include "naim/cli/op_command.h"

#include <CLI/CLI.hpp>

#include "naim/cli/operation_arguments.h"
#include "naim/cli/operation_catalog.h"
#include "naim/client/client_request_error.h"
#include "naim/operations/operation_registry.h"

namespace naim::cli {

OpCommand::OpCommand(CLI::App& app) {
  auto* op = app.add_subcommand("op", "Show the operations, or run one with JSON arguments");
  op->require_subcommand(1);
  list_ = op->add_subcommand("list", "List the operations");
  list_->add_option("--module", module_, "Only the operations of this module");
  describe_ = op->add_subcommand("describe", "Show the arguments of an operation");
  describe_->add_option("operation", name_, "For example planes.start")->required();
  run_ = op->add_subcommand("run", "Run an operation on a controller");
  run_->add_option("operation", name_, "For example planes.start")->required();
  run_->add_option("--args", arguments_,
                   "A JSON object with the arguments, @file, or - for the standard input. A "
                   "secret must not be in the command line")
      ->capture_default_str();
  for (auto* command : {op, list_, describe_, run_}) {
    // The name of an operation is never a command.
    command->subcommand_fallthrough(false);
  }
}

bool OpCommand::Show(const bool json, std::ostream& out) const {
  if (list_->parsed()) {
    OperationCatalog::List(module_, json, out);
  } else if (describe_->parsed()) {
    OperationCatalog::Describe(Find(name_), json, out);
  } else {
    return false;
  }
  return true;
}

std::optional<OperationCall> OpCommand::Call(std::istream& input) const {
  if (!run_->parsed()) {
    return std::nullopt;
  }
  const auto& operation = Find(name_);
  return OperationCall{operation, OperationArguments::Parse("--args", arguments_, input)};
}

const operations::Operation& OpCommand::Find(const std::string& name) {
  const auto* operation = operations::OperationRegistry::Find(name);
  if (operation == nullptr) {
    throw client::ClientRequestError("Unknown operation '" + name + "'. See: naim-cli op list");
  }
  return *operation;
}

}  // namespace naim::cli
