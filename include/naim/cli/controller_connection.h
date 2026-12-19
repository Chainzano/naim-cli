#pragma once

#include <optional>
#include <string>

#include "naim/cli/global_options.h"
#include "naim/client/client.h"

namespace naim::cli {

// Finds the controller and the credential of a command. It throws
// ClientRequestError.
class ControllerConnection final {
 public:
  static client::Client Open(const GlobalOptions& options);
  // An address without a scheme means HTTP without encryption, so only an
  // address of this computer can have none.
  static std::string Address(const GlobalOptions& options);

 private:
  static bool IsLocal(const std::string& address);
  static client::ClientCredentials Credentials(const std::optional<std::string>& key_file);
};

}  // namespace naim::cli
