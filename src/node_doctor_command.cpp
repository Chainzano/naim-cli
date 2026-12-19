#include "naim/cli/node_doctor_command.h"

#include <CLI/CLI.hpp>
#include <iostream>
#include <stdexcept>

#include "naim/install/platform/process_runner.h"

namespace naim::cli {

NodeDoctorCommand::NodeDoctorCommand(CLI::App& module)
    : command_(module.add_subcommand("doctor",
                                     "Check the programs that a node needs on this computer")) {
  command_->subcommand_fallthrough(false);
}

bool NodeDoctorCommand::Selected() const { return command_->parsed(); }

void NodeDoctorCommand::Run(const GlobalOptions&) const {
  const launcher::ProcessRunner programs;
  const bool docker = programs.CommandExists("docker");
  const auto show = [](const char* name, bool found) {
    std::cout << name << "=" << (found ? "yes" : "no") << "\n";
  };
  show("docker", docker);
  // Only for the installation as a service.
  show("systemctl", programs.CommandExists("systemctl"));
  show("systemd_analyze", programs.CommandExists("systemd-analyze"));
  if (!docker) {
    throw std::runtime_error("The roles compute and storage need Docker.");
  }
}

}  // namespace naim::cli
