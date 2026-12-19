#pragma once

#include <iosfwd>
#include <nlohmann/json.hpp>
#include <string>

#include "naim/client/client_request.h"
#include "naim/operations/operation.h"

namespace naim::cli {

// The arguments of an operation as one JSON object, in the same form as the
// input of an MCP tool: the arguments of the path, "query" and "body". An
// operation that forwards requests also has "method". It throws
// ClientRequestError.
class OperationArguments final {
 public:
  // `text` is JSON, "@" and the name of a file with JSON, or "-" for `input`.
  static nlohmann::json Parse(const std::string& text, std::istream& input);
  static client::ClientRequest Request(const operations::Operation& operation,
                                       const nlohmann::json& arguments);

 private:
  // A number and a boolean also have one text.
  static std::string Text(const std::string& name, const nlohmann::json& value);
};

}  // namespace naim::cli
