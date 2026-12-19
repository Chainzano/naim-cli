#include "naim/cli/controller_connection.h"

#include <chrono>
#include <fstream>
#include <regex>
#include <sstream>

#include "naim/cli/private_file.h"
#include "naim/cli/session_file.h"
#include "naim/client/address_source.h"
#include "naim/client/client_request_error.h"

namespace naim::cli {

using client::ClientCredentials;
using client::ClientRequestError;

client::Client ControllerConnection::Open(const GlobalOptions& options) {
  const auto address = Address(options);
  return client::Client(address, Credentials(options.key_file, address), Options(options));
}

client::ClientOptions ControllerConnection::Options(const GlobalOptions& options) {
  return {.connect_timeout = std::chrono::seconds{10},
          .timeout = std::chrono::seconds{options.timeout},
          .stream_idle_timeout = std::chrono::seconds{options.timeout},
          .ca_file = options.ca_file};
}

std::string ControllerConnection::Address(const GlobalOptions& options) {
  const auto address = client::AddressSource::Find(options.controller);
  if (!address) {
    throw ClientRequestError(
        "There is no controller address. Use --controller, the variable NAIM_CONTROLLER or the "
        "file ~/.config/naim/controller.");
  }
  if (!address->contains("://") && !IsLocal(*address)) {
    throw ClientRequestError(
        "The controller is not on this computer, so its address must start with https:// or "
        "http://.");
  }
  return *address;
}

bool ControllerConnection::IsLocal(const std::string& address) {
  // A name that only looks like an address, for example "127.example.com" or
  // "127.0.0.1.5", can be another computer.
  static const std::regex kLocal(
      R"((localhost|\[::1\]|127(\.(0|[1-9]\d?|1\d\d|2[0-4]\d|25[0-5])){3})([:/].*)?)");
  return std::regex_match(address, kLocal);
}

ClientCredentials ControllerConnection::Credentials(const std::optional<std::string>& key_file,
                                                    const std::string& address) {
  if (!key_file) {
    const auto environment = ClientCredentials::FromEnvironment();
    const auto session = environment.Header() ? std::nullopt : SessionFile::Find(address);
    return session ? ClientCredentials::SessionToken(*session) : environment;
  }
  PrivateFile::Check(*key_file);
  std::ifstream file(*key_file);
  std::ostringstream text;
  text << file.rdbuf();
  if (!file) {
    throw ClientRequestError("Cannot read the file of --key-file.");
  }
  auto key = text.str();
  key.erase(key.find_last_not_of(" \t\r\n") + 1);
  return ClientCredentials::AccessKey(key);
}

}  // namespace naim::cli
