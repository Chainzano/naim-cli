#include "naim/cli/plane_edit_command.h"

#include <unistd.h>

#include <CLI/CLI.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string_view>

#include "naim/cli/child_process.h"
#include "naim/cli/merge_patch.h"
#include "naim/cli/terminal_text.h"
#include "naim/client/client_request_error.h"
#include "naim/client/client_transport_error.h"

namespace naim::cli {

using client::ClientRequestError;
using nlohmann::json;

PlaneEditCommand::PlaneEditCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "edit", "Change the desired state of a plane in $VISUAL or $EDITOR")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("plane", plane_, "The name of the plane")->required();
  command_->add_option("--file", file_,
                       "Take the changed desired state from this file, without an editor");
  command_->add_flag("--restart", restart_,
                     "Restart the plane if this is necessary to apply the change");
  command_->add_flag("--detach-data", detach_data_,
                     "Save a change after which a service does not use its stored data");
  command_->footer("Operations: planes.get, planes.validate, planes.update, planes.restart");
}

bool PlaneEditCommand::Selected() const { return command_->parsed(); }

ExitCode PlaneEditCommand::Run(const CommandContext& context) const {
  const auto stored =
      context.client.Call({.operation = "planes.get", .arguments = {{"id", plane_}}});
  if (!stored.Succeeded()) {
    return context.answer.Write(stored);
  }
  const auto state = stored.Json().value("desired_state_v2", json());
  const auto generation = stored.Json().value("desired_generation", json());
  if (!state.is_object() || !generation.is_number_integer()) {
    throw client::ClientTransportError("The controller gave no desired state of the plane.");
  }
  const auto file = file_ ? *file_ : MakeDraft(state);
  auto code = ExitCode::kDone;
  try {
    if (!file_) {
      OpenEditor(file);
    }
    const auto patch = Patch(state, Read(file));
    if (patch.empty()) {
      context.error << "There is no change.\n";
    } else {
      code = Save(context, generation.get<int>(), state, patch);
    }
  } catch (const std::exception&) {
    context.error << "Your text is in " << file << ".\n";
    throw;
  }
  if (code != ExitCode::kDone) {
    context.error << "Your text is in " << file << ".\n";
  } else if (!file_) {
    std::filesystem::remove(file);
  }
  return code;
}

std::string PlaneEditCommand::MakeDraft(const json& state) {
  constexpr std::string_view kEnding = ".json";
  auto name = (std::filesystem::temp_directory_path() / "naim-plane-XXXXXX").string();
  name += kEnding;
  const int created = mkstemps(name.data(), static_cast<int>(kEnding.size()));
  if (created < 0) {
    throw ClientRequestError("Cannot make a temporary file.");
  }
  close(created);
  std::ofstream file(name);
  if (!(file << state.dump(2) << std::endl)) {
    throw ClientRequestError("Cannot write a temporary file.");
  }
  return name;
}

void PlaneEditCommand::OpenEditor(const std::string& file) {
  std::string editor = "vi";
  for (const char* variable : {"VISUAL", "EDITOR"}) {
    const char* value = std::getenv(variable);
    if (value != nullptr && *value != '\0') {
      editor = value;
      break;
    }
  }
  // The variable can have options, for example "code --wait".
  const auto command = editor + " \"$1\"";
  if (ChildProcess::Run({"sh", "-c", command, "sh", file}) != 0) {
    throw ClientRequestError("The editor stopped with an error.");
  }
}

json PlaneEditCommand::Read(const std::string& file) {
  std::ifstream stream(file);
  auto state = json::parse(stream, nullptr, false);
  if (!state.is_object()) {
    throw ClientRequestError("The file with the desired state has no JSON object.");
  }
  return state;
}

json PlaneEditCommand::Patch(const json& state, const json& changed) {
  auto patch = MergePatch::Build(state, changed);
  auto result = state;
  result.merge_patch(patch);
  if (result != changed) {
    throw ClientRequestError("A field cannot change to null. Remove the field.");
  }
  return patch;
}

bool PlaneEditCommand::Accepted(const CommandContext& context, const json& check) const {
  for (const auto& error : check.value("errors", json::array())) {
    context.error << "error: "
                  << TerminalText::Line(error.is_string() ? error.get<std::string>()
                                                          : error.dump())
                  << "\n";
  }
  bool detaches_data = false;
  for (const auto& warning : check.value("warnings", json::array())) {
    detaches_data = detaches_data || warning.value("detaches_data", false);
    context.error << "warning: " << TerminalText::Line(warning.value("message", "")) << "\n";
  }
  if (!check.value("valid", false)) {
    return false;
  }
  if (detaches_data && !detach_data_) {
    context.error << "Nothing is saved. To save the change, use --detach-data.\n";
    return false;
  }
  return true;
}

ExitCode PlaneEditCommand::Save(const CommandContext& context, int generation,
                                const json& state, const json& patch) const {
  const auto check = context.client.Call(
      {.operation = "planes.validate", .body = json{{"plane_name", plane_}, {"patch", patch}}});
  if (!check.Succeeded()) {
    return context.answer.Write(check);
  }
  if (!Accepted(context, check.Json())) {
    return ExitCode::kRefused;
  }
  // A patch replaces a complete list, so it can remove the change of another
  // user. A change of only the selected Skills keeps the generation.
  const auto current =
      context.client.Call({.operation = "planes.get", .arguments = {{"id", plane_}}});
  if (!current.Succeeded()) {
    return context.answer.Write(current);
  }
  if (current.Json().value("desired_state_v2", json()) != state) {
    context.error << "error: The plane changed while you edited it. Nothing is saved.\n";
    return ExitCode::kRefused;
  }
  const auto saved =
      context.client.Call({.operation = "planes.update",
                           .arguments = {{"id", plane_}},
                           .body = json{{"patch", patch}, {"expected_generation", generation}}});
  const bool needs_restart =
      saved.Succeeded() && saved.Json().value("restart_required", false);
  if (needs_restart && restart_) {
    context.error << "The change is saved.\n";
    return context.answer.Write(
        context.client.Call({.operation = "planes.restart", .arguments = {{"id", plane_}}}));
  }
  if (needs_restart) {
    context.error << "The change applies after a restart: naim-cli planes restart " << plane_
                  << "\n";
  }
  return context.answer.Write(saved);
}

}  // namespace naim::cli
