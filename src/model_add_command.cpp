#include "naim/cli/model_add_command.h"

#include <CLI/CLI.hpp>
#include <format>
#include <ostream>
#include <sstream>

#include "naim/cli/terminal_text.h"
#include "naim/client/client_request_error.h"

namespace naim::cli {

using client::ClientRequestError;
using nlohmann::json;

ModelAddCommand::ModelAddCommand(CLI::App& module)
    : command_(module.add_subcommand("add", "Import a model from Hugging Face")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("repository", repository_, "The repository, owner/name")->required();
  command_->add_option("--revision", revision_, "A branch, a tag or a commit. Default: main");
  auto* quantization = command_->add_option(
      "--quantization", quantization_, "Import only the GGUF files with this quantization");
  command_->add_flag("--all", all_, "Import all files of a repository with GGUF files")
      ->excludes(quantization);
  command_->add_option("--node", node_, "The node for the files. Default: the storage node");
  command_->add_option("--folder", folder_, "The folder in the model directory");
  command_->add_option("--model-id", model_id_, "The id in the model library");
  command_->footer("Operations: models.inspect, models.download");
}

bool ModelAddCommand::Selected() const { return command_->parsed(); }

ExitCode ModelAddCommand::Run(const CommandContext& context) const {
  const auto inspection = context.client.Call(
      {.operation = "models.inspect",
       .body = json{{"source_repo", repository_}, {"source_revision", revision_}}});
  if (!inspection.Succeeded()) {
    return context.answer.Write(inspection);
  }
  const auto repository = inspection.Json();
  if (!repository.value("found", false)) {
    throw ClientRequestError("Hugging Face has no such public repository or revision.");
  }
  if (repository.value("gated", json(false)) != false) {
    context.error << "The repository is gated. The import needs accepted terms and the saved "
                     "Hugging Face token.\n";
  }
  return context.answer.Write(
      context.client.Call({.operation = "models.download", .body = Download(repository)}));
}

json ModelAddCommand::Download(const json& repository) const {
  const auto name = repository_.substr(repository_.find('/') + 1);
  const auto variants = repository.value("variants", json::array());
  json body;
  if (!quantization_ && (all_ || variants.empty())) {
    body = {{"source_type", "huggingface_repo"},
            {"source_repo", repository_},
            {"source_revision", revision_},
            {"format", "model-directory"},
            {"model_id", model_id_.value_or(name)},
            {"target_subdir", folder_.value_or(repository_)}};
  } else {
    const auto variant = Variant(variants);
    const auto quantization = variant.at("quantization").get<std::string>();
    body = {{"source_urls", json::array()},
            {"format", "gguf"},
            {"model_id", model_id_.value_or(name + "-" + quantization)},
            {"target_subdir", folder_.value_or(repository_ + "/" + quantization)}};
    for (const auto& file : variant.at("files")) {
      body["source_urls"].push_back(FileUrl(file.get<std::string>()));
    }
  }
  if (node_) {
    body["target_node_name"] = *node_;
  }
  return body;
}

json ModelAddCommand::Variant(const json& variants) const {
  json selected;
  std::string known;
  for (const auto& variant : variants) {
    const auto quantization = variant.at("quantization").get<std::string>();
    known += " " + TerminalText::Line(quantization);
    if (quantization_ && CLI::detail::to_lower(quantization) ==
                             CLI::detail::to_lower(*quantization_)) {
      if (!selected.is_null()) {
        throw ClientRequestError(
            "The repository has more than one model with this quantization. Use models download "
            "with --source-urls.");
      }
      selected = variant;
    }
  }
  if (selected.is_null()) {
    throw ClientRequestError(
        known.empty() ? "The repository has no GGUF files. Do not use --quantization."
                      : "Use --quantization with one of:" + known + ". Or use --all.");
  }
  return selected;
}

std::string ModelAddCommand::FileUrl(const std::string& file) const {
  auto url = "https://huggingface.co/" + repository_ + "/resolve/" + Encode(revision_);
  std::istringstream parts(file);
  for (std::string part; std::getline(parts, part, '/');) {
    url += "/" + Encode(part);
  }
  return url;
}

std::string ModelAddCommand::Encode(const std::string& text) {
  std::string encoded;
  for (const unsigned char letter : text) {
    const bool plain = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
                       (letter >= '0' && letter <= '9') ||
                       std::string_view("-_.~!'()*").contains(static_cast<char>(letter));
    encoded += plain ? std::string(1, static_cast<char>(letter)) : std::format("%{:02X}", letter);
  }
  return encoded;
}

}  // namespace naim::cli
