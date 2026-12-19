#pragma once

#include <optional>
#include <string>
#include <vector>

#include "naim/cli/local_command.h"
#include "naim/install/config/service_state.h"
#include "naim/install/install/launcher_install_service.h"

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
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  void AddStates(const launcher::LauncherInstallService& installation,
                 const std::vector<launcher::ServiceState>& states, LocalResult& result) const;

  CLI::App* command_;
  std::string action_;
  std::vector<std::string> roles_;
  std::optional<std::string> systemd_dir_;
};

}  // namespace naim::cli
