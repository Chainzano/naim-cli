#pragma once

#include "naim/cli/global_options.h"
#include "naim/cli/local_result.h"

namespace naim::cli {

// A command that works on this computer, without a request to a controller.
class LocalCommand {
 public:
  virtual ~LocalCommand() = default;

  virtual bool Selected() const = 0;
  // Throws ClientRequestError or InstallOptionsError if the command is wrong and
  // nothing is changed, and another error when the work failed.
  virtual LocalResult Run(const GlobalOptions& options) const = 0;
};

}  // namespace naim::cli
