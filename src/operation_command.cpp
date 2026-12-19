#include "naim/cli/operation_command.h"

#include <CLI/CLI.hpp>
#include <algorithm>

#include "naim/cli/operation_arguments.h"
#include "naim/cli/permitted_values.h"
#include "naim/client/client_request_error.h"
#include "naim/operations/operation_input_schema.h"

namespace naim::cli {

using client::ClientRequestError;
using nlohmann::json;
using operations::OperationField;

OperationCommand::OperationCommand(const operations::Operation& operation, CLI::App& command)
    : operation_(operation), command_(command) {
  // The client checks that nothing is missing: the parser would also ask for
  // the arguments of "models jobs" in the command "models jobs delete".
  for (auto name : operations::OperationInputSchema::PathArguments(operation.path)) {
    const bool rest = name.ends_with('*');
    if (rest) {
      name.pop_back();
    }
    command
        .add_option(name, path_[name],
                    rest ? "The rest of the path" : name == "id" ? operation.id_help : "")
        ->expected(1)
        ->allow_extra_args(false);
  }
  if (operation.method == "*") {
    command.add_option("--method", method_, "GET, POST, PUT, PATCH or DELETE. Necessary");
  }
  for (const auto& field : operation.query) {
    AddField(field, query_[field.name]);
  }
  if (!operation.body) {
    return;
  }
  if (operation.revision) {
    fields_.push_back(OperationField::Required("revision", "integer",
                                               "The revision that the change is for."));
  }
  // The body can repeat an argument of the path.
  std::ranges::copy_if(operation.fields, std::back_inserter(fields_),
                       [&](const auto& field) { return !path_.contains(field.name); });
  for (const auto& field : fields_) {
    AddField(field, body_[field.name]);
  }
  command.add_option("--json", json_,
                     "The complete body: JSON, @file, or - for the standard input. The other "
                     "options change its fields");
}

bool OperationCommand::Selected() const {
  return command_.parsed() && command_.get_subcommands().empty();
}

bool OperationCommand::HasValue() const {
  const auto has_value = [](const auto& field) { return !field.second.empty(); };
  return !method_.empty() || json_ || std::ranges::any_of(path_, has_value) ||
         std::ranges::any_of(query_, has_value) || std::ranges::any_of(body_, has_value);
}

json OperationCommand::Arguments(std::istream& input) const {
  json arguments = json::object();
  for (const auto& [name, values] : path_) {
    if (!values.empty()) {
      arguments[name] = values.front();
    }
  }
  if (!method_.empty()) {
    arguments["method"] = method_;
  }
  for (const auto& [name, values] : query_) {
    if (!values.empty()) {
      arguments["query"][name] = values.back();
    }
  }
  if (json_) {
    arguments["body"] = OperationArguments::ParseValue("--json", *json_, input);
  }
  const auto set = [&](const std::string& name, json value) {
    auto& body = arguments["body"];
    if (!body.is_null() && !body.is_object()) {
      throw ClientRequestError("The value of --json is not an object, so it has no field '" + name +
                               "'.");
    }
    body[name] = std::move(value);
  };
  for (const auto& field : fields_) {
    if (const auto& texts = body_.at(field.name); !texts.empty()) {
      set(field.name, Value(field, texts, input));
    }
  }
  for (const auto& field : operation_.fields) {
    if (field.required && arguments.contains(field.name) && path_.contains(field.name) &&
        !(arguments.contains("body") && arguments["body"].contains(field.name))) {
      set(field.name, arguments[field.name]);
    }
  }
  return arguments;
}

std::string OperationCommand::OptionName(const std::string& field) {
  std::string name = "--" + field;
  std::ranges::replace(name, '_', '-');
  return name;
}

void OperationCommand::AddField(const OperationField& field, std::vector<std::string>& value) {
  std::string help = field.help;
  if (!field.values.empty()) {
    help += help.empty() ? "One of:" : " One of:";
    for (const auto& permitted : field.values) {
      help += " " + permitted;
    }
    help += ".";
  }
  if (field.type == "object" || field.items == "object") {
    help += (help.empty() ? "" : " ") + std::string("JSON, or @file.");
  }
  if (field.required) {
    help += (help.empty() ? "" : " ") + std::string("Necessary.");
  }
  const std::string type = field.items == "string" ? "TEXT (more than one time)" : field.type;
  auto* option = command_.add_option(OptionName(field.name), value, help)
                     ->expected(1)
                     ->allow_extra_args(false)
                     ->type_name(type);
  if (field.items == "string") {
    option->expected(1, CLI::detail::expected_max_vector_size);
  }
  if (!field.values.empty()) {
    option->check(PermittedValues(field.values));
  }
}

json OperationCommand::Value(const OperationField& field, const std::vector<std::string>& texts,
                             std::istream& input) {
  if (field.items == "string") {
    return texts;
  }
  const auto& text = texts.back();
  if (field.type == "string") {
    return text;
  }
  const auto option = OptionName(field.name);
  const auto value = OperationArguments::ParseValue(option, text, input);
  const bool right = (field.type == "integer" && value.is_number_integer()) ||
                     (field.type == "number" && value.is_number()) ||
                     (field.type == "boolean" && value.is_boolean()) ||
                     (field.type == "object" && value.is_object()) ||
                     (field.type == "array" && value.is_array());
  if (!right) {
    throw ClientRequestError("The value of " + option + " has another type than " + field.type +
                             ".");
  }
  return value;
}

}  // namespace naim::cli
