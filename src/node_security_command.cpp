#include "naim/cli/node_security_command.h"

#include <CLI/CLI.hpp>

#include "naim/install/install/install_result_text.h"
#include "naim/install/install/node_security_files.h"

namespace naim::cli {

NodeSecurityCommand::NodeSecurityCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "security",
          "Write the files for the isolation of containers and load the AppArmor profiles")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("--host-root", host_root_,
                       "The root folder of the computer. In a container: its mount. NAIM_INSTALL_ROOT has no effect");
}

bool NodeSecurityCommand::Selected() const { return command_->parsed(); }

LocalResult NodeSecurityCommand::Run(const GlobalOptions&) const {
  const auto state = launcher::NodeSecurityFiles().Install(host_root_, /*load_profiles=*/true);
  return {.answer = {{"node_security", launcher::InstallResultText::Name(state)}},
          .text = launcher::InstallResultText::Of(state)};
}

}  // namespace naim::cli
