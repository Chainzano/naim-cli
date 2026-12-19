#pragma once

#include <string>
#include <vector>

#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "node service": the installed services of this node.
class NodeServiceCommand final : public LocalCommand {
 public:
  explicit NodeServiceCommand(CLI::App& module);
  NodeServiceCommand(const NodeServiceCommand&) = delete;
  NodeServiceCommand& operator=(const NodeServiceCommand&) = delete;

  bool Selected() const override;
  void Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
  std::string action_;
  std::vector<std::string> roles_;
  std::string systemd_dir_;
};

}  // namespace naim::cli
