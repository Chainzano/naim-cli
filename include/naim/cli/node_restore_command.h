#pragma once

#include <string>

#include "naim/cli/local_command.h"
#include "naim/cli/node_settings.h"

namespace naim::cli {

// "node restore": the mounts and the network guards that a restart of the
// computer removed. The boot unit of a node runs it before Docker.
class NodeRestoreCommand final : public LocalCommand {
 public:
  explicit NodeRestoreCommand(CLI::App& module);
  NodeRestoreCommand(const NodeRestoreCommand&) = delete;
  NodeRestoreCommand& operator=(const NodeRestoreCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
  NodeSettings node_;
  std::string phase_;
};

}  // namespace naim::cli
