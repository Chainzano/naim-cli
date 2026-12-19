#pragma once

#include <iosfwd>
#include <optional>
#include <string>

#include "naim/cli/connection_options.h"
#include "naim/cli/exit_code.h"
#include "naim/operations/operation.h"

namespace naim::cli {

// The program naim-cli: the command line client of the platform.
class CliApp final {
 public:
  CliApp(std::istream& in, std::ostream& out, std::ostream& error);

  // Gives the exit code: see ExitCode.
  int Run(int argc, const char* const* argv);

 private:
  ExitCode RunOperation(const operations::Operation& operation, const std::string& arguments,
                        const std::optional<std::string>& subject,
                        const ConnectionOptions& connection);
  // Throws ClientRequestError for an unknown name.
  static const operations::Operation& Find(const std::string& name);

  std::istream& in_;
  std::ostream& out_;
  std::ostream& error_;
};

}  // namespace naim::cli
