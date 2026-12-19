#include "naim/cli/model_remove_command.h"

#include <CLI/CLI.hpp>
#include <ostream>

#include "naim/client/client_refused_error.h"
#include "naim/client/model_deletion.h"

namespace naim::cli {

ModelRemoveCommand::ModelRemoveCommand(CLI::App& module)
    : command_(module.add_subcommand("remove", "Delete a model and wait for the end")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("model", model_id_, "The id of the model from models list")->required();
  command_->footer("Operations: models.delete, models.jobs, models.deletion.status");
}

bool ModelRemoveCommand::Selected() const { return command_->parsed(); }

ExitCode ModelRemoveCommand::Run(const CommandContext& context) const {
  try {
    const client::ModelDeletion deletion(context.client, model_id_);
    context.error << "The deletion started." << std::endl;
    const auto result = deletion.Wait();
    context.answer.Write(result.deletion);
    return result.completed ? ExitCode::kDone : ExitCode::kRefused;
  } catch (const client::ClientRefusedError& refusal) {
    return context.answer.Write(refusal.Response());
  }
}

}  // namespace naim::cli
