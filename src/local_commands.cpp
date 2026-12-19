#include "naim/cli/local_commands.h"

#include <CLI/CLI.hpp>
#include <exception>
#include <ostream>

#include "naim/cli/access_bootstrap_command.h"
#include "naim/cli/access_key_command.h"
#include "naim/cli/db_init_command.h"
#include "naim/cli/node_connect_command.h"
#include "naim/cli/node_disks_trim_command.h"
#include "naim/cli/node_doctor_command.h"
#include "naim/cli/node_install_command.h"
#include "naim/cli/node_release_queue_command.h"
#include "naim/cli/node_restore_command.h"
#include "naim/cli/node_run_command.h"
#include "naim/cli/node_service_command.h"
#include "naim/cli/node_state_command.h"
#include "naim/cli/serve_command.h"

namespace naim::cli {

LocalCommands::LocalCommands(CLI::App& app) {
  auto& access = *app.get_subcommand("access");
  auto& nodes = *app.get_subcommand("nodes");
  commands_.push_back(std::make_unique<ServeCommand>(app));
  commands_.push_back(std::make_unique<DbInitCommand>(app));
  commands_.push_back(std::make_unique<AccessBootstrapCommand>(access));
  commands_.push_back(std::make_unique<AccessKeyCommand>(*access.get_subcommand("key")));
  commands_.push_back(std::make_unique<NodeInstallCommand>(nodes));
  commands_.push_back(std::make_unique<NodeRunCommand>(nodes));
  commands_.push_back(std::make_unique<NodeServiceCommand>(nodes));
  commands_.push_back(std::make_unique<NodeConnectCommand>(nodes));
  commands_.push_back(std::make_unique<NodeDoctorCommand>(nodes));
  commands_.push_back(std::make_unique<NodeRestoreCommand>(nodes));
  commands_.push_back(std::make_unique<NodeDisksTrimCommand>(nodes));
  commands_.push_back(std::make_unique<NodeStateCommand>(nodes));
  commands_.push_back(
      std::make_unique<NodeReleaseQueueCommand>(*nodes.get_subcommand("release")));
}

std::optional<ExitCode> LocalCommands::Run(const GlobalOptions& options,
                                           std::ostream& error) const {
  for (const auto& command : commands_) {
    if (!command->Selected()) {
      continue;
    }
    try {
      command->Run(options);
      return ExitCode::kDone;
    } catch (const std::exception& failure) {
      error << "error: " << failure.what() << "\n";
      return ExitCode::kRefused;
    }
  }
  return std::nullopt;
}

}  // namespace naim::cli
