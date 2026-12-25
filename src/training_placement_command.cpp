#include "naim/cli/training_placement_command.h"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <iterator>
#include <nlohmann/json.hpp>
#include <ranges>
#include <set>
#include <string_view>
#include <utility>

#include "naim/cli/permitted_values.h"
#include "naim/client/client_request_error.h"

namespace naim::cli {

using client::ClientRequestError;
using nlohmann::json;

namespace {

json GroupPlacement(const std::string& mode, const std::vector<std::string>& workers) {
  auto members = json::array();
  std::set<std::string> nodes;
  std::size_t device_count = 0;
  for (const auto& worker : workers) {
    const auto equals = worker.find('=');
    if (equals == 0 || equals == std::string::npos || equals + 1 == worker.size()) {
      throw ClientRequestError("Use --worker NODE=GPU[,GPU] for each node.");
    }
    const auto node = worker.substr(0, equals);
    if (!nodes.insert(node).second) {
      throw ClientRequestError("Specify each worker node once and list its GPUs together.");
    }
    std::vector<std::string> devices;
    std::set<std::string> seen;
    for (const auto id : std::views::split(std::string_view(worker).substr(equals + 1), ',')) {
      auto device = std::string(id.begin(), id.end());
      if (device.empty() || !seen.insert(device).second) {
        throw ClientRequestError("Select distinct, nonempty GPU IDs on each worker.");
      }
      devices.push_back(std::move(device));
    }
    device_count += devices.size();
    members.push_back({{"node_name", node}, {"gpu_ids", std::move(devices)}});
  }
  if (device_count < 2) {
    throw ClientRequestError("Select at least two GPUs for a training group.");
  }
  return {{"mode", mode}, {"workers", std::move(members)}};
}

}  // namespace

TrainingPlacementCommand::TrainingPlacementCommand(CLI::App& draft)
    : command_(draft.add_subcommand("place", "Select the execution nodes of a graph block")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("draft", draft_, "The training draft ID")->required();
  command_->add_option("block", block_, "The graph block ID")->required();
  auto* node = command_->add_option("--node", node_, "The primary execution node");
  auto* gpu = command_->add_option("--gpu", gpus_,
                                   "A GPU on the primary node. Repeat for local multi-GPU training")
                  ->expected(1)
                  ->take_all();
  auto* peer = command_->add_option("--peer", peer_, "A second execution node for text LoRA");
  auto* peer_gpu = command_->add_option("--peer-gpu", peer_gpu_,
                                        "The GPU on the second node. Default: 0");
  auto* solo = command_->add_flag("--solo", solo_, "Remove the second node for paired LoRA")
                   ->excludes(peer)
                   ->excludes(peer_gpu);
  auto* mode = command_->add_option(
      "--mode", mode_, "Training group mode. Use joint or independent")
                   ->check(PermittedValues({"joint", "independent"}));
  auto* workers = command_->add_option(
      "--worker", workers_, "A training worker as NODE=GPU[,GPU]. Repeat for more nodes")
                      ->expected(1)
                      ->take_all()
                      ->needs(mode);
  auto* clear_group = command_->add_flag(
      "--clear-group", clear_group_, "Remove the group and keep the primary node");
  mode->needs(workers);
  for (auto* option : {node, gpu, peer, peer_gpu, solo, clear_group}) {
    mode->excludes(option);
  }
  command_->footer("Operations: training.draft.read, training.draft.update");
}

bool TrainingPlacementCommand::Selected() const { return command_->parsed(); }

ExitCode TrainingPlacementCommand::Run(const CommandContext& context) const {
  if (!node_ && gpus_.empty() && !peer_ && !peer_gpu_ && !solo_ && !mode_ && !clear_group_) {
    throw ClientRequestError("Select an option that changes the placement.");
  }
  if ((node_ && node_->empty()) || (peer_ && peer_->empty()) ||
      (peer_gpu_ && peer_gpu_->empty()) || std::ranges::contains(gpus_, std::string{})) {
    throw ClientRequestError("Node names and GPU IDs must have a value. Use --solo to remove a peer.");
  }
  auto sorted_gpus = gpus_;
  std::ranges::sort(sorted_gpus);
  if (std::ranges::adjacent_find(sorted_gpus) != sorted_gpus.end()) {
    throw ClientRequestError("Select each primary GPU once.");
  }

  const auto group = mode_ ? GroupPlacement(*mode_, workers_) : json();
  const auto read = context.client.Call({.operation = "training.draft.read",
                                         .arguments = {{"id", draft_}},
                                         .subject_id = context.subject});
  if (!read.Succeeded()) {
    return context.answer.Write(read);
  }
  auto draft = read.Json().at("draft");
  auto& graph = draft.at("graph");
  auto& blocks = graph.at("nodes").get_ref<json::array_t&>();
  const auto same_block = [this](const json& candidate) {
    return candidate.at("id") == block_;
  };
  auto block = std::ranges::find_if(blocks, same_block);
  if (block == blocks.end() ||
      std::find_if(std::next(block), blocks.end(), same_block) != blocks.end()) {
    throw ClientRequestError("The draft must have one graph block with this ID.");
  }

  const auto original_settings = block->value("settings", json::object());
  if (!original_settings.is_object()) {
    throw ClientRequestError("The graph block settings must be an object.");
  }
  auto settings = original_settings;
  if (!group.is_null()) {
    const auto type = block->at("type").get<std::string>();
    if (type != "train" && !type.starts_with("runtime.")) {
      throw ClientRequestError("Select a training block for a training group.");
    }
    const auto& primary = group.at("workers").front();
    settings["node_name"] = primary.at("node_name");
    settings["gpu_ids"] = primary.at("gpu_ids");
    settings.erase("lora_peer_node");
    settings.erase("lora_peer_gpu");
    settings["training_placement"] = group;
  } else {
    UpdateSingleNode(settings, block->at("type"));
  }

  if (settings == original_settings) {
    return context.answer.Write(read);
  }
  (*block)["settings"] = std::move(settings);
  return context.answer.Write(
      context.client.Call({.operation = "training.draft.update",
                           .arguments = {{"id", draft_}},
                           .body = json{{"revision", draft.at("revision")}, {"graph", graph}},
                           .subject_id = context.subject}));
}

void TrainingPlacementCommand::UpdateSingleNode(json& settings, const std::string& type) const {
  if (clear_group_) {
    settings.erase("training_placement");
  } else if (settings.contains("training_placement")) {
    throw ClientRequestError("Change the group with --mode and --worker, or use --clear-group.");
  }
  const auto old_node = settings.value("node_name", std::string{});
  const auto node = node_.value_or(old_node);
  const auto old_peer = settings.value("lora_peer_node", std::string{});
  const auto peer = solo_ ? std::string{} : peer_.value_or(old_peer);
  if (node.empty()) {
    throw ClientRequestError("Select the primary execution node with --node.");
  }
  if (peer_gpu_ && peer.empty()) {
    throw ClientRequestError("Select a second execution node with --peer before setting its GPU.");
  }
  if (!peer.empty()) {
    if (type != "train" ||
        settings.value("method", std::string("sft_lora")) != "sft_lora") {
      throw ClientRequestError("A second node is available for text LoRA training blocks.");
    }
    if (peer == node) {
      throw ClientRequestError("Select a second node different from the primary node.");
    }
  }

  settings["node_name"] = node;
  if (!gpus_.empty()) {
    settings["gpu_ids"] = gpus_;
  } else if (node != old_node) {
    settings.erase("gpu_ids");
  }
  if (!peer.empty()) {
    const auto selected_gpus = settings.value("gpu_ids", json::array());
    if (!selected_gpus.is_array() || selected_gpus.size() != 1 ||
        !selected_gpus.front().is_string() || selected_gpus.front() == "") {
      throw ClientRequestError("Select exactly one primary GPU with --gpu for two-node LoRA.");
    }
    settings["lora_peer_node"] = peer;
    if (peer_gpu_ || peer != old_peer) {
      settings["lora_peer_gpu"] = peer_gpu_.value_or("0");
    }
  } else if (solo_) {
    settings.erase("lora_peer_node");
    settings.erase("lora_peer_gpu");
  }
}

}  // namespace naim::cli
