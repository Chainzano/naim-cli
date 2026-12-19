#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

#include "naim/cli/custom_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "models add": imports a Hugging Face repository, or only the GGUF files of
// one quantization. The names of the model and of its folder are the same as
// in the Web UI.
class ModelAddCommand final : public CustomCommand {
 public:
  explicit ModelAddCommand(CLI::App& module);

  bool Selected() const override;
  ExitCode Run(const CommandContext& context) const override;

 private:
  // The body of models.download. Throws ClientRequestError if the repository
  // does not have the selected files.
  nlohmann::json Download(const nlohmann::json& repository) const;
  // The files of --quantization.
  nlohmann::json Variant(const nlohmann::json& variants) const;
  std::string FileUrl(const std::string& file) const;
  // The same letters as the Web UI (encodeURIComponent): the controller takes
  // the name of the file from the address without a change.
  static std::string Encode(const std::string& text);

  CLI::App* command_;
  std::string repository_;
  std::string revision_ = "main";
  std::optional<std::string> quantization_;
  bool all_ = false;
  std::optional<std::string> node_;
  std::optional<std::string> folder_;
  std::optional<std::string> model_id_;
};

}  // namespace naim::cli
