#pragma once

#include "naim/cli/local_command.h"
#include "naim/install/app/hostd_registration_options.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "node connect": the control node on this computer accepts a node.
class NodeConnectCommand final : public LocalCommand {
 public:
  explicit NodeConnectCommand(CLI::App& module);
  NodeConnectCommand(const NodeConnectCommand&) = delete;
  NodeConnectCommand& operator=(const NodeConnectCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
  launcher::HostdRegistrationOptions node_;
};

}  // namespace naim::cli
