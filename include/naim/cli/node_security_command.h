#pragma once

#include <string>

#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "node security": only the files and the AppArmor profiles for the isolation of
// containers. "node install" does the same work for a node that runs as a service.
class NodeSecurityCommand final : public LocalCommand {
 public:
  explicit NodeSecurityCommand(CLI::App& module);
  NodeSecurityCommand(const NodeSecurityCommand&) = delete;
  NodeSecurityCommand& operator=(const NodeSecurityCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
  std::string host_root_ = "/";
};

}  // namespace naim::cli
