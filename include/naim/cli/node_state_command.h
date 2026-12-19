#pragma once

#include <string>

#include "naim/cli/local_command.h"
#include "naim/cli/node_settings.h"

namespace naim::cli {

// "node state" and "node runtime": the state that this node has, and the
// state that the database of a control node on this computer wants.
class NodeStateCommand final : public LocalCommand {
 public:
  explicit NodeStateCommand(CLI::App& module);
  NodeStateCommand(const NodeStateCommand&) = delete;
  NodeStateCommand& operator=(const NodeStateCommand&) = delete;

  bool Selected() const override;
  LocalResult Run(const GlobalOptions& options) const override;

 private:
  // The result as data. The library writes the progress of "apply" and "adopt".
  LocalResult Answer(const hostd::NaimNodeConfig& node) const;
  // The result as text: most texts come from the library during the work.
  LocalResult Show(const hostd::NaimNodeConfig& node) const;
  CLI::App* Add(CLI::App& parent, const std::string& name, const std::string& text);
  // A command that reads the database of the control node.
  CLI::App* AddWithDatabase(CLI::App& parent, const std::string& name, const std::string& text);

  CLI::App* show_;
  CLI::App* plan_;
  CLI::App* compose_;
  CLI::App* apply_;
  CLI::App* adopt_;
  CLI::App* runtime_status_;
  NodeSettings node_;
  std::optional<std::string> db_path_;
  std::optional<std::string> artifacts_root_;
  std::optional<std::string> compose_mode_;
};

}  // namespace naim::cli
