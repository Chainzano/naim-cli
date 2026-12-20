#include "naim/cli/private_file.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>

#include "naim/client/client_request_error.h"

namespace naim::cli {

void PrivateFile::Check(const std::filesystem::path& path) {
  struct stat file {};
  // The reader of the file reports a file that is missing.
  if (stat(path.c_str(), &file) != 0 || !S_ISREG(file.st_mode) || file.st_uid != getuid()) {
    return;
  }
  if ((file.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
    throw client::ClientRequestError("Other users of this computer can use the file " +
                                     path.string() + " with your credential. Run: chmod 600 " +
                                     path.string());
  }
}

void PrivateFile::Create(const std::filesystem::path& path, const std::string& text) {
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path());
  }
  const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
  if (file < 0 && errno == EEXIST) {
    throw client::ClientRequestError("The file " + path.string() + " exists already.");
  }
  if (file < 0) {
    throw std::runtime_error("Cannot make the file " + path.string() + ".");
  }
  const bool written = write(file, text.data(), text.size()) == static_cast<ssize_t>(text.size());
  const bool closed = close(file) == 0;
  if (!written || !closed) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    throw std::runtime_error("Cannot write the file " + path.string() + ".");
  }
}

}  // namespace naim::cli
