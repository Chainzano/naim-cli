#include "naim/cli/access_key_command.h"

#include <CLI/CLI.hpp>
#include <stdexcept>
#include <utility>

#include "naim/client/client_request_error.h"
#include "naim/control/infra/controller_time_support.h"
#include "naim/state/sqlite_store.h"

namespace naim::cli {
namespace {

constexpr int kShortestLifetimeSeconds = 60;
constexpr int kLongestLifetimeSeconds = 2 * 60 * 60;

}  // namespace

AccessKeyCommand::AccessKeyCommand(CLI::App& module)
    : issue_(Add(module, "issue",
                 "Issue an access key for a short time, on the computer of the control node. "
                 "The output has the secret")),
      revoke_(Add(module, "revoke",
                  "Revoke an access key by its name, on the computer of the control node")) {
  issue_->add_option("--scopes", scopes_, "The scopes, with commas between them")->required();
  issue_->add_option("--expires-in-sec", lifetime_seconds_, "The life of the key, 2 hours or less")
      ->required()
      ->check(CLI::Range(kShortestLifetimeSeconds, kLongestLifetimeSeconds));
}

CLI::App* AccessKeyCommand::Add(CLI::App& module, const std::string& name,
                                const std::string& text) {
  auto* command = module.add_subcommand(name, text);
  command->subcommand_fallthrough(false);
  command->add_option("--db", db_path_, "The database of the control node")
      ->required()
      ->check(CLI::ExistingFile);
  command->add_option("--name", name_, "The name of the key")->required();
  return command;
}

bool AccessKeyCommand::Selected() const { return issue_->parsed() || revoke_->parsed(); }

LocalResult AccessKeyCommand::Run(const GlobalOptions&) const {
  auto answer = issue_->parsed() ? Issue() : Revoke();
  auto text = answer.dump() + "\n";
  return {.answer = std::move(answer), .text = std::move(text)};
}

nlohmann::json AccessKeyCommand::Issue() const {
  const auto key = Make();
  ControllerStore store(db_path_);
  store.Initialize();
  const auto account = controller::AccessKeys(store).Save(
      key, /*replace=*/false, controller::AuditActor::LocalCommand());
  return {{"id", account.id},
          {"name", account.name},
          {"scopes", nlohmann::json::parse(account.scopes_json)},
          {"expires_at", account.expires_at},
          {"secret", key.secret}};
}

controller::AccessKeys::NewKey AccessKeyCommand::Make() const {
  try {
    return controller::AccessKeys::Make(
        {.name = name_,
         .scopes = scopes_,
         .plane_name = "",
         .expires_at = controller::ControllerTimeSupport::SqlTimestampAfterSeconds(
             lifetime_seconds_)});
  } catch (const std::invalid_argument& error) {
    throw client::ClientRequestError(error.what());
  }
}

nlohmann::json AccessKeyCommand::Revoke() const {
  ControllerStore store(db_path_);
  store.Initialize();
  const auto account =
      controller::AccessKeys(store).Revoke(name_, controller::AuditActor::LocalCommand());
  return {{"id", account.id}, {"name", account.name}, {"revoked_at", account.revoked_at}};
}

}  // namespace naim::cli
