#include "naim/cli/node_state_command.h"

#include <CLI/CLI.hpp>

#include "naim/cli/permitted_values.h"
#include "naim/core/node_program.h"
#include "naim/host/app/hostd_composition_root.h"
#include "naim/host/app/node_state_reader.h"
#include "naim/host/cli/hostd_command_line.h"
#include "naim/host/observation/hostd_observation_service.h"
#include "naim/host/state_apply/hostd_assignment_service.h"

namespace naim::cli {

NodeStateCommand::NodeStateCommand(CLI::App& module) {
  auto* state = module.add_subcommand("state", "The state of the planes on this computer");
  state->require_subcommand(1);
  show_ = Add(*state, "show", "Show the state that this node has");
  plan_ = AddWithDatabase(*state, "plan", "Show the work of \"apply\" without a change");
  compose_ = AddWithDatabase(*state, "compose", "Show the Docker Compose file of \"apply\"");
  apply_ = AddWithDatabase(*state, "apply", "Make the state that the control node wants");
  apply_->add_option("--compose-mode", compose_mode_, "skip: do not start the containers")
      ->check(PermittedValues({"exec", "skip"}));
  adopt_ = AddWithDatabase(
      *state, "adopt", "Record the wanted state as done, without a change of the containers");
  auto* runtime = module.add_subcommand("runtime", "The containers of the planes on this computer");
  runtime->require_subcommand(1);
  runtime_status_ = Add(*runtime, "status", "Show the status of the containers of this node");
}

CLI::App* NodeStateCommand::Add(CLI::App& parent, const std::string& name,
                                const std::string& text) {
  auto* command = parent.add_subcommand(name, text);
  command->subcommand_fallthrough(false);
  node_.AddTo(*command);
  return command;
}

CLI::App* NodeStateCommand::AddWithDatabase(CLI::App& parent, const std::string& name,
                                            const std::string& text) {
  auto* command = Add(parent, name, text);
  command->add_option("--db", db_path_, "The database of the control node");
  command->add_option("--artifacts-root", artifacts_root_, "The folder for plane files");
  return command;
}

bool NodeStateCommand::Selected() const {
  return show_->parsed() || plan_->parsed() || compose_->parsed() || apply_->parsed() ||
         adopt_->parsed() || runtime_status_->parsed();
}

LocalResult NodeStateCommand::Run(const GlobalOptions& options) const {
  const auto node = node_.Resolve(options);
  return options.Json() ? Answer(node) : Show(node);
}

LocalResult NodeStateCommand::Answer(const hostd::NaimNodeConfig& node) const {
  const hostd::NodeStateReader reader(node.node_name, node.state_root);
  if (runtime_status_->parsed()) {
    return {.answer = reader.Runtime()};
  }
  if (plan_->parsed()) {
    return {.answer = reader.Plan(db_path_.value_or(node.db_path),
                                  artifacts_root_.value_or(node.artifacts_root), node.storage_root,
                                  node.runtime_root)};
  }
  if (compose_->parsed()) {
    return {.answer = {{"node", node.node_name}, {"compose", Show(node).text}}};
  }
  if (!show_->parsed()) {
    Show(node);
  }
  return {.answer = reader.Applied()};
}

LocalResult NodeStateCommand::Show(const hostd::NaimNodeConfig& node) const {
  const auto db_path = db_path_.value_or(node.db_path);
  const auto artifacts_root = artifacts_root_.value_or(node.artifacts_root);
  const hostd::HostdCompositionRoot services(NodeProgram::kNaimCli);
  if (show_->parsed()) {
    services.observations().ShowLocalState(node.node_name, node.state_root);
  } else if (runtime_status_->parsed()) {
    services.observations().ShowRuntimeStatus(node.node_name, node.state_root);
  } else if (plan_->parsed()) {
    services.assignments().ShowStateOps(db_path, node.node_name, artifacts_root, node.storage_root,
                                        node.runtime_root, node.state_root);
  } else if (compose_->parsed()) {
    return {.text = services.assignments().RenderStateCompose(db_path, node.node_name,
                                                              node.storage_root,
                                                              node.runtime_root)};
  } else if (apply_->parsed()) {
    services.assignments().ApplyStateOps(
        db_path, node.node_name, artifacts_root, node.storage_root, node.runtime_root,
        node.state_root,
        hostd::HostdCommandLine::ResolveComposeMode(compose_mode_.value_or(node.compose_mode)));
  } else {
    services.assignments().AdoptStateOps(db_path, node.node_name, artifacts_root,
                                         node.storage_root, node.runtime_root, node.state_root);
  }
  return {};
}

}  // namespace naim::cli
