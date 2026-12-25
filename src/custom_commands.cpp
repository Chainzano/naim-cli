#include "naim/cli/custom_commands.h"

#include <CLI/CLI.hpp>
#include <algorithm>

#include "naim/cli/chat_command.h"
#include "naim/cli/model_add_command.h"
#include "naim/cli/model_remove_command.h"
#include "naim/cli/plane_edit_command.h"
#include "naim/cli/training_placement_command.h"
#include "naim/cli/training_upload_command.h"

namespace naim::cli {

CustomCommands::CustomCommands(CLI::App& app) {
  commands_.push_back(std::make_unique<PlaneEditCommand>(*app.get_subcommand("planes")));
  commands_.push_back(std::make_unique<ModelAddCommand>(*app.get_subcommand("models")));
  commands_.push_back(std::make_unique<ModelRemoveCommand>(*app.get_subcommand("models")));
  commands_.push_back(std::make_unique<ChatCommand>(*app.get_subcommand("chat")));
  auto& training = *app.get_subcommand("training");
  commands_.push_back(std::make_unique<TrainingUploadCommand>(training));
  commands_.push_back(std::make_unique<TrainingPlacementCommand>(*training.get_subcommand("draft")));
}

const CustomCommand* CustomCommands::Selected() const {
  const auto found =
      std::ranges::find_if(commands_, [](const auto& command) { return command->Selected(); });
  return found != commands_.end() ? found->get() : nullptr;
}

}  // namespace naim::cli
