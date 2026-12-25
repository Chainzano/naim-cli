#include "naim/cli/plane_edit_command.h"

#include <CLI/CLI.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <ostream>

#include "naim/cli/child_process.h"
#include "naim/cli/private_file.h"
#include "naim/cli/terminal_text.h"
#include "naim/client/client_refused_error.h"
#include "naim/client/client_request_error.h"

namespace naim::cli {

using client::ClientRefusedError;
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
  const client::PlaneEditor editor(context.client);
  client::PlaneState state;
  try {
    state = editor.Load(plane_);
  } catch (const ClientRefusedError& refusal) {
    return context.answer.Write(refusal.Response());
  }
  std::optional<PrivateDirectory> draft;
  if (!file_) {
    draft.emplace(std::filesystem::temp_directory_path());
    PrivateFile::Create(draft->Path() / "plane.json", state.desired_state.dump(2) + "\n");
  }
  const auto file = file_ ? std::filesystem::path(*file_) : draft->Path() / "plane.json";
  const auto recover = [&] {
    if (draft) {
      draft->Keep();
    }
    const auto name = file.u8string();
    context.error << "Your text is in " << std::string(name.begin(), name.end()) << ".\n";
  };
  auto code = ExitCode::kDone;
  try {
    if (!file_) {
      OpenEditor(file);
    }
    const auto patch = client::PlaneEditor::Patch(state, Read(file));
    if (patch.empty()) {
      context.error << "There is no change.\n";
    } else {
      code = Save(context, editor, state, patch);
    }
  } catch (const std::exception&) {
    recover();
    throw;
  }
  if (code != ExitCode::kDone) {
    recover();
  }
  return code;
}

void PlaneEditCommand::OpenEditor(const std::filesystem::path& file) {
#ifdef _WIN32
  std::string editor = "notepad.exe";
#else
  std::string editor = "vi";
#endif
  for (const char* variable : {"VISUAL", "EDITOR"}) {
    const char* value = std::getenv(variable);
    if (value != nullptr && *value != '\0') {
      editor = value;
      break;
    }
  }
  // The variable can have options, for example "code --wait".
  if (ChildProcess::RunEditor(editor, file) != 0) {
    throw ClientRequestError("The editor stopped with an error.");
  }
}

json PlaneEditCommand::Read(const std::filesystem::path& file) {
  std::ifstream stream(file);
  auto state = json::parse(stream, nullptr, false);
  if (!state.is_object()) {
    throw ClientRequestError("The file with the desired state has no JSON object.");
  }
  return state;
}

void PlaneEditCommand::Show(const CommandContext& context, const client::PlaneCheck& check) {
  for (const auto& error : check.errors) {
    context.error << "error: " << TerminalText::Line(error) << "\n";
  }
  for (const auto& warning : check.warnings) {
    context.error << "warning: " << TerminalText::Line(warning) << "\n";
  }
}

ExitCode PlaneEditCommand::Save(const CommandContext& context, const client::PlaneEditor& editor,
                                const client::PlaneState& state, const json& patch) const {
  try {
    const auto check = editor.Check(state, patch);
    Show(context, check);
    if (!check.Permits(detach_data_)) {
      if (check.valid) {
        context.error << "Nothing is saved. To save the change, use --detach-data.\n";
      }
      return ExitCode::kRefused;
    }
    const auto result = editor.Save(state, patch);
    if (!result.saved) {
      context.error << "error: The plane changed while you edited it. Nothing is saved.\n";
      return ExitCode::kRefused;
    }
    if (result.restart_required && restart_) {
      context.error << "The change is saved.\n";
      return context.answer.Write(editor.Restart(plane_));
    }
    if (result.restart_required) {
      context.error << "The change applies after a restart: naim-cli planes restart " << plane_
                    << "\n";
    }
    return context.answer.Write(result.answer);
  } catch (const ClientRefusedError& refusal) {
    return context.answer.Write(refusal.Response());
  }
}

}  // namespace naim::cli
