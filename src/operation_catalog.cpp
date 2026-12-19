#include "naim/cli/operation_catalog.h"

#include <algorithm>
#include <iomanip>
#include <ostream>

#include "naim/client/client_request_error.h"
#include "naim/operations/operation_input_schema.h"
#include "naim/operations/operation_registry.h"

namespace naim::cli {

using operations::Operation;
using operations::OperationField;

void OperationCatalog::List(const std::string& module, const bool json, std::ostream& out) {
  std::vector<const Operation*> found;
  std::size_t width = 0;
  for (const auto& operation : operations::OperationRegistry::All()) {
    if (module.empty() || operation.module == module) {
      found.push_back(&operation);
      width = std::max(width, operation.name.size());
    }
  }
  if (found.empty()) {
    throw client::ClientRequestError("No operation has the module '" + module + "'.");
  }
  if (json) {
    auto list = nlohmann::json::array();
    for (const auto* operation : found) {
      list.push_back(Json(*operation));
    }
    out << list.dump(2) << "\n";
    return;
  }
  for (const auto* operation : found) {
    out << std::left << std::setw(static_cast<int>(width)) << operation->name << "  "
        << operation->description << "\n";
  }
}

void OperationCatalog::Describe(const Operation& operation, const bool json, std::ostream& out) {
  if (json) {
    out << Json(operation).dump(2) << "\n";
    return;
  }
  out << operation.name << ": " << operation.description << "\n"
      << operation.method << " " << operation.path << "\n";
  std::vector<OperationField> arguments;
  for (auto name : operations::OperationInputSchema::PathArguments(operation.path)) {
    const bool rest = name.ends_with('*');
    if (rest) {
      name.pop_back();
    }
    arguments.push_back(OperationField::Required(
        name, "string", rest ? "The rest of the path." : name == "id" ? operation.id_help : ""));
  }
  if (operation.method == "*") {
    arguments.push_back(
        OperationField::Required("method", "string", "GET, POST, PUT, PATCH or DELETE."));
  }
  WriteFields("Arguments", arguments, out);
  WriteFields("Arguments in \"query\"", operation.query, out);
  auto body = operation.fields;
  if (operation.revision) {
    body.insert(body.begin(), OperationField::Required("revision", "integer",
                                                       "The revision that the change is for."));
  }
  if (operation.body && body.empty()) {
    out << "\nArgument \"body\": JSON" << (operation.body_required ? "" : " (optional)") << "\n";
  }
  WriteFields(operation.body_required ? "Arguments in \"body\""
                                      : "Arguments in \"body\" (optional)",
              body, out);
  if (operation.stream) {
    out << "\nThe answer is a stream of events.\n";
  }
}

nlohmann::json OperationCatalog::Json(const Operation& operation) {
  return {{"name", operation.name},
          {"module", operation.module},
          {"method", operation.method},
          {"path", operation.path},
          {"description", operation.description},
          {"apply", operation.apply},
          {"stream", operation.stream},
          {"mcp", operation.mcp_exclusion.empty()},
          {"input", operations::OperationInputSchema::Of(operation)}};
}

void OperationCatalog::WriteFields(const std::string& title,
                                   const std::vector<OperationField>& fields, std::ostream& out) {
  if (fields.empty()) {
    return;
  }
  std::size_t width = 0;
  for (const auto& field : fields) {
    width = std::max(width, field.name.size());
  }
  out << "\n" << title << ":\n";
  for (const auto& field : fields) {
    out << "  " << std::left << std::setw(static_cast<int>(width)) << field.name << "  "
        << field.type << (field.required ? ", necessary" : "");
    if (!field.help.empty()) {
      out << ". " << field.help;
    }
    for (std::size_t at = 0; at < field.values.size(); ++at) {
      out << (at == 0 ? " Values: " : ", ") << field.values[at];
    }
    out << "\n";
  }
}

}  // namespace naim::cli
