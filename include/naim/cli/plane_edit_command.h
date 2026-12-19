#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

#include "naim/cli/custom_command.h"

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
  // The name of a new file that only the user can read.
  static std::string MakeDraft(const nlohmann::json& state);
  static void OpenEditor(const std::string& file);
  // Throws ClientRequestError for a file without a JSON object.
  static nlohmann::json Read(const std::string& file);
  // Throws ClientRequestError if a merge patch cannot make this change.
  static nlohmann::json Patch(const nlohmann::json& state, const nlohmann::json& changed);
  // Shows the errors and warnings of planes.validate. False if the change must
  // not be saved.
  bool Accepted(const CommandContext& context, const nlohmann::json& check) const;
  // `generation` and `state` are the plane before the change.
  ExitCode Save(const CommandContext& context, int generation,
                const nlohmann::json& state, const nlohmann::json& patch) const;

  CLI::App* command_;
  std::string plane_;
  std::optional<std::string> file_;
  bool restart_ = false;
  bool detach_data_ = false;
};

}  // namespace naim::cli
