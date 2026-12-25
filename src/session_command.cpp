#include "naim/cli/session_command.h"

#include <CLI/CLI.hpp>
#include <cstdlib>
#include <filesystem>
#include <istream>

#include "naim/cli/controller_connection.h"
#include "naim/cli/session_file.h"
#include "naim/cli/ssh_keygen.h"
#include "naim/client/client_request_error.h"
#include "naim/client/client_transport_error.h"
#include "naim/client/sign_in.h"

namespace naim::cli {

SessionCommand::SessionCommand(CLI::App& app) {
  login_ = app.add_subcommand(
      "login", "Sign in with an SSH key. Add the public key to your account before you sign in");
  login_->subcommand_fallthrough(false);
  login_->add_option("username", username_, "The name of the account")->required();
  login_->add_option("--ssh-key", ssh_key_,
                     "The file of the key. Default: ~/.ssh/id_ed25519, id_ecdsa or id_rsa");
  register_ = app.add_subcommand(
      "register", "Register an SSH key with an invitation read from standard input, then sign in");
  register_->subcommand_fallthrough(false);
  register_->add_option("username", username_, "The name of the account")->required();
  register_->add_option("--ssh-key", ssh_key_, "The file of the SSH key")->required();
  logout_ = app.add_subcommand("logout", "End the session of login");
  logout_->subcommand_fallthrough(false);
}

std::optional<ExitCode> SessionCommand::Run(const GlobalOptions& options,
                                            const AnswerWriter& answer,
                                            std::istream& input) const {
  if (register_->parsed()) {
    return Register(options, answer, input);
  }
  if (login_->parsed()) {
    return Login(options, answer);
  }
  if (logout_->parsed()) {
    return Logout(options, answer);
  }
  return std::nullopt;
}

ExitCode SessionCommand::Register(const GlobalOptions& options, const AnswerWriter& answer,
                                  std::istream& input) const {
  std::string invite_token;
  if (!std::getline(input, invite_token)) {
    throw client::ClientRequestError("Supply the invitation token on standard input.");
  }
  if (invite_token.ends_with('\r')) {
    invite_token.pop_back();
  }
  if (invite_token.empty() || invite_token.find_first_of(" \t\r") != std::string::npos) {
    throw client::ClientRequestError("Supply the invitation token on one line.");
  }

  const auto address = ControllerConnection::Address(options);
  SshKeygen key(KeyFile());
  const auto response = client::SignIn(address, ControllerConnection::Options(options))
                            .Register(username_, invite_token, key.PublicKey(), key);
  if (!response.Succeeded()) {
    return answer.Write(response);
  }
  return Login(options, answer);
}

ExitCode SessionCommand::Login(const GlobalOptions& options, const AnswerWriter& answer) const {
  const auto address = ControllerConnection::Address(options);
  SshKeygen key(KeyFile());
  auto response =
      client::SignIn(address, ControllerConnection::Options(options)).Run(username_, key);
  if (response.Succeeded()) {
    auto session = response.Json();
    if (!session.contains("token") || !session.at("token").is_string()) {
      throw client::ClientTransportError("The controller gave a wrong answer to the sign-in.");
    }
    Save(options, address, session.at("token").get<std::string>());
    // The token is a credential, so the program does not show it.
    session.erase("token");
    response.body = session.dump();
  }
  return answer.Write(response);
}

ExitCode SessionCommand::Logout(const GlobalOptions& options, const AnswerWriter& answer) {
  const auto address = ControllerConnection::Address(options);
  const auto token = SessionFile::Find(address);
  if (!token) {
    throw client::ClientRequestError("There is no session for this controller.");
  }
  const auto response = End(options, address, *token);
  if (response.Succeeded()) {
    try {
      SessionFile::Remove(address);
    } catch (const std::exception& error) {
      throw client::ClientTransportError(std::string("The session ended. ") + error.what());
    }
  }
  return answer.Write(response);
}

void SessionCommand::Save(const GlobalOptions& options, const std::string& address,
                          const std::string& token) {
  try {
    SessionFile::Save(address, token);
  } catch (const std::exception& error) {
    // Without the file the user cannot end the session.
    End(options, address, token);
    throw client::ClientTransportError(error.what());
  }
}

client::ClientResponse SessionCommand::End(const GlobalOptions& options,
                                           const std::string& address, const std::string& token) {
  const client::Client client(address, client::ClientCredentials::SessionToken(token),
                              ControllerConnection::Options(options));
  return client.Call({.operation = "access.logout", .body = nlohmann::json::object()});
}

std::filesystem::path SessionCommand::KeyFile() const {
  if (ssh_key_) {
    return *ssh_key_;
  }
#ifdef _WIN32
  const auto* home = _wgetenv(L"HOME");
  if (home == nullptr || *home == L'\0') {
    home = _wgetenv(L"USERPROFILE");
  }
#else
  const auto* home = std::getenv("HOME");
#endif
  if (home != nullptr && *home != 0) {
    for (const auto* name : {"id_ed25519", "id_ecdsa", "id_rsa"}) {
      const auto path = std::filesystem::path(home) / ".ssh" / name;
      if (std::filesystem::exists(path)) {
        return path;
      }
    }
  }
  throw client::ClientRequestError("There is no SSH key in ~/.ssh. Use --ssh-key.");
}

}  // namespace naim::cli
