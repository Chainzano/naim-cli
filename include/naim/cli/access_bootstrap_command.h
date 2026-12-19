#pragma once

#include <string>

#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "access bootstrap": the first administrator of the control node on this
// computer, with an SSH key for "login".
class AccessBootstrapCommand final : public LocalCommand {
 public:
  explicit AccessBootstrapCommand(CLI::App& module);
  AccessBootstrapCommand(const AccessBootstrapCommand&) = delete;
  AccessBootstrapCommand& operator=(const AccessBootstrapCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
  std::string username_;
  std::string ssh_key_;
  std::string db_path_;
};

}  // namespace naim::cli
