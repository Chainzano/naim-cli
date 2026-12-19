#include "naim/cli/api_command.h"

#include <CLI/CLI.hpp>
#include <utility>

#include "naim/cli/operation_arguments.h"
#include "naim/client/client_request_error.h"
#include "naim/operations/route_table.h"

namespace naim::cli {

using client::ClientRequestError;

ApiCommand::ApiCommand(CLI::App& app) {
  command_ = app.add_subcommand("api", "Run the operation of a route of the HTTP API");
  command_->subcommand_fallthrough(false);
  command_->add_option("method", method_, "GET, POST, PUT, PATCH or DELETE")->required();
  command_
      ->add_option("path", path_, "The path without a query and without percent encoding, for "
                                  "example /api/v1/planes")
      ->required();
  command_->add_option("--query", query_, "name=value. The option can come more than one time")
      ->allow_extra_args(false);
  command_->add_option("--json", json_, "The body: JSON, @file, or - for the standard input");
}

std::optional<OperationCall> ApiCommand::Call(std::istream& input) const {
  if (!command_->parsed()) {
    return std::nullopt;
  }
  if (path_.contains('?')) {
    throw ClientRequestError("The path has a query. Use --query name=value.");
  }
  auto match = operations::RouteTable::Instance().Match(method_, path_);
  if (!match || match->route->operations.empty()) {
    throw ClientRequestError("No operation has this method and path.");
  }
  const auto& operation = *match->route->operations.front();
  OperationCall call{operation, nlohmann::json::object()};
  for (auto& [name, value] : match->arguments) {
    // The rest of a path starts with "/".
    const bool rest = name == "path" && value.starts_with('/');
    call.arguments[name] = rest ? value.substr(1) : value;
  }
  if (operation.method == "*") {
    call.arguments["method"] = method_;
  }
  for (const auto& field : query_) {
    const auto equal = field.find('=');
    if (equal == std::string::npos) {
      throw ClientRequestError("The value of --query is not name=value.");
    }
    const auto name = field.substr(0, equal);
    if (call.arguments["query"].contains(name)) {
      throw ClientRequestError("--query has a name two times.");
    }
    call.arguments["query"][name] = field.substr(equal + 1);
  }
  if (json_) {
    call.arguments["body"] = OperationArguments::ParseValue("--json", *json_, input);
  }
  return call;
}

}  // namespace naim::cli
