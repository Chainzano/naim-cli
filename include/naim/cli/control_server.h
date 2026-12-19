#pragma once

#include <string>

#include "naim/api/server/control_node_options.h"

namespace naim::cli {

// The server of the role control in this process.
class ControlServer final {
 public:
  // Works until SIGTERM or Ctrl+C. `node_name` is the node on this computer, or
  // empty.
  static void Run(controller::ControlNodeOptions options, const std::string& node_name);

 private:
  // The settings of the environment, with the addresses of this server.
  static controller::ControlNodeSettings Settings(const controller::ControlNodeOptions& options,
                                                  const std::string& node_name);
};

}  // namespace naim::cli
