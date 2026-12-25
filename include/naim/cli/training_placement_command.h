#pragma once

#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <vector>

#include "naim/cli/custom_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

class TrainingPlacementCommand final : public CustomCommand {
 public:
  explicit TrainingPlacementCommand(CLI::App& draft);
  bool Selected() const override;
  ExitCode Run(const CommandContext& context) const override;

 private:
  void UpdateSingleNode(nlohmann::json& settings, const std::string& type) const;

  CLI::App* command_;
  std::string draft_;
  std::string block_;
  std::optional<std::string> node_;
  std::vector<std::string> gpus_;
  std::optional<std::string> peer_;
  std::optional<std::string> peer_gpu_;
  bool solo_ = false;
  std::optional<std::string> mode_;
  std::vector<std::string> workers_;
  bool clear_group_ = false;
};

}  // namespace naim::cli
