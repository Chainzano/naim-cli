#pragma once

#include <filesystem>
#include <string>

namespace naim::cli {

// A file with a credential of the user.
class PrivateFile final {
 public:
  // As ssh does: throws ClientRequestError when other users of the computer can
  // use a file of this user. A file of another owner, for example a secret that
  // a container gets, is not the file of this user to protect.
  static void Check(const std::filesystem::path& path);
  // Makes the file, and its folder if necessary. Only the user can read the
  // file. Throws ClientRequestError if the file exists, or another error.
  static void Create(const std::filesystem::path& path, const std::string& text);
};

}  // namespace naim::cli
