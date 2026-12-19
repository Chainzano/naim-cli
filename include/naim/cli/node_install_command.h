#pragma once

#include <optional>
#include <string>
#include <vector>

#include "naim/cli/local_command.h"
#include "naim/install/config/node_install_options.h"

namespace CLI {
class App;
class Option;
}

namespace naim::cli {

// "node install": writes the configuration and the services of the roles of
// this node, and starts them.
class NodeInstallCommand final : public LocalCommand {
 public:
  explicit NodeInstallCommand(CLI::App& module);
  NodeInstallCommand(const NodeInstallCommand&) = delete;
  NodeInstallCommand& operator=(const NodeInstallCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  // The roles that an option is for.
  enum class Use { kControl, kAgent, kRemoteAgent, kConnector };
  struct RoleOption {
    const CLI::Option* option;
    Use use;
  };

  template <typename Value>
  CLI::Option* AddOption(Use use, const std::string& name, Value& value, const std::string& text);
  bool Has(const std::string& role) const;
  bool HasAgent() const { return Has("compute") || Has("storage"); }
  bool Uses(Use use) const;
  launcher::NodeInstallOptions InstallOptions(const GlobalOptions& options) const;
  launcher::InstallLayout Layout() const;

  CLI::App* command_;
  std::vector<RoleOption> role_options_;
  std::vector<std::string> roles_;
  std::optional<std::string> node_name_;
  launcher::ControlRoleOptions control_;
  launcher::AgentRoleOptions agent_;
  launcher::ControlNodeConnection connection_;
  std::string onboarding_key_file_;
  launcher::ConnectorRoleOptions connector_;
  std::optional<std::string> config_;
  std::optional<std::string> state_root_;
  std::optional<std::string> log_root_;
  std::optional<std::string> systemd_dir_;
  bool skip_systemctl_ = false;
};

}  // namespace naim::cli
