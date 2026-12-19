#pragma once

#include "naim/cli/global_options.h"

namespace naim::cli {

// A command that works on this computer, without a request to a controller.
class LocalCommand {
 public:
  virtual ~LocalCommand() = default;

  virtual bool Selected() const = 0;
  // Throws when the work failed. The services of the library write the result
  // to the standard output.
  virtual void Run(const GlobalOptions& options) const = 0;
};

}  // namespace naim::cli
