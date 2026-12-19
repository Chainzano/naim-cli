#include "naim/cli/node_service_command.h"

#include <CLI/CLI.hpp>
#include <iostream>

#include "naim/cli/permitted_values.h"
#include "naim/install/install/install_result_text.h"
#include "naim/install/install/node_install_service.h"

namespace naim::cli {

NodeServiceCommand::NodeServiceCommand(CLI::App& module)
    : command_(module.add_subcommand("service", "Control the installed services of this node")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("action", action_, "What to do. uninstall keeps the data of the node")
      ->required()
      ->check(PermittedValues({"status", "start", "stop", "restart", "verify", "uninstall"}));
  command_->add_option("--role", roles_,
                       "One or more roles, for example control,compute. compute and storage have "
                       "the same service")
      ->delimiter(',')
      ->required()
      ->check(PermittedValues({"control", "compute", "storage", "connector"}));
  command_->add_option("--systemd-dir", systemd_dir_, "The folder of the services");
}

bool NodeServiceCommand::Selected() const { return command_->parsed(); }

LocalResult NodeServiceCommand::Run(const GlobalOptions& options) const {
  const launcher::InstallLayoutResolver layouts;
  const launcher::ProcessRunner programs;
  const launcher::LauncherInstallService installation(layouts, programs,
                                                      launcher::InstalledProgram::kNaimCli);
  const launcher::ServiceOptions folder{
      .systemd_dir = systemd_dir_.value_or(layouts.DefaultInstallLayout().systemd_dir.string())};
  LocalResult result{.answer = {{"action", action_}, {"services", nlohmann::json::array()}}};
  for (const auto& service : launcher::NodeInstallService::ServicesOf(roles_)) {
    if (action_ != "status") {
      installation.ControlServices(action_, service, folder);
    }
    if (options.Json()) {
      AddStates(installation, installation.ServiceStates(service, folder), result);
    } else if (action_ == "status") {
      std::cout << launcher::InstallResultText::Of(installation.ServiceStates(service, folder))
                << std::flush;
      installation.ShowServices(service);
    } else if (action_ == "verify") {
      result.text += "verified units for role=" + service + "\n";
    }
  }
  return result;
}

void NodeServiceCommand::AddStates(const launcher::LauncherInstallService& installation,
                                   const std::vector<launcher::ServiceState>& states,
                                   LocalResult& result) const {
  for (const auto& state : states) {
    const auto active_state = installation.ActiveState(state.unit);
    result.answer["services"].push_back({{"unit", state.unit},
                                         {"installed", state.installed},
                                         {"active_state", active_state}});
    if (action_ == "status" && active_state != "active") {
      result.failure = "One or more services do not work.";
    }
  }
}

}  // namespace naim::cli
