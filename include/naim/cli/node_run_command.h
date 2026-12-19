#pragma once

#include <optional>
#include <string>

#include "naim/cli/local_command.h"
#include "naim/cli/node_settings.h"

namespace naim::cli {

// "node run": one role of this node, until SIGTERM or Ctrl+C. Each role is its
// own process, so an error of one role does not stop the others.
class NodeRunCommand final : public LocalCommand {
 public:
  explicit NodeRunCommand(CLI::App& module);
  NodeRunCommand(const NodeRunCommand&) = delete;
  NodeRunCommand& operator=(const NodeRunCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  void RunAgent(const GlobalOptions& options) const;
  void RunControl() const;
  void RunConnector() const;

  CLI::App* command_;
  NodeSettings node_;
  std::string role_ = "compute";
  std::optional<std::string> compose_mode_;
  std::optional<int> report_interval_;
  std::optional<int> trim_interval_;
};

}  // namespace naim::cli
