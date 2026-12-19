#pragma once

#include <optional>
#include <string>

#include "naim/cli/global_options.h"
#include "naim/host/config/node_config_loader.h"
#include "naim/install/config/generated_config_loader.h"

namespace CLI {
class App;
}

namespace naim::cli {

// The options of the node on this computer. An option has priority over the
// configuration file of the node.
class NodeSettings final {
 public:
  // The options must live longer than `command`.
  void AddTo(CLI::App& command);
  // Also adds the options for the connection to the control node.
  void AddConnectionTo(CLI::App& command);

  // Throws when there is no name of the node.
  hostd::NaimNodeConfig Resolve(const GlobalOptions& options) const;

  bool HasConfig() const { return config_.has_value(); }
  // The file that "node install" writes, with all roles. Throws without
  // --config.
  launcher::GeneratedConfig InstalledConfig() const;

 private:
  std::optional<std::string> config_;
  std::optional<std::string> node_;
  std::optional<std::string> storage_root_;
  std::optional<std::string> runtime_root_;
  std::optional<std::string> state_root_;
  std::optional<std::string> host_private_key_;
  std::optional<std::string> controller_fingerprint_;
  std::optional<std::string> onboarding_key_file_;
};

}  // namespace naim::cli
