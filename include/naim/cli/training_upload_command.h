#pragma once

#include <optional>
#include <string>

#include "naim/cli/custom_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "training upload": sends a dataset to a storage node. Ctrl+C pauses the
// upload, and --resume continues it.
class TrainingUploadCommand final : public CustomCommand {
 public:
  explicit TrainingUploadCommand(CLI::App& module);

  bool Selected() const override;
  ExitCode Run(const CommandContext& context) const override;

 private:
  CLI::App* command_;
  std::string file_;
  std::string node_;
  std::string resume_;
};

}  // namespace naim::cli
