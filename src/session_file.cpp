#include "naim/cli/session_file.h"

#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <system_error>

#include "naim/cli/private_file.h"
#include "naim/client/client_request_error.h"
#include "naim/client/config_folder.h"
#include "naim/client/controller_address.h"

namespace naim::cli {

using client::ClientRequestError;
using nlohmann::json;

std::optional<std::string> SessionFile::Find(const std::string& address) {
  if (!client::ConfigFolder::Find()) {
    return std::nullopt;
  }
  const auto sessions = Read();
  const auto session = sessions.find(Key(address));
  return session != sessions.end() && session->is_string()
             ? std::optional(session->get<std::string>())
             : std::nullopt;
}

void SessionFile::Save(const std::string& address, const std::string& token) {
  auto sessions = Read();
  sessions[Key(address)] = token;
  Write(sessions);
}

void SessionFile::Remove(const std::string& address) {
  auto sessions = Read();
  if (sessions.erase(Key(address)) > 0) {
    Write(sessions);
  }
}

std::filesystem::path SessionFile::Path() {
  const auto folder = client::ConfigFolder::Find();
  if (!folder) {
    throw ClientRequestError("There is no folder for the session: HOME is not set.");
  }
  return *folder / "sessions.json";
}

json SessionFile::Read() {
  const auto path = Path();
  if (!std::filesystem::exists(path)) {
    return json::object();
  }
  PrivateFile::Check(path);
  std::ifstream file(path);
  auto sessions = json::parse(file, nullptr, false);
  if (!sessions.is_object()) {
    throw ClientRequestError("The file " + path.string() + " is not valid. Delete it.");
  }
  return sessions;
}

void SessionFile::Write(const json& sessions) {
  const auto path = Path();
  std::filesystem::create_directories(path.parent_path());
  // A new file takes the place of the old one, so a program that stops leaves
  // no half file. mkstemp gives a file that only the user can read.
  auto name = path.string() + ".XXXXXX";
  const int file = mkstemp(name.data());
  const auto text = sessions.dump(2) + "\n";
  const bool written =
      file >= 0 && write(file, text.data(), text.size()) == static_cast<ssize_t>(text.size());
  const bool closed = file >= 0 && close(file) == 0;
  std::error_code error;
  if (written && closed) {
    std::filesystem::rename(name, path, error);
  }
  if (!written || !closed || error) {
    std::filesystem::remove(name, error);
    throw ClientRequestError("Cannot write the file " + path.string() + ".");
  }
}

std::string SessionFile::Key(const std::string& address) {
  return client::ControllerAddress(address).Url("");
}

}  // namespace naim::cli
