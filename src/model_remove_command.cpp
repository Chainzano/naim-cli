#include "naim/cli/model_remove_command.h"

#include <CLI/CLI.hpp>
#include <chrono>
#include <ostream>
#include <thread>

#include "naim/client/client_transport_error.h"

namespace naim::cli {

using client::ClientTransportError;
using nlohmann::json;

ModelRemoveCommand::ModelRemoveCommand(CLI::App& module)
    : command_(module.add_subcommand("remove", "Delete a model and wait for the end")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("model", model_id_, "The id of the model from models list")->required();
  command_->footer("Operations: models.delete, models.jobs, models.deletion.status");
}

bool ModelRemoveCommand::Selected() const { return command_->parsed(); }

ExitCode ModelRemoveCommand::Run(const CommandContext& context) const {
  const auto response =
      context.client.Call({.operation = "models.delete", .body = json{{"model_id", model_id_}}});
  if (!response.Succeeded()) {
    return context.answer.Write(response);
  }
  const auto started = response.Json();
  if (!started.contains("job") && !(started.contains("plan_id") && started.contains("run_id"))) {
    throw ClientTransportError("The controller gave a wrong answer to the deletion.");
  }
  context.error << "The deletion started." << std::endl;
  return Follow(context, started);
}

ExitCode ModelRemoveCommand::Follow(const CommandContext& context, const json& started) {
  constexpr int kMostFailures = 10;
  const bool has_job = started.contains("job");
  client::ClientRequest question{.operation = "models.jobs"};
  if (!has_job) {
    question = {.operation = "models.deletion.status",
                .body = json{{"plan_id", started.at("plan_id")}, {"run_id", started.at("run_id")}}};
  }
  for (int failures = 0; failures < kMostFailures;) {
    client::ClientResponse answer;
    try {
      answer = context.client.Call(question);
    } catch (const ClientTransportError&) {
      // The controller can restart. The status stays 0.
    }
    if (answer.Succeeded()) {
      failures = 0;
      const auto deletion =
          has_job ? Job(answer.Json(), started.at("job").at("id")) : std::optional(answer.Json());
      if (!deletion) {
        throw ClientTransportError("The controller does not know the deletion now.");
      }
      const auto state = deletion->value(has_job ? "status" : "state", "");
      if (state != "queued" && state != "running" && state != "issuing") {
        answer.body = deletion->dump();
        const auto code = context.answer.Write(answer);
        return code == ExitCode::kDone && state != "completed" ? ExitCode::kRefused : code;
      }
    } else if (answer.status >= 400 && answer.status < 500) {
      return context.answer.Write(answer);
    } else {
      ++failures;
    }
    std::this_thread::sleep_for(std::chrono::seconds{1});
  }
  throw ClientTransportError("The controller does not answer. The deletion can continue.");
}

std::optional<json> ModelRemoveCommand::Job(const json& answer, const json& id) {
  for (const auto& job : answer.value("jobs", json::array())) {
    if (job.at("id") == id) {
      return std::optional<json>(std::in_place, job);
    }
  }
  return std::nullopt;
}

}  // namespace naim::cli
