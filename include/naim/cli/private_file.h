#pragma once

#include <filesystem>
#include <string>

namespace naim::cli {

// A file with a credential of the user.
class PrivateFile final {
 public:
  // Throws ClientRequestError if local users can use the credential file.
  // On POSIX, the check applies to files that the current user owns.
  static void Check(const std::filesystem::path& path);
  // Makes the file, and its folder if necessary. Only the user can read the
  // file. Throws ClientRequestError if the file exists, or another error.
  static void Create(const std::filesystem::path& path, const std::string& text);
};

// A directory that only the user can read or change.
class PrivateDirectory final {
 public:
  explicit PrivateDirectory(const std::filesystem::path& parent);
  PrivateDirectory(const PrivateDirectory&) = delete;
  PrivateDirectory& operator=(const PrivateDirectory&) = delete;
  ~PrivateDirectory();
  const std::filesystem::path& Path() const { return path_; }
  // Leave the directory and its content for the user to recover.
  void Keep() { path_.clear(); }

 private:
  std::filesystem::path path_;
};

}  // namespace naim::cli
