#include "naim/cli/node_disks_trim_command.h"

#include <CLI/CLI.hpp>
#include <iostream>
#include <stdexcept>

#include "naim/core/node_program.h"
#include "naim/host/app/hostd_composition_root.h"
#include "naim/host/state_apply/hostd_assignment_service.h"

namespace naim::cli {

NodeDisksTrimCommand::NodeDisksTrimCommand(CLI::App& module)
    : command_(module.get_subcommand("disks")
                   ->add_subcommand("trim", "Give the free space of the managed disks of this "
                                            "node back to the computer")) {
  command_->subcommand_fallthrough(false);
  node_.AddTo(*command_);
}

bool NodeDisksTrimCommand::Selected() const { return command_->parsed(); }

void NodeDisksTrimCommand::Run(const GlobalOptions& options) const {
  const auto result =
      hostd::HostdCompositionRoot(NodeProgram::kNaimCli).assignments().TrimManagedDisks(
          node_.Resolve(options).runtime_root);
  std::cout << result.dump() << "\n";
  if (result.value("failed", 0U) > 0U) {
    throw std::runtime_error("The program could not trim one or more disks.");
  }
}

}  // namespace naim::cli
