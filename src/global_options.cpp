#include "naim/cli/global_options.h"

#include <CLI/CLI.hpp>

#include "naim/cli/permitted_values.h"

namespace naim::cli {

void GlobalOptions::AddTo(CLI::App& app) {
  auto* group = app.add_option_group("Options of all commands");
  group->add_option("--output", output, "table or json. A stream always gives JSON")
      ->check(PermittedValues({"table", "json"}))
      ->capture_default_str();
  group->add_option("--controller", controller,
                    "The address. Default: NAIM_CONTROLLER or ~/.config/naim/controller");
  group->add_option("--key-file", key_file,
                    "A file with an access key. Default: NAIM_CONTROLLER_SESSION_TOKEN, "
                    "NAIM_CONTROLLER_TOKEN, NAIM_CONTROLLER_BEARER_TOKEN or "
                    "NAIM_CONTROLLER_COOKIE");
  group->add_option("--ca-file", ca_file, "A PEM file with certificate authorities");
  group->add_option("--timeout", timeout,
                    "Seconds for the complete answer, or for the silence of a stream. 0: no limit")
      ->check(CLI::Range(0, 86400))
      ->capture_default_str();
  group->add_option("--subject", subject, "The person for whom a service account calls");
}

}  // namespace naim::cli
