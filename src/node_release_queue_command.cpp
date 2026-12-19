#include "naim/cli/node_release_queue_command.h"

#include <CLI/CLI.hpp>
#include <iostream>
#include <nlohmann/json.hpp>

#include "naim/control/host/managed_release_rollout.h"

namespace naim::cli {

NodeReleaseQueueCommand::NodeReleaseQueueCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "queue",
          "Queue the update of the nodes and their Knowledge Vaults to a release, on the computer "
          "of the control node")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("--db", db_path_, "The database of the control node")
      ->required()
      ->check(CLI::ExistingFile);
  command_
      ->add_option("--manifest", manifest_path_,
                   "The file of the release manifest, or - for the standard input")
      ->required();
  command_->add_option("--message", message_, "The text for the event log");
}

bool NodeReleaseQueueCommand::Selected() const { return command_->parsed(); }

void NodeReleaseQueueCommand::Run(const GlobalOptions&) const {
  const bool from_input = manifest_path_ == "-";
  const auto manifest =
      from_input ? nlohmann::json::parse(std::cin)
                 : controller::ManagedReleaseRollout::LoadManifest(manifest_path_);
  std::cout << controller::ManagedReleaseRollout(db_path_)
                   .Start(manifest, from_input ? "standard input" : manifest_path_, message_)
                   .dump(2)
            << "\n";
}

}  // namespace naim::cli
