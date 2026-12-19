#pragma once

#include <iosfwd>
#include <string>

#include "naim/client/upload_handler.h"

namespace naim::cli {

// Writes a line for each new state of an upload and for each 10 percent.
// Ctrl+C pauses the upload.
class UploadProgress final : public client::UploadHandler {
 public:
  explicit UploadProgress(std::ostream& out) : out_(out) {}

  bool OnProgress(const client::UploadStatus& status) override;
  // Empty: the upload did not start.
  const std::string& Id() const { return id_; }

 private:
  std::ostream& out_;
  std::string id_;
  std::string last_;
};

}  // namespace naim::cli
