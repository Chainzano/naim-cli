#include "naim/cli/training_upload_command.h"

#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>
#include <ostream>

#include "naim/cli/interrupt.h"
#include "naim/cli/terminal_text.h"
#include "naim/cli/upload_progress.h"
#include "naim/client/client_request_error.h"
#include "naim/client/file_upload.h"
#include "naim/client/upload_error.h"

namespace naim::cli {

TrainingUploadCommand::TrainingUploadCommand(CLI::App& module)
    : command_(module.add_subcommand("upload", "Send a dataset file to a storage node")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("file", file_, "The file")->required();
  auto* node = command_->add_option("--node", node_, "The storage node for a new upload");
  command_->add_option("--resume", resume_, "The id of the upload to continue")->excludes(node);
  command_->footer("Operations: training.uploads.*");
}

bool TrainingUploadCommand::Selected() const { return command_->parsed(); }

ExitCode TrainingUploadCommand::Run(const CommandContext& context) const {
  if (node_.empty() && resume_.empty()) {
    throw client::ClientRequestError("Use --node for a new upload, or --resume.");
  }
  const Interrupt interrupt;
  UploadProgress progress(context.error);
  const auto tell_resume = [&] {
    if (!progress.Id().empty()) {
      context.error << "Continue with --resume " << progress.Id() << "\n";
    }
  };
  client::UploadStatus status;
  try {
    status = client::FileUpload(context.client, progress,
                                {.file = file_, .node_name = node_, .upload_id = resume_})
                 .Run();
  } catch (const client::UploadError& error) {
    context.error << "error: " << TerminalText::Line(error.what()) << "\n";
    tell_resume();
    return ExitCode::kRefused;
  } catch (const std::exception&) {
    tell_resume();
    throw;
  }
  if (status.state != "completed") {
    tell_resume();
    return ExitCode::kNoAnswer;
  }
  client::ClientResponse answer;
  answer.status = 200;
  answer.body = nlohmann::json{{"id", status.id},
                               {"state", status.state},
                               {"size_bytes", status.size_bytes},
                               {"source_path", status.source_path},
                               {"sha256", status.sha256}}
                    .dump();
  return context.answer.Write(answer);
}

}  // namespace naim::cli
