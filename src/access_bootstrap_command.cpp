#include "naim/cli/access_bootstrap_command.h"

#include <CLI/CLI.hpp>
#include <fstream>
#include <string>

#include "naim/client/client_request_error.h"
#include "naim/control/auth/first_administrator.h"
#include "naim/state/sqlite_store.h"

namespace naim::cli {

AccessBootstrapCommand::AccessBootstrapCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "bootstrap",
          "Make the first administrator of the control node on this computer, with an SSH key")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("username", username_, "The name of the administrator")->required();
  command_->add_option("--ssh-key", ssh_key_, "The file of the public key (.pub)")->required();
  command_->add_option("--db", db_path_, "The database of the control node")
      ->required()
      ->check(CLI::ExistingFile);
}

bool AccessBootstrapCommand::Selected() const { return command_->parsed(); }

LocalResult AccessBootstrapCommand::Run(const GlobalOptions&) const {
  std::ifstream file(ssh_key_);
  std::string key;
  std::getline(file, key);
  if (key.empty() || key.starts_with("-----BEGIN")) {
    throw client::ClientRequestError("The file " + ssh_key_ + " has no public SSH key.");
  }
  ControllerStore store(db_path_);
  store.Initialize();
  const auto fingerprint = controller::FirstAdministrator(store).Create(username_, key);
  const auto next_step = "naim-cli login " + username_;
  return {.answer = {{"administrator", username_},
                     {"ssh_key", fingerprint},
                     {"next_step", next_step}},
          .text = "administrator=" + username_ + "\nssh_key=" + fingerprint +
                  "\nnext_step=" + next_step + "\n"};
}

}  // namespace naim::cli
