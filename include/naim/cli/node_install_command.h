#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "naim/cli/local_command.h"

namespace CLI {
class App;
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
  void Run(const GlobalOptions& options) const override;

 private:
  // The roles that an option is for.
  enum class Use { kAll, kControl, kAgent, kRemoteAgent, kConnector };
  // An option of the installation service of the library.
  struct Setting {
    std::string name;
    Use use;
    std::optional<std::string> value;
  };

  bool Has(const std::string& role) const;
  bool HasAgent() const { return Has("compute") || Has("storage"); }
  bool Uses(Use use) const;
  // One configuration file has all roles of the computer, and the installation
  // writes it again. Throws if a role of the file would go away.
  void CheckInstalledRoles(const std::filesystem::path& config) const;

  CLI::App* command_;
  std::vector<std::string> roles_;
  std::vector<Setting> settings_;
  bool skip_systemctl_ = false;
};

}  // namespace naim::cli
