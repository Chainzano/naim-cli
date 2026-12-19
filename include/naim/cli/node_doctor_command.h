#pragma once

#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "node doctor": the programs that a node needs on this computer.
class NodeDoctorCommand final : public LocalCommand {
 public:
  explicit NodeDoctorCommand(CLI::App& module);
  NodeDoctorCommand(const NodeDoctorCommand&) = delete;
  NodeDoctorCommand& operator=(const NodeDoctorCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
};

}  // namespace naim::cli
