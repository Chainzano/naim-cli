#include "naim/cli/control_server.h"

#include <cstdlib>
#include <filesystem>
#include <stdexcept>

#include "naim/api/server/control_node.h"
#include "naim/core/stop_signal.h"

namespace naim::cli {

void ControlServer::Run(controller::ControlNodeOptions options, const std::string& node_name) {
  std::filesystem::create_directories(
      std::filesystem::absolute(options.db_path).parent_path());
  std::filesystem::create_directories(options.artifacts_root);
  // Some services of the library read these addresses from the environment. A
  // value of the operator has priority.
  const auto give = [](const char* name, const std::string& value) {
    if (!value.empty()) {
      setenv(name, value.c_str(), 0);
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
  // The dashboard reads this address. It must not name a Skills Factory that
  // this server does not use.
  if (options.skills_factory_upstream) {
    setenv("NAIM_SKILLS_FACTORY_UPSTREAM", options.skills_factory_upstream->c_str(), 1);
  } else {
    unsetenv("NAIM_SKILLS_FACTORY_UPSTREAM");
  }
  const StopSignal stop(controller::ControlNode::kStopLimit);
  if (controller::ControlNode(std::move(options)).Serve(stop.Token()) != 0) {
    throw std::runtime_error("The server stopped with an error.");
  }
}

}  // namespace naim::cli
