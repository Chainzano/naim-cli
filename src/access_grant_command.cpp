#include "naim/cli/access_grant_command.h"

#include <CLI/CLI.hpp>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "naim/cli/private_file.h"
#include "naim/client/client_request_error.h"
#include "naim/control/infra/controller_time_support.h"
#include "naim/state/sqlite_store.h"

namespace naim::cli {

using controller::InstallationGrants;
using nlohmann::json;

AccessGrantCommand::AccessGrantCommand(CLI::App& module)
    : command_(module.add_subcommand(
          "issue",
          "Issue an installation grant, on the computer of the control node. Only the output file "
          "has the token")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("--db", db_path_, "The database of the control node")
      ->required()
      ->check(CLI::ExistingFile);
  command_
      ->add_option("--plan-fingerprint", plan_fingerprint_,
                   "The SHA-256 hash of the installation plan, in lowercase hex")
      ->required();
  command_
      ->add_option("--node-public-key", node_public_key_,
                   "The PEM file with the public RSA key that can read the access keys")
      ->required()
      ->check(CLI::ExistingFile);
  command_
      ->add_option("--accounts", accounts_,
                   "The JSON file with the access keys: name, plane_name, scopes and expires_at")
      ->required()
      ->check(CLI::ExistingFile);
  command_->add_option("--output", output_, "The new private file for the grant")->required();
  command_->add_option("--expires-in", lifetime_seconds_, "The life of the grant in seconds")
      ->check(CLI::Range(InstallationGrants::kMinLifetimeSeconds,
                         InstallationGrants::kMaxLifetimeSeconds))
      ->capture_default_str();
}

bool AccessGrantCommand::Selected() const { return command_->parsed(); }

LocalResult AccessGrantCommand::Run(const GlobalOptions&) const {
  const auto grant = Make();
  const auto& record = grant.record;
  const auto expires_at =
      controller::ControllerTimeSupport::FormatApiUtcTimestamp(record.expires_at);
  ControllerStore store(db_path_);
  store.Initialize();
  const json content{{"schema", "naim.installation-grant.v1"},
                     {"id", record.id},
                     {"plan_fingerprint", record.plan_fingerprint},
                     {"node_key_fingerprint", record.node_key_fingerprint},
                     {"accounts", json::parse(record.account_manifest_json)},
                     {"expires_at", expires_at},
                     {"token", grant.token},
                     {"token_visible_once", true}};
  PrivateFile::Create(output_, content.dump(2) + "\n");
  try {
    InstallationGrants(store).Save(grant, controller::AuditActor::LocalCommand());
  } catch (...) {
    std::error_code ignored;
    std::filesystem::remove(output_, ignored);
    throw;
  }
  json answer{
      {"id", record.id}, {"output", output_}, {"expires_at", expires_at}, {"status", "created"}};
  auto text = answer.dump() + "\n";
  return {.answer = std::move(answer), .text = std::move(text)};
}

InstallationGrants::NewGrant AccessGrantCommand::Make() const {
  if (!InstallationGrants::IsFingerprint(plan_fingerprint_)) {
    throw client::ClientRequestError(
        "The value of --plan-fingerprint is not a SHA-256 hash in lowercase hex.");
  }
  try {
    std::ifstream key(node_public_key_);
    std::ifstream accounts(accounts_);
    return InstallationGrants::Make({.plan_fingerprint = plan_fingerprint_,
                                     .node_public_key_pem = {std::istreambuf_iterator<char>(key), {}},
                                     .accounts = json::parse(accounts),
                                     .lifetime_seconds = lifetime_seconds_});
  } catch (const std::exception& error) {
    throw client::ClientRequestError(error.what());
  }
}

}  // namespace naim::cli
