#include "naim/cli/node_restore_command.h"

#include <CLI/CLI.hpp>

#include "naim/cli/permitted_values.h"
#include "naim/core/node_program.h"
#include "naim/host/app/hostd_composition_root.h"
#include "naim/host/app/hostd_host_state_restore_support.h"
#include "naim/host/observation/hostd_observation_service.h"

namespace naim::cli {

NodeRestoreCommand::NodeRestoreCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "restore", "Mount the disks of this node and install its network guards again")) {
  command_->subcommand_fallthrough(false);
  node_.AddTo(*command_);
  node_.AddConnectionTo(*command_);
  command_->add_option("--phase", phase_,
                       "storage: before Docker starts. start: also restart the containers that "
                       "need it. check: only correct what is missing")
      ->required()
      ->check(PermittedValues({"storage", "start", "check"}));
}

bool NodeRestoreCommand::Selected() const { return command_->parsed(); }

void NodeRestoreCommand::Run(const GlobalOptions& options) const {
  const auto node = node_.Resolve(options);
  hostd::HostdCompositionRoot(NodeProgram::kNaimCli).observations().RestoreLocalHostState(
      std::nullopt,
      node.controller_url.empty() ? std::nullopt : std::optional(node.controller_url),
      node.host_private_key, node.controller_fingerprint, node.onboarding_key,
      node.onboarding_key_file, node.node_name, node.storage_root, node.runtime_root,
      node.state_root, *hostd::HostdHostStateRestoreSupport::ParsePhase(phase_));
}

}  // namespace naim::cli
