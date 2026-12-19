#pragma once

#include <memory>
#include <vector>

#include "naim/cli/custom_command.h"

namespace CLI {
class App;
}

namespace naim::cli {

// All custom commands. Each one is in the module of its operations.
class CustomCommands final {
 public:
  // `app` must have the commands of OperationCommands.
  explicit CustomCommands(CLI::App& app);

  // nullptr: the command line has another command.
  const CustomCommand* Selected() const;

 private:
  std::vector<std::unique_ptr<CustomCommand>> commands_;
};

}  // namespace naim::cli
