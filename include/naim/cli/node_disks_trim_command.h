#pragma once

#include "naim/cli/local_command.h"
#include "naim/cli/node_settings.h"

namespace naim::cli {

// "node disks trim": gives the free space of the managed disks back.
class NodeDisksTrimCommand final : public LocalCommand {
 public:
  explicit NodeDisksTrimCommand(CLI::App& module);
  NodeDisksTrimCommand(const NodeDisksTrimCommand&) = delete;
  NodeDisksTrimCommand& operator=(const NodeDisksTrimCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
  NodeSettings node_;
};

}  // namespace naim::cli
