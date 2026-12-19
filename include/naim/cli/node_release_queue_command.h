#pragma once

#include <optional>
#include <string>

#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "nodes release queue": the work of "nodes release rollout" for a script on
// the computer of the control node. The route of the control node accepts only
// the session of an administrator.
class NodeReleaseQueueCommand final : public LocalCommand {
 public:
  explicit NodeReleaseQueueCommand(CLI::App& module);
  NodeReleaseQueueCommand(const NodeReleaseQueueCommand&) = delete;
  NodeReleaseQueueCommand& operator=(const NodeReleaseQueueCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  nlohmann::json Manifest() const;

  CLI::App* command_;
  std::string db_path_;
  std::string manifest_path_;
  std::optional<std::string> message_;
};

}  // namespace naim::cli
