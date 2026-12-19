#include "naim/cli/control_server.h"

#include <filesystem>
#include <stdexcept>

#include "naim/api/server/control_node.h"
#include "naim/api/settings/control_node_settings_loader.h"
#include "naim/core/stop_signal.h"
#include "naim/settings/environment.h"

namespace naim::cli {

void ControlServer::Run(controller::ControlNodeOptions options, const std::string& node_name) {
  std::filesystem::create_directories(
      std::filesystem::absolute(options.db_path).parent_path());
  std::filesystem::create_directories(options.artifacts_root);
  options.settings = Settings(options, node_name);
  const StopSignal stop(controller::ControlNode::kStopLimit);
  if (controller::ControlNode(std::move(options)).Serve(stop.Token()) != 0) {
    throw std::runtime_error("The server stopped with an error.");
  }
}

controller::ControlNodeSettings ControlServer::Settings(
    const controller::ControlNodeOptions& options, const std::string& node_name) {
  auto environment = Environment::OfProcess();
  // A value of the operator has priority.
  const auto give = [&environment](const char* name, const std::string& value) {
    if (!value.empty()) {
      environment.SetDefault(name, value);
    }
  };
  const auto port = std::to_string(options.listen_port);
  give("NAIM_CONTROLLER_ADMIN_UPSTREAM",
       "http://" + (options.listen_host == "0.0.0.0" ? "127.0.0.1" : options.listen_host) + ":" +
           port);
  if (options.internal_listen_host) {
    give("NAIM_CONTROLLER_INTERNAL_HOST", *options.internal_listen_host);
    give("NAIM_CONTROLLER_INTERNAL_UPSTREAM",
         "http://" + *options.internal_listen_host + ":" + port);
  }
  give("NAIM_HOSTD_NODE_NAME", node_name);
  const controller::ControlNodeSettingsLoader loader(environment);
  auto settings = loader.Load();
  settings.control.telemetry = loader.Telemetry();
  // The dashboard shows this address. It must not name a Skills Factory that
  // this server does not use.
  settings.control.upstreams.skills_factory = options.skills_factory_upstream.value_or("");
  return settings;
}

}  // namespace naim::cli
