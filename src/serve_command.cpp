#include "naim/cli/serve_command.h"

#include <CLI/CLI.hpp>

#include "naim/cli/control_server.h"

namespace naim::cli {

ServeCommand::ServeCommand(CLI::App& app)
    : command_(app.add_subcommand("serve", "Run the server of a control node")) {
  node_.db_path = "var/controller.sqlite";
  node_.artifacts_root = "var/artifacts";
  command_->subcommand_fallthrough(false);
  command_->add_option("--db", node_.db_path, "The database of the control node")
      ->capture_default_str();
  command_->add_option("--artifacts-root", node_.artifacts_root, "The folder for plane files")
      ->capture_default_str();
  command_->add_option("--listen-host", node_.listen_host)->capture_default_str();
  command_->add_option("--listen-port", node_.listen_port)->capture_default_str();
  command_->add_option("--internal-listen-host", node_.internal_listen_host,
                       "A second address, for the containers of this node");
  command_->add_option("--skills-factory-upstream", node_.skills_factory_upstream,
                       "A Skills Factory in another process. Default: in this process");
}

bool ServeCommand::Selected() const { return command_->parsed(); }

LocalResult ServeCommand::Run(const GlobalOptions&) const {
  ControlServer::Run(node_, "");
  return {};
}

}  // namespace naim::cli
