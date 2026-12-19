#pragma once

#include <iosfwd>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

#include "naim/operations/operation.h"

namespace CLI {
class App;
}

namespace naim::cli {

// The command of one operation, made from the registry: an argument for each
// part of the path, and an option for each field of the query and the body.
class OperationCommand final {
 public:
  // Adds the arguments and the options to `command`, which must live longer.
  OperationCommand(const operations::Operation& operation, CLI::App& command);
  OperationCommand(const OperationCommand&) = delete;
  OperationCommand& operator=(const OperationCommand&) = delete;

  const operations::Operation& operation() const { return operation_; }
  // true: the command line has this command, and not one below it.
  bool Selected() const;
  // true: the command line has a value for this command.
  bool HasValue() const;
  // The arguments in the form of OperationArguments. Throws ClientRequestError
  // for a value of a wrong type.
  nlohmann::json Arguments(std::istream& input) const;

  // The name of the option for a field: "--node-name" for "node_name".
  static std::string OptionName(const std::string& field);

 private:
  void AddField(const operations::OperationField& field, std::vector<std::string>& value);
  static nlohmann::json Value(const operations::OperationField& field,
                              const std::vector<std::string>& texts, std::istream& input);

  const operations::Operation& operation_;
  CLI::App& command_;
  std::map<std::string, std::vector<std::string>> path_;
  std::map<std::string, std::vector<std::string>> query_;
  std::map<std::string, std::vector<std::string>> body_;
  std::vector<operations::OperationField> fields_;
  std::string method_;
  std::optional<std::string> json_;
};

}  // namespace naim::cli
