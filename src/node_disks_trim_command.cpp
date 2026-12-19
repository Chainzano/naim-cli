#include "naim/cli/node_disks_trim_command.h"

#include <CLI/CLI.hpp>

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

LocalResult NodeDisksTrimCommand::Run(const GlobalOptions& options) const {
  LocalResult result{
      .answer = hostd::HostdCompositionRoot(NodeProgram::kNaimCli)
                    .assignments()
                    .TrimManagedDisks(node_.Resolve(options).runtime_root)};
  result.text = result.answer.dump() + "\n";
  if (result.answer.value("failed", 0U) > 0U) {
    result.failure = "The program could not trim one or more disks.";
  }
  return result;
}

}  // namespace naim::cli
