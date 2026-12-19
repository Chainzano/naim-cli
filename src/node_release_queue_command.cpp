#include "naim/cli/node_release_queue_command.h"

#include <CLI/CLI.hpp>
#include <iostream>
#include <utility>

#include "naim/client/client_request_error.h"
#include "naim/control/host/managed_release_rollout.h"

namespace naim::cli {
namespace {

constexpr const char* kStandardInput = "-";

}  // namespace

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
      ->required()
      ->check(CLI::ExistingFile | CLI::IsMember({kStandardInput}));
  command_->add_option("--message", message_, "The text for the event log");
}

bool NodeReleaseQueueCommand::Selected() const { return command_->parsed(); }

LocalResult NodeReleaseQueueCommand::Run(const GlobalOptions&) const {
  auto answer = controller::ManagedReleaseRollout(db_path_).Start(
      Manifest(), manifest_path_ == kStandardInput ? "standard input" : manifest_path_, message_);
  auto text = answer.dump(2) + "\n";
  return {.answer = std::move(answer), .text = std::move(text)};
}

nlohmann::json NodeReleaseQueueCommand::Manifest() const {
  try {
    return manifest_path_ == kStandardInput
               ? nlohmann::json::parse(std::cin)
               : controller::ManagedReleaseRollout::LoadManifest(manifest_path_);
  } catch (const nlohmann::json::exception&) {
    throw client::ClientRequestError("The manifest is not JSON.");
  }
}

}  // namespace naim::cli
