#pragma once

#include <string>

#include "naim/cli/local_command.h"
#include "naim/control/auth/installation_grants.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "access grant issue": a grant for the installer of a product, on the computer
// of the control node. The token of the grant is only in the output file.
class AccessGrantCommand final : public LocalCommand {
 public:
  explicit AccessGrantCommand(CLI::App& module);
  AccessGrantCommand(const AccessGrantCommand&) = delete;
  AccessGrantCommand& operator=(const AccessGrantCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  // Throws ClientRequestError if an option or a file is wrong.
  controller::InstallationGrants::NewGrant Make() const;

  CLI::App* command_;
  std::string db_path_;
  std::string plan_fingerprint_;
  std::string node_public_key_;
  std::string accounts_;
  std::string output_;
  int lifetime_seconds_ = controller::InstallationGrants::kMaxLifetimeSeconds;
};

}  // namespace naim::cli
