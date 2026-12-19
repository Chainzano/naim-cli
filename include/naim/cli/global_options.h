#pragma once

#include <optional>
#include <string>

namespace CLI {
class App;
}

namespace naim::cli {

// The options that all commands have.
struct GlobalOptions {
  // Adds the options to the program. The options must live longer.
  void AddTo(CLI::App& app);
  bool Json() const { return output == "json"; }

  std::string output = "table";
  std::optional<std::string> controller;
  // A file with an access key. nullopt: the credential of the environment.
  std::optional<std::string> key_file;
  // PEM file with the certificate authorities. Empty: those of the system.
  std::string ca_file;
  // In seconds: for the complete answer, or the longest silence of a stream.
  // 0: no limit.
  int timeout = 0;
  // The person for whom a service account calls.
  std::optional<std::string> subject;
};

}  // namespace naim::cli
