#include "naim/cli/operation_arguments.h"

#include <algorithm>
#include <fstream>
#include <istream>
#include <iterator>

#include "naim/client/client_request_error.h"
#include "naim/operations/operation_input_schema.h"

namespace naim::cli {

using client::ClientRequestError;
using nlohmann::json;

json OperationArguments::Parse(const std::string& option, const std::string& text,
                               std::istream& input) {
  auto value = ParseValue(option, text, input);
  if (!value.is_object()) {
    throw ClientRequestError("The value of " + option + " is not a JSON object.");
  }
  return value;
}

json OperationArguments::ParseValue(const std::string& option, const std::string& text,
                                    std::istream& input) {
  const auto read = [](std::istream& stream) {
    return std::string(std::istreambuf_iterator<char>(stream), {});
  };
  std::string content = text;
  if (text == "-") {
    content = read(input);
  } else if (text.starts_with('@')) {
    std::ifstream file(text.substr(1), std::ios::binary);
    if (!file) {
      throw ClientRequestError("Cannot read the file of " + option + ".");
    }
    content = read(file);
  }
  // The text can have a secret, so the error does not show it.
  auto value = json::parse(content, nullptr, false);
  if (value.is_discarded()) {
    throw ClientRequestError("The value of " + option + " is not JSON.");
  }
  return value;
}

client::ClientRequest OperationArguments::Request(const operations::Operation& operation,
                                                  const json& arguments) {
  client::ClientRequest request{.operation = operation.name};
  const auto path = operations::OperationInputSchema::PathArguments(operation.path);
  for (const auto& [name, value] : arguments.items()) {
    if (name == "body" && operation.body) {
      request.body = value;
    } else if (name == "method" && operation.method == "*") {
      request.method = Text(name, value);
    } else if (name == "query") {
      if (!value.is_object()) {
        throw ClientRequestError("The argument 'query' is not an object.");
      }
      for (const auto& [field, text] : value.items()) {
        request.query.emplace_back(field, Text(field, text));
      }
    } else if (std::ranges::contains(path, name) || std::ranges::contains(path, name + "*")) {
      request.arguments[name] = Text(name, value);
    } else {
      throw ClientRequestError(operation.name + " has no argument '" + name +
                               "'. See: naim-cli op describe " + operation.name);
    }
  }
  return request;
}

std::string OperationArguments::Text(const std::string& name, const json& value) {
  if (value.is_string()) {
    return value.get<std::string>();
  }
  // The text of a larger number or of a fraction can be different.
  if (value.is_number_integer() || value.is_boolean()) {
    return value.dump();
  }
  throw ClientRequestError("The argument '" + name + "' is not a text, an integer or a boolean.");
}

}  // namespace naim::cli
