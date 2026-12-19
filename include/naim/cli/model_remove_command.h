#pragma once

#include <string>

#include "naim/cli/custom_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "models remove": deletes a model and waits until its files are deleted.
class ModelRemoveCommand final : public CustomCommand {
 public:
  explicit ModelRemoveCommand(CLI::App& module);

  bool Selected() const override;
  ExitCode Run(const CommandContext& context) const override;

 private:
  CLI::App* command_;
  std::string model_id_;
};

}  // namespace naim::cli
