#include "naim/cli/upload_progress.h"

#include <ostream>

#include "naim/cli/interrupt.h"
#include "naim/cli/terminal_text.h"

namespace naim::cli {

bool UploadProgress::OnProgress(const client::UploadStatus& status) {
  id_ = TerminalText::Line(status.id);
  const auto tenths = status.size_bytes > 0 ? status.confirmed_bytes * 10 / status.size_bytes : 0;
  const auto line =
      id_ + ": " + TerminalText::Line(status.state) + " " + std::to_string(tenths * 10) + "%";
  if (line != last_) {
    out_ << line << std::endl;
    last_ = line;
  }
  return !Interrupt::Requested();
}

}  // namespace naim::cli
