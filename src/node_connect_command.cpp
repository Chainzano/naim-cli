#include "naim/cli/node_connect_command.h"

#include <CLI/CLI.hpp>

#include "naim/cli/permitted_values.h"
#include "naim/install/app/hostd_registration_service.h"

namespace naim::cli {

NodeConnectCommand::NodeConnectCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "connect", "Accept a node in the database of the control node on this computer")) {
  node_.source = "naim-cli node connect";
  command_->subcommand_fallthrough(false);
  command_->add_option("node", node_.node_name, "The name of the node")->required();
  command_->add_option("--public-key", node_.public_key, "The key of the node, or a file with it")
      ->required();
  command_->add_option("--db", node_.db_path, "The database of the control node")
      ->required()
      ->check(CLI::ExistingFile);
  command_->add_option("--address", node_.advertised_address, "The address of the node");
  command_->add_option("--controller-fingerprint", node_.controller_fingerprint,
                       "The fingerprint of the key of the control node");
  command_->add_option("--transport", node_.transport_mode, "Which side opens the connection")
      ->check(PermittedValues({"out", "in", "hybrid"}))
      ->capture_default_str();
  command_->add_option("--execution-mode", node_.execution_mode)->capture_default_str();
}

bool NodeConnectCommand::Selected() const { return command_->parsed(); }

LocalResult NodeConnectCommand::Run(const GlobalOptions&) const {
  launcher::HostdRegistrationService().Connect(node_);
  return {.answer = {{"node", node_.node_name}, {"registration_state", "registered"}},
          .text = "registered hostd node=" + node_.node_name + "\n"};
}

}  // namespace naim::cli
