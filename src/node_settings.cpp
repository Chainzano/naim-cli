#include "naim/cli/node_settings.h"

#include <CLI/CLI.hpp>
#include <filesystem>
#include <fstream>

#include "naim/client/client_request_error.h"
#include "naim/core/platform_compat.h"

namespace naim::cli {

void NodeSettings::AddTo(CLI::App& command) {
  command.add_option("--config", config_, "The configuration file of the node")
      ->envname("NAIM_NODE_CONFIG_PATH");
  command.add_option("--node", node_, "The name of the node");
  command.add_option("--storage-root", storage_root_, "The folder for the disks of planes");
  command.add_option("--runtime-root", runtime_root_, "The folder for the files of a running plane");
  command.add_option("--state-root", state_root_, "The folder for the state of the node");
}

void NodeSettings::AddConnectionTo(CLI::App& command) {
  command.add_option("--host-private-key", host_private_key_, "The file with the key of the node");
  command.add_option("--controller-fingerprint", controller_fingerprint_,
                     "The fingerprint of the key of the control node");
  command.add_option("--onboarding-key-file", onboarding_key_file_,
                     "The file with the key for the first connection");
}

hostd::NaimNodeConfig NodeSettings::Resolve(const GlobalOptions& options) const {
  const auto self = platform::ExecutablePath();
  if (self.empty()) {
    throw client::ClientRequestError("Cannot find the path of naim-cli.");
  }
  auto config = hostd::NodeConfigLoader().Load(config_, self.c_str());
  config.node_name = node_.value_or(config.node_name);
  if (config.node_name.empty()) {
    throw client::ClientRequestError("The node has no name. Use --node or --config.");
  }
  config.controller_url = options.controller.value_or(config.controller_url);
  config.storage_root = storage_root_.value_or(config.storage_root);
  config.state_root = state_root_.value_or(config.state_root);
  config.runtime_root = runtime_root_ ? runtime_root_ : config.runtime_root;
  config.host_private_key = host_private_key_ ? host_private_key_ : config.host_private_key;
  config.controller_fingerprint =
      controller_fingerprint_ ? controller_fingerprint_ : config.controller_fingerprint;
  config.onboarding_key_file =
      onboarding_key_file_ ? onboarding_key_file_ : config.onboarding_key_file;
  // The node deletes the file after the first connection.
  if (config.onboarding_key_file && !std::filesystem::exists(*config.onboarding_key_file)) {
    config.onboarding_key_file.reset();
  }
  if (config.onboarding_key_file) {
    std::ifstream file(*config.onboarding_key_file);
    std::string key;
    if (!(file >> key)) {
      throw client::ClientRequestError("The file " + *config.onboarding_key_file + " has no key.");
    }
    config.onboarding_key = key;
  }
  return config;
}

launcher::GeneratedConfig NodeSettings::InstalledConfig() const {
  if (!config_ || !std::filesystem::exists(*config_)) {
    throw client::ClientRequestError("This role needs the configuration file of the node: --config.");
  }
  const launcher::InstallLayoutResolver layout;
  return launcher::GeneratedConfigLoader(layout).Load(*config_);
}

}  // namespace naim::cli
