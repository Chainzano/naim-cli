#include "naim/cli/controller_connection.h"

#include <chrono>
#include <fstream>
#include <sstream>

#include "naim/client/address_source.h"
#include "naim/client/client_request_error.h"

namespace naim::cli {

using client::ClientCredentials;
using client::ClientRequestError;

client::Client ControllerConnection::Open(const ConnectionOptions& options) {
  return client::Client(Address(options), Credentials(options.key_file),
                        {.connect_timeout = std::chrono::seconds{10},
                         .timeout = std::chrono::seconds{options.timeout},
                         .ca_file = options.ca_file});
}

std::string ControllerConnection::Address(const ConnectionOptions& options) {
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

bool ControllerConnection::IsLocal(const std::string_view address) {
  if (address.starts_with("[::1]")) {
    return true;
  }
  const auto host = address.substr(0, address.find_first_of(":/"));
  // "127.example.com" is a name of another computer.
  return host == "localhost" ||
         (host.starts_with("127.") &&
          host.find_first_not_of("0123456789.") == std::string_view::npos);
}

ClientCredentials ControllerConnection::Credentials(const std::string& key_file) {
  if (key_file.empty()) {
    return ClientCredentials::FromEnvironment();
  }
  std::ifstream file(key_file);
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
