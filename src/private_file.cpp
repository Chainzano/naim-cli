#include "naim/cli/private_file.h"

#include <sys/stat.h>
#include <unistd.h>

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

}  // namespace naim::cli
