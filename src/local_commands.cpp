#include "naim/cli/local_commands.h"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <exception>
#include <ostream>

#include "naim/cli/access_bootstrap_command.h"
#include "naim/cli/access_grant_command.h"
#include "naim/cli/access_key_command.h"
#include "naim/cli/answer_writer.h"
#include "naim/cli/compute_command.h"
#include "naim/cli/db_init_command.h"
#include "naim/cli/node_connect_command.h"
#include "naim/cli/node_disks_trim_command.h"
#include "naim/cli/node_doctor_command.h"
#include "naim/cli/node_install_command.h"
#include "naim/cli/node_release_queue_command.h"
#include "naim/cli/node_restore_command.h"
#include "naim/cli/node_run_command.h"
#include "naim/cli/node_security_command.h"
#include "naim/cli/node_service_command.h"
#include "naim/cli/node_state_command.h"
#include "naim/cli/output_to_error.h"
#include "naim/cli/serve_command.h"
#include "naim/client/client_request_error.h"
#include "naim/install/install/install_options_error.h"

namespace naim::cli {

LocalCommands::LocalCommands(CLI::App& app) {
  auto& access = *app.get_subcommand("access");
  auto& grants = *access.add_subcommand("grant", "The installation grants of the control node");
  grants.require_subcommand(1);
  grants.subcommand_fallthrough(false);
  auto& nodes = *app.get_subcommand("nodes");
  commands_.push_back(std::make_unique<ServeCommand>(app));
  commands_.push_back(std::make_unique<DbInitCommand>(app));
  commands_.push_back(std::make_unique<AccessBootstrapCommand>(access));
  commands_.push_back(std::make_unique<AccessKeyCommand>(*access.get_subcommand("key")));
  commands_.push_back(std::make_unique<AccessGrantCommand>(grants));
  commands_.push_back(std::make_unique<NodeInstallCommand>(nodes));
  commands_.push_back(std::make_unique<NodeRunCommand>(nodes));
  commands_.push_back(std::make_unique<NodeSecurityCommand>(nodes));
  commands_.push_back(std::make_unique<NodeServiceCommand>(nodes));
  commands_.push_back(std::make_unique<NodeConnectCommand>(nodes));
  commands_.push_back(std::make_unique<NodeDoctorCommand>(nodes));
  commands_.push_back(std::make_unique<NodeRestoreCommand>(nodes));
  commands_.push_back(std::make_unique<NodeDisksTrimCommand>(nodes));
  commands_.push_back(std::make_unique<ComputeCommand>(nodes));
  commands_.push_back(std::make_unique<NodeStateCommand>(nodes));
  commands_.push_back(
      std::make_unique<NodeReleaseQueueCommand>(*nodes.get_subcommand("release")));
}

std::optional<ExitCode> LocalCommands::Run(const GlobalOptions& options,
                                           std::ostream& out,
                                           std::ostream& error) const {
  const auto command = std::ranges::find_if(
      commands_, [](const auto& candidate) { return candidate->Selected(); });
  if (command == commands_.end()) {
    return std::nullopt;
  }
  const auto fail = [&](const std::string& reason, const ExitCode code) {
    error << "error: " << reason << "\n";
    return code;
  };
  try {
    const auto result = Work(**command, options);
    if (!options.Json()) {
      out << result.text;
    } else if (!result.answer.is_null()) {
      AnswerWriter(/*json=*/true, out, error).Write(result.answer);
    }
    return result.failure ? fail(*result.failure, ExitCode::kRefused) : ExitCode::kDone;
  } catch (const client::ClientRequestError& failure) {
    return fail(failure.what(), ExitCode::kWrongCommand);
  } catch (const launcher::InstallOptionsError& failure) {
    return fail(failure.what(), ExitCode::kWrongCommand);
  } catch (const std::exception& failure) {
    return fail(failure.what(), ExitCode::kRefused);
  }
}

LocalResult LocalCommands::Work(const LocalCommand& command, const GlobalOptions& options) {
  if (!options.Json()) {
    return command.Run(options);
  }
  const OutputToError progress;
  return command.Run(options);
}

}  // namespace naim::cli
