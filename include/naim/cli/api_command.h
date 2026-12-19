#pragma once

#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

#include "naim/cli/operation_call.h"

namespace CLI {
class App;
}

namespace naim::cli {

// The command "api": it runs the operation of a route of the HTTP API.
class ApiCommand final {
 public:
  explicit ApiCommand(CLI::App& app);
  ApiCommand(const ApiCommand&) = delete;
  ApiCommand& operator=(const ApiCommand&) = delete;

  // nullopt: the command line has another command. Throws ClientRequestError
  // for a route that has no operation.
  std::optional<OperationCall> Call(std::istream& input) const;

 private:
  CLI::App* command_ = nullptr;
  std::string method_;
  std::string path_;
  std::vector<std::string> query_;
  std::optional<std::string> json_;
};

}  // namespace naim::cli
