#pragma once

#include <cstdint>
#include <string>

#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

class ComputeCommand final : public LocalCommand {
 public:
  explicit ComputeCommand(CLI::App &module);

  bool Selected() const override;
  LocalResult Run(const GlobalOptions &options) const override;

 private:
  CLI::App *command_;
  std::string config_;
  unsigned device_ = 0;
  std::string action_;
  std::string model_;
  std::uint64_t minimum_ = 0;
};

}  // namespace naim::cli
