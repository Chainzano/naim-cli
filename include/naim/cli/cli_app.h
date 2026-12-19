#pragma once

#include <iosfwd>

#include "naim/cli/exit_code.h"
#include "naim/cli/global_options.h"
#include "naim/cli/operation_call.h"

namespace CLI {
class App;
class ParseError;
}

namespace naim::cli {

// The program naim-cli: the command line client of the platform, and the
// programs of a node.
class CliApp final {
 public:
  CliApp(std::istream& in, std::ostream& out, std::ostream& error);

  // Gives the exit code: see ExitCode.
  int Run(int argc, const char* const* argv);

 private:
  ExitCode Execute(int argc, const char* const* argv);
  // All commands below `app` also take the options of the program. The parser
  // permits this only after it has all options: "models jobs" and "models jobs
  // delete" have the same arguments.
  static void AllowProgramOptions(CLI::App& app);
  // Throws ClientRequestError before the request, and ClientTransportError
  // after it.
  ExitCode Call(const OperationCall& call, const GlobalOptions& options) const;
  // Also writes the help and the version.
  ExitCode Stop(const CLI::App& app, const CLI::ParseError& error) const;

  std::istream& in_;
  std::ostream& out_;
  std::ostream& error_;
};

}  // namespace naim::cli
