#include "naim/cli/node_run_command.h"

#include <CLI/CLI.hpp>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "naim/cli/control_server.h"
#include "naim/cli/permitted_values.h"
#include "naim/client/client_request_error.h"
#include "naim/connector/connector_runtime_config_loader.h"
#include "naim/connector/connector_server.h"
#include "naim/core/stop_signal.h"
#include "naim/host/agent/node_agent.h"
#include "naim/install/config/generated_config_loader.h"

namespace naim::cli {

NodeRunCommand::NodeRunCommand(CLI::App& module)
    : command_(module.add_subcommand("run", "Run one role of this node")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("--role", role_,
                       "compute and storage have the same program. Without this option the node has "
                       "the roles of the configuration file. control and connector read only the "
                       "configuration file")
      ->check(PermittedValues({"compute", "storage", "control", "connector"}));
  node_.AddTo(*command_);
  node_.AddConnectionTo(*command_);
  command_->add_option("--compose-mode", compose_mode_, "skip: do not start the containers")
      ->check(PermittedValues({"exec", "skip"}));
  command_->add_option("--inventory-scan-interval-sec", report_interval_,
                       "The time between two reports of the node");
  command_->add_option("--managed-disk-trim-interval-sec", trim_interval_,
                       "The time between two trims of the disks. 0: never");
}

bool NodeRunCommand::Selected() const { return command_->parsed(); }

LocalResult NodeRunCommand::Run(const GlobalOptions& options) const {
  // A service gets its output through a pipe. Show each line immediately.
#ifdef _WIN32
  // The Windows CRT does not support line buffering.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
#else
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
#endif
  if (role_ == "control") {
    RunControl();
  } else if (role_ == "connector") {
    RunConnector();
  } else {
    RunAgent(options);
  }
  return {};
}

void NodeRunCommand::RunAgent(const GlobalOptions& options) const {
  auto node = node_.Resolve(options);
  if (command_->count("--role") > 0) {
    node.roles = {role_};
  }
  node.compose_mode = compose_mode_.value_or(node.compose_mode);
  node.inventory_scan_interval_sec = report_interval_.value_or(node.inventory_scan_interval_sec);
  node.managed_disk_trim_interval_sec =
      trim_interval_.value_or(node.managed_disk_trim_interval_sec);
  if (node.controller_url.empty() || !node.host_private_key) {
    throw client::ClientRequestError(
        "The node needs the address of the control node and its own key. Use --config, or "
        "--controller and --host-private-key.");
  }
  hostd::NodeAgent agent(std::move(node));
  // The node agent waits up to 30 seconds for an assignment.
  const StopSignal stop(std::chrono::seconds(5));
  agent.Run(stop.Token());
}

void NodeRunCommand::RunControl() const {
  const auto config = node_.InstalledConfig();
  const auto& control = config.controller;
  if (!control.db_path || !control.artifacts_root) {
    throw client::ClientRequestError(
        "The configuration file has no control node. Use \"naim-cli serve\" to run a server with "
        "options.");
  }
  controller::ControlNodeOptions options;
  options.db_path = control.db_path->string();
  options.artifacts_root = control.artifacts_root->string();
  options.listen_host = control.listen_host.value_or(options.listen_host);
  options.listen_port = control.listen_port.value_or(options.listen_port);
  options.internal_listen_host = control.internal_listen_host;
  ControlServer::Run(std::move(options), config.hostd.node_name.value_or(""));
}

void NodeRunCommand::RunConnector() const {
  auto config = connector_server::ConnectorRuntimeConfigLoader().LoadFromEnvironment();
  if (node_.HasConfig()) {
    const auto connector = node_.InstalledConfig().connector;
    config.listen_host = connector.listen_host.value_or(config.listen_host);
    config.listen_port = connector.listen_port.value_or(config.listen_port);
  }
  if (connector_server::ConnectorServer(std::move(config)).Run() != 0) {
    throw std::runtime_error("The connector stopped with an error.");
  }
}

}  // namespace naim::cli
