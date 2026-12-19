#include "naim/cli/node_doctor_command.h"

#include <CLI/CLI.hpp>
#include <string>
#include <utility>

#include "naim/install/platform/process_runner.h"

namespace naim::cli {

NodeDoctorCommand::NodeDoctorCommand(CLI::App& module)
    : command_(module.add_subcommand("doctor",
                                     "Check the programs that a node needs on this computer")) {
  command_->subcommand_fallthrough(false);
}

bool NodeDoctorCommand::Selected() const { return command_->parsed(); }

LocalResult NodeDoctorCommand::Run(const GlobalOptions&) const {
  const launcher::ProcessRunner programs;
  LocalResult result;
  // systemd is only for the installation as a service.
  for (const auto& [name, program] : {std::pair{"docker", "docker"},
                                      std::pair{"systemctl", "systemctl"},
                                      std::pair{"systemd_analyze", "systemd-analyze"}}) {
    const bool found = programs.CommandExists(program);
    result.answer[name] = found;
    result.text += std::string(name) + "=" + (found ? "yes" : "no") + "\n";
  }
  if (!result.answer.at("docker").get<bool>()) {
    result.failure = "The roles compute and storage need Docker.";
  }
  return result;
}

}  // namespace naim::cli
