#pragma once

#include <iosfwd>
#include <optional>
#include <string>

#include "naim/cli/operation_call.h"

namespace CLI {
class App;
}

namespace naim::cli {

// The command "op": it shows the operations and runs one by its name, with the
// arguments as JSON.
class OpCommand final {
 public:
  explicit OpCommand(CLI::App& app);
  OpCommand(const OpCommand&) = delete;
  OpCommand& operator=(const OpCommand&) = delete;

  // "op list" and "op describe". false: the command line has another command.
  bool Show(bool json, std::ostream& out) const;
  // "op run". nullopt: the command line has another command.
  std::optional<OperationCall> Call(std::istream& input) const;

 private:
  // Throws ClientRequestError for an unknown name.
  static const operations::Operation& Find(const std::string& name);

  CLI::App* list_ = nullptr;
  CLI::App* describe_ = nullptr;
  CLI::App* run_ = nullptr;
  std::string module_;
  std::string name_;
  std::string arguments_ = "{}";
};

}  // namespace naim::cli
