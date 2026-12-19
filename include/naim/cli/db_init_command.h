#pragma once

#include <string>

#include "naim/cli/local_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// "db init": makes or updates the database of a control node.
class DbInitCommand final : public LocalCommand {
 public:
  explicit DbInitCommand(CLI::App& app);
  DbInitCommand(const DbInitCommand&) = delete;
  DbInitCommand& operator=(const DbInitCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  CLI::App* command_;
  std::string db_path_ = "var/controller.sqlite";
};

}  // namespace naim::cli
