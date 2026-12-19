#include "naim/cli/node_service_command.h"

#include <CLI/CLI.hpp>
#include <set>

#include "naim/cli/permitted_values.h"
#include "naim/install/install/launcher_install_service.h"

namespace naim::cli {

NodeServiceCommand::NodeServiceCommand(CLI::App& module)
    : command_(module.add_subcommand("service", "Control the installed services of this node")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("action", action_, "What to do. uninstall keeps the data of the node")
      ->required()
      ->check(PermittedValues({"status", "start", "stop", "restart", "verify", "uninstall"}));
  command_->add_option("--role", roles_, "One or more roles, for example control,compute. compute and storage have the same "
                       "service")
      ->delimiter(',')
      ->required()
      ->check(PermittedValues({"control", "compute", "storage", "connector"}));
  command_->add_option("--systemd-dir", systemd_dir_, "The folder of the services");
}

bool NodeServiceCommand::Selected() const { return command_->parsed(); }

void NodeServiceCommand::Run(const GlobalOptions&) const {
  std::set<std::string> services;
  for (const auto& role : roles_) {
    services.insert(role == "control" ? "controller" : role == "connector" ? role : "hostd");
  }
  std::vector<std::string> arguments;
  if (!systemd_dir_.empty()) {
    arguments = {"--systemd-dir", systemd_dir_};
  }
  const launcher::InstallLayoutResolver layout;
  const launcher::ProcessRunner programs;
  const launcher::LauncherInstallService installation(layout, programs,
                                                      launcher::InstalledProgram::kNaimCli);
  for (const auto& service : services) {
    installation.ServiceCommand(action_, service, launcher::LauncherCommandLine(arguments));
  }
}

}  // namespace naim::cli
