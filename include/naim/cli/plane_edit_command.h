#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

#include "naim/cli/custom_command.h"
#include "naim/client/plane_editor.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "planes edit": changes the desired state of a plane in an editor. It sends
// only the changed fields, and only if the controller accepts them in a check.
class PlaneEditCommand final : public CustomCommand {
 public:
  explicit PlaneEditCommand(CLI::App& module);

  bool Selected() const override;
  ExitCode Run(const CommandContext& context) const override;

 private:
  // Opens the draft in the configured editor.
  static void OpenEditor(const std::filesystem::path& file);
  // Throws ClientRequestError for a file without a JSON object.
  static nlohmann::json Read(const std::filesystem::path& file);
  // Writes the errors and the warnings.
  static void Show(const CommandContext& context, const client::PlaneCheck& check);
  // `state` is the plane before the change.
  ExitCode Save(const CommandContext& context, const client::PlaneEditor& editor,
                const client::PlaneState& state, const nlohmann::json& patch) const;

  CLI::App* command_;
  std::string plane_;
  std::optional<std::string> file_;
  bool restart_ = false;
  bool detach_data_ = false;
};

}  // namespace naim::cli
