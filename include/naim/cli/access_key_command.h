#pragma once

#include <string>

#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "access key issue" and "access key revoke": a key for a short time, for a
// script on the computer of the control node.
class AccessKeyCommand final : public LocalCommand {
 public:
  explicit AccessKeyCommand(CLI::App& module);
  AccessKeyCommand(const AccessKeyCommand&) = delete;
  AccessKeyCommand& operator=(const AccessKeyCommand&) = delete;

  bool Selected() const override;
  void Run(const GlobalOptions& options) const override;

 private:
  CLI::App* Add(CLI::App& module, const std::string& name, const std::string& text);
  void Issue() const;
  void Revoke() const;

  CLI::App* issue_;
  CLI::App* revoke_;
  std::string db_path_;
  std::string name_;
  std::string scopes_;
  int lifetime_seconds_ = 0;
};

}  // namespace naim::cli
