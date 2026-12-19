#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

#include "naim/cli/custom_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "models remove": deletes a model and waits until its files are deleted. The
// deletion of a saved training model completes only when a client reads its
// status.
class ModelRemoveCommand final : public CustomCommand {
 public:
  explicit ModelRemoveCommand(CLI::App& module);

  bool Selected() const override;
  ExitCode Run(const CommandContext& context) const override;

 private:
  // `started`: the answer of models.delete.
  static ExitCode Follow(const CommandContext& context, const nlohmann::json& started);
  // The job of the deletion in the answer of models.jobs.
  static std::optional<nlohmann::json> Job(const nlohmann::json& answer,
                                           const nlohmann::json& id);

  CLI::App* command_;
  std::string model_id_;
};

}  // namespace naim::cli
