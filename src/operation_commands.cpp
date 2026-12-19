#include "naim/cli/operation_commands.h"

#include <CLI/CLI.hpp>
#include <sstream>

#include "naim/client/client_request_error.h"
#include "naim/operations/operation_registry.h"

namespace naim::cli {

OperationCommands::OperationCommands(CLI::App& app) {
  for (const auto& operation : operations::OperationRegistry::All()) {
    auto* command = &app;
    std::istringstream words(operation.name);
    std::string path;
    for (std::string word; std::getline(words, word, '.');) {
      path += (path.empty() ? "" : ".") + word;
      command = &Word(*command, word, path);
    }
    command->description(operation.description);
    command->require_subcommand(0, 1);
    command->footer("Operation: " + operation.name);
    commands_.emplace_back(operation, *command);
  }
}

std::optional<OperationCall> OperationCommands::Call(std::istream& input) const {
  const OperationCommand* selected = nullptr;
  for (const auto& command : commands_) {
    if (command.Selected()) {
      selected = &command;
    } else if (command.HasValue()) {
      // The parser gives the second value of "models jobs delete" to "models
      // jobs".
      throw client::ClientRequestError(
          "The command line has too many arguments, or an option of another command.");
    }
  }
  return selected != nullptr
             ? std::optional(OperationCall{selected->operation(), selected->Arguments(input)})
             : std::nullopt;
}

CLI::App& OperationCommands::Word(CLI::App& parent, const std::string& word,
                                  const std::string& path) {
  if (auto* found = parent.get_subcommand_no_throw(word)) {
    return *found;
  }
  auto* command = parent.add_subcommand(word, "The operations " + path + ".*");
  command->require_subcommand(1);
  // Without this, "planes start list" is the command "planes list".
  command->subcommand_fallthrough(false);
  // "access" and "campus" are not plurals.
  if (path == word && word.ends_with('s') && !word.ends_with("ss") && !word.ends_with("us")) {
    command->alias(word.substr(0, word.size() - 1));
  }
  return *command;
}

}  // namespace naim::cli
