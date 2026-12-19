#pragma once

#include <string>
#include <string_view>

#include "naim/cli/connection_options.h"
#include "naim/client/client.h"

namespace naim::cli {

// Finds the controller and the credential of a command. It throws
// ClientRequestError.
class ControllerConnection final {
 public:
  static client::Client Open(const ConnectionOptions& options);
  // An address without a scheme means HTTP without encryption, so only an
  // address of this computer can have none.
  static std::string Address(const ConnectionOptions& options);

 private:
  static bool IsLocal(std::string_view address);
  static client::ClientCredentials Credentials(const std::string& key_file);
};

}  // namespace naim::cli
