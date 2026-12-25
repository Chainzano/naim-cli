#include "naim/cli/node_install_command.h"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <filesystem>

#include "naim/cli/permitted_values.h"
#include "naim/client/client_request_error.h"
#include "naim/core/platform_compat.h"
#include "naim/install/config/generated_config_loader.h"
#include "naim/install/install/install_result_text.h"
#include "naim/install/install/launcher_install_service.h"
#include "naim/install/install/node_install_service.h"

namespace naim::cli {

using client::ClientRequestError;

NodeInstallCommand::NodeInstallCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "install", "Install the roles of this node as services and start them")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("--role", roles_, "One or more roles, for example control,compute")
      ->delimiter(',')
      ->required()
      ->check(PermittedValues({"control", "compute", "storage", "connector"}));
  command_->add_option("--node", node_name_, "The name of the node");
  AddOption(Use::kAgent, "--storage-root", agent_.storage_root,
            "The folder for the disks of planes");
  AddOption(Use::kAgent, "--execution-mode", agent_.execution_mode,
            "The containers that this node can run. Default: mixed");
  AddOption(Use::kAgent, "--compose-mode", agent_.compose_mode,
            "skip: do not start the containers");
  AddOption(Use::kAgent, "--inventory-scan-interval-sec", agent_.inventory_scan_interval_sec,
            "The time between two reports of the node");
  AddOption(Use::kAgent, "--managed-disk-trim-interval-sec", agent_.managed_disk_trim_interval_sec,
            "The time between two trims of the disks");
  AddOption(Use::kRemoteAgent, "--controller-fingerprint", connection_.controller_fingerprint,
            "The fingerprint of the key of the control node");
  AddOption(Use::kRemoteAgent, "--onboarding-key-file", onboarding_key_file_,
            "The file with the key for the first connection")
      ->check(CLI::ExistingFile);
  AddOption(Use::kRemoteAgent, "--transport", connection_.transport_mode,
            "Which side opens the connection: out, in or hybrid");
  AddOption(Use::kControl, "--listen-host", control_.listen_host,
            "The address of the control node");
  AddOption(Use::kControl, "--listen-port", control_.listen_port, "The port of the control node");
  AddOption(Use::kControl, "--internal-listen-host", control_.internal_listen_host,
            "The address of the control node for its containers");
  AddOption(Use::kControl, "--mcp-allowed-hosts", control_.mcp_allowed_hosts,
            "More hosts of the MCP endpoint, with a comma between them");
  AddOption(Use::kControl, "--mcp-allowed-origins", control_.mcp_allowed_origins,
            "More web origins of the MCP endpoint, with a comma between them");
  AddOption(Use::kConnector, "--connector-host", connector_.listen_host,
            "The address of the connector");
  AddOption(Use::kConnector, "--connector-port", connector_.listen_port,
            "The port of the connector");
  command_->add_option("--config", config_, "The configuration file to write (.toml)");
  command_->add_option("--state-root", state_root_,
                       "The folder for the database, the keys and the state");
  command_->add_option("--log-root", log_root_, "The folder for logs");
  command_->add_option("--systemd-dir", systemd_dir_, "The folder for the services only. As root, the files for the isolation of containers go to the folders of the system. NAIM_INSTALL_ROOT moves all files");
  command_->add_flag("--skip-systemctl", skip_systemctl_, "Only write the files");
}

template <typename Value>
CLI::Option* NodeInstallCommand::AddOption(const Use use, const std::string& name, Value& value,
                                           const std::string& text) {
  auto* option = command_->add_option(name, value, text);
  role_options_.push_back({option, use});
  return option;
}

bool NodeInstallCommand::Selected() const { return command_->parsed(); }

LocalResult NodeInstallCommand::Run(const GlobalOptions& options) const {
  const launcher::InstallLayoutResolver layouts;
  const launcher::ProcessRunner programs;
  const launcher::LauncherInstallService installation(layouts, programs);
  const auto result =
      launcher::NodeInstallService(installation, launcher::GeneratedConfigLoader(layouts))
          .Install(InstallOptions(options));
  nlohmann::json answer{{"service", result.service}, {"status_command", result.status_command}};
  for (const auto& [name, value] :
       {std::pair{"node", result.node_name},
        std::pair{"controller_url", result.controller_url},
        std::pair{"controller_internal_url", result.controller_internal_url},
        std::pair{"agent_public_key", result.agent_public_key.string()},
        std::pair{"registration_command",
                  launcher::InstallResultText::RegistrationCommand(result)}}) {
    if (!value.empty()) {
      answer[name] = value;
    }
  }
  if (result.security) {
    answer["node_security"] = launcher::InstallResultText::Name(*result.security);
  }
  return {.answer = std::move(answer), .text = launcher::InstallResultText::Of(result)};
}

launcher::NodeInstallOptions NodeInstallCommand::InstallOptions(
    const GlobalOptions& options) const {
  for (const auto& [option, use] : role_options_) {
    if (option->count() > 0 && !Uses(use)) {
      throw ClientRequestError("The option " + option->get_name() + " is not for these roles.");
    }
  }
  const auto executable = platform::ExecutablePath();
  if (executable.empty()) {
    throw ClientRequestError("Cannot find the path of naim-cli.");
  }
  launcher::NodeInstallOptions node{
      .target = {.layout = Layout(),
                 .binary_path = executable,
                 .skip_systemctl = skip_systemctl_},
      .node_name = node_name_};
  if (Has("control")) {
    node.control = control_;
  }
  if (Has("connector")) {
    node.connector = connector_;
  }
  if (HasAgent()) {
    node.agent = agent_;
    node.agent->compute = Has("compute");
    node.agent->storage = Has("storage");
  }
  if (Uses(Use::kRemoteAgent)) {
    if (!options.controller) {
      throw ClientRequestError("A node without the role control needs --controller.");
    }
    node.connection = connection_;
    node.connection->controller_url = *options.controller;
    if (!onboarding_key_file_.empty()) {
      node.connection->onboarding_key_file = onboarding_key_file_;
    }
  }
  return node;
}

launcher::InstallLayout NodeInstallCommand::Layout() const {
  auto layout = launcher::InstallLayoutResolver().DefaultInstallLayout();
  for (const auto& [value, path] : {std::pair{&config_, &layout.config_path},
                                    std::pair{&state_root_, &layout.state_root},
                                    std::pair{&log_root_, &layout.log_root},
                                    std::pair{&systemd_dir_, &layout.systemd_dir}}) {
    if (*value) {
      *path = **value;
    }
  }
  return layout;
}

bool NodeInstallCommand::Uses(const Use use) const {
  switch (use) {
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

bool NodeInstallCommand::Has(const std::string& role) const {
  return std::ranges::find(roles_, role) != roles_.end();
}

}  // namespace naim::cli
