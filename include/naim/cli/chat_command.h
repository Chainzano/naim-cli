#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

#include "naim/cli/custom_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "chat ask": one question, or a conversation if there is no text. Ctrl+C
// stops an answer.
class ChatCommand final : public CustomCommand {
 public:
  explicit ChatCommand(CLI::App& module);

  bool Selected() const override;
  ExitCode Run(const CommandContext& context) const override;

 private:
  // Adds the question and the answer to the messages.
  ExitCode Ask(const CommandContext& context, const std::string& question,
               nlohmann::json& messages) const;

  CLI::App* command_;
  std::string plane_;
  std::optional<std::string> text_;
  std::optional<std::string> model_;
  std::optional<std::string> language_;
};

}  // namespace naim::cli
