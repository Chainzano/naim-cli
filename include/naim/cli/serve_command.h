#pragma once

#include "naim/api/server/control_node_options.h"
#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "serve": the server of a control node.
class ServeCommand final : public LocalCommand {
 public:
  explicit ServeCommand(CLI::App& app);
  ServeCommand(const ServeCommand&) = delete;
  ServeCommand& operator=(const ServeCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
  controller::ControlNodeOptions node_;
};

}  // namespace naim::cli
