#include "naim/cli/chat_command.h"

#include <CLI/CLI.hpp>
#include <istream>
#include <ostream>

#include "naim/cli/chat_answer.h"
#include "naim/cli/interrupt.h"

namespace naim::cli {

using nlohmann::json;

ChatCommand::ChatCommand(CLI::App& module)
    : command_(module.add_subcommand("ask", "Ask the model of a plane, or start a conversation")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("plane", plane_, "The name of the plane")->required();
  command_->add_option("text", text_,
                       "The question. Without it, each line of the input is a question");
  command_->add_option("--model", model_, "One model of a plane with more than one model");
  command_->footer("Operation: chat.stream");
}

bool ChatCommand::Selected() const { return command_->parsed(); }

ExitCode ChatCommand::Run(const CommandContext& context) const {
  json messages = json::array();
  if (text_) {
    const auto code = Ask(context, *text_, messages);
    return code == ExitCode::kDone && Interrupt::Requested() ? ExitCode::kNoAnswer : code;
  }
  auto code = ExitCode::kDone;
  std::string line;
  while (code == ExitCode::kDone && context.error << "> " << std::flush &&
         std::getline(context.in, line)) {
    if (!line.empty()) {
      code = Ask(context, line, messages);
    }
  }
  return code;
}

ExitCode ChatCommand::Ask(const CommandContext& context, const std::string& question,
                          json& messages) const {
  messages.push_back({{"role", "user"}, {"content", question}});
  json body{{"messages", messages}};
  if (model_) {
    body["model"] = *model_;
  }
  const Interrupt interrupt;
  ChatAnswer answer(context.json, context.out);
  const auto response = context.client.Stream(
      {.operation = "chat.stream",
       .arguments = {{"id", plane_}},
       .body = body,
       .subject_id = context.subject},
      answer);
  if (!Interrupt::Requested() && (!response.Succeeded() || !response.body.empty())) {
    return context.answer.Write(response);
  }
  if (!context.json) {
    context.out << std::endl;
  }
  if (!answer.Error().empty()) {
    context.error << "error: " << answer.Error() << "\n";
    return ExitCode::kRefused;
  }
  messages.push_back({{"role", "assistant"}, {"content", answer.Text()}});
  return ExitCode::kDone;
}

}  // namespace naim::cli
