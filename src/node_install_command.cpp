#include "naim/cli/node_install_command.h"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <filesystem>
#include <stdexcept>

#include "naim/cli/permitted_values.h"
#include "naim/install/config/generated_config_loader.h"
#include "naim/install/install/launcher_install_service.h"

namespace naim::cli {

NodeInstallCommand::NodeInstallCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "install", "Install the roles of this node as services and start them")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("--role", roles_, "One or more roles, for example control,compute")
      ->delimiter(',')
      ->required()
      ->check(PermittedValues({"control", "compute", "storage", "connector"}));
  struct Description {
    std::string name;
    Use use;
    std::string text;
  };
  const std::vector<Description> settings{
      {"--node", Use::kAll, "The name of the node"},
      {"--storage-root", Use::kAgent, "The folder for the disks of planes"},
      {"--execution-mode", Use::kAgent, "The containers that this node can run. Default: mixed"},
      {"--compose-mode", Use::kAgent, "skip: do not start the containers"},
      {"--inventory-scan-interval-sec", Use::kAgent, "The time between two reports of the node"},
      {"--managed-disk-trim-interval-sec", Use::kAgent, "The time between two trims of the disks"},
      {"--controller-fingerprint", Use::kRemoteAgent,
       "The fingerprint of the key of the control node"},
      {"--onboarding-key-file", Use::kRemoteAgent, "The file with the key for the first connection"},
      {"--transport", Use::kRemoteAgent, "Which side opens the connection: out, in or hybrid"},
      {"--listen-host", Use::kControl, "The address of the control node"},
      {"--listen-port", Use::kControl, "The port of the control node"},
      {"--internal-listen-host", Use::kControl,
       "The address of the control node for its containers"},
      {"--mcp-allowed-hosts", Use::kControl,
       "More hosts of the MCP endpoint, with a comma between them"},
      {"--mcp-allowed-origins", Use::kControl,
       "More web origins of the MCP endpoint, with a comma between them"},
      {"--connector-host", Use::kConnector, "The address of the connector"},
      {"--connector-port", Use::kConnector, "The port of the connector"},
      {"--config", Use::kAll, "The configuration file to write (.toml)"},
      {"--state-root", Use::kAll, "The folder for the database, the keys and the state"},
      {"--log-root", Use::kAll, "The folder for logs"},
      {"--systemd-dir", Use::kAll, "The folder for the services"}};
  settings_.reserve(settings.size());
  for (const auto& [name, use, text] : settings) {
    auto& setting = settings_.emplace_back(name, use, std::nullopt);
    command_->add_option(name, setting.value, text);
  }
  command_->add_flag("--skip-systemctl", skip_systemctl_, "Only write the files");
}

bool NodeInstallCommand::Selected() const { return command_->parsed(); }

void NodeInstallCommand::Run(const GlobalOptions& options) const {
  if (HasAgent() && !Has("control") && !options.controller) {
    throw std::runtime_error("A node without the role control needs --controller.");
  }
  if (Has("connector") && HasAgent() && !Has("control")) {
    throw std::runtime_error(
        "The role connector needs the role control, or a computer without other roles.");
  }
  // The service has the same options for the server and for a connector without
  // other roles.
  const bool only_connector = !Has("control") && !HasAgent();
  std::vector<std::string> arguments;
  for (const auto& [name, use, value] : settings_) {
    if (!value) {
      continue;
    }
    if (!Uses(use)) {
      throw std::runtime_error("The option " + name + " is not for these roles.");
    }
    if (name == "--config" && std::filesystem::path(*value).extension() != ".toml") {
      throw std::runtime_error("The name of the configuration file must end with .toml.");
    }
    const bool rename = only_connector && use == Use::kConnector;
    arguments.insert(arguments.end(),
                     {rename ? "--listen" + name.substr(name.rfind('-')) : name, *value});
  }
  if (HasAgent()) {
    const std::string compute = Has("compute") ? "compute" : "";
    const std::string storage = Has("storage") ? "storage" : "";
    const bool both = !compute.empty() && !storage.empty();
    arguments.insert(arguments.end(), {"--roles", compute + (both ? "," : "") + storage});
  }
  if (skip_systemctl_) {
    arguments.emplace_back("--skip-systemctl");
  }
  const launcher::InstallLayoutResolver layout;
  const launcher::ProcessRunner programs;
  const launcher::LauncherInstallService installation(layout, programs,
                                                      launcher::InstalledProgram::kNaimCli);
  CheckInstalledRoles(installation.ParseLayout(launcher::LauncherCommandLine(arguments)).config_path);
  const auto self = std::filesystem::read_symlink("/proc/self/exe");
  if (Has("control")) {
    if (HasAgent()) {
      arguments.emplace_back("--with-hostd");
    }
    if (Has("connector")) {
      arguments.emplace_back("--with-connector");
    }
    installation.InstallController(self, launcher::LauncherCommandLine(arguments));
  } else if (HasAgent()) {
    arguments.insert(arguments.end(), {"--controller", *options.controller});
    installation.InstallHostd(self, launcher::LauncherCommandLine(arguments));
  } else {
    installation.InstallConnector(self, launcher::LauncherCommandLine(arguments));
  }
}

bool NodeInstallCommand::Uses(const Use use) const {
  switch (use) {
    case Use::kAll:
      return true;
    case Use::kControl:
      return Has("control");
    case Use::kAgent:
      return HasAgent();
    case Use::kRemoteAgent:
      return HasAgent() && !Has("control");
    case Use::kConnector:
      return Has("connector");
  }
  return false;
}

void NodeInstallCommand::CheckInstalledRoles(const std::filesystem::path& config) const {
  if (!std::filesystem::exists(config)) {
    return;
  }
  const launcher::InstallLayoutResolver layout;
  const auto installed = launcher::GeneratedConfigLoader(layout).Load(config);
  const auto check = [&](const bool installed_role, const bool new_role, const std::string& role) {
    if (installed_role && !new_role) {
      throw std::runtime_error("This computer has the role " + role +
                               ". Give all roles of the computer with --role, or first remove the "
                               "role from " + config.string() + ".");
    }
  };
  check(installed.controller.db_path.has_value(), Has("control"), "control");
  check(installed.hostd.node_name.has_value(), HasAgent(), "compute or storage");
  for (const auto* role : {"compute", "storage"}) {
    check(installed.hostd.roles.contains(role), Has(role), role);
  }
  check(installed.connector.listen_port.has_value(), Has("connector"), "connector");
}

bool NodeInstallCommand::Has(const std::string& role) const {
  return std::ranges::find(roles_, role) != roles_.end();
}

}  // namespace naim::cli
