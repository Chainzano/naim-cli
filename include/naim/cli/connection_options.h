#pragma once

#include <optional>
#include <string>

namespace naim::cli {

// The options of each command that calls a controller.
struct ConnectionOptions {
  std::optional<std::string> controller;
  // A file with an access key. Empty: the credential of the environment.
  std::string key_file;
  // PEM file with the certificate authorities. Empty: those of the system.
  std::string ca_file;
  // In seconds, for the complete answer. 0: no limit.
  int timeout = 0;
};

}  // namespace naim::cli
