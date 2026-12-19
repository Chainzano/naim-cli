#include "naim/cli/ssh_keygen.h"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <memory>
#include <sstream>

#include "naim/client/client_request_error.h"

namespace naim::cli {

using client::ClientRequestError;

std::string SshKeygen::Fingerprint() {
  // For example "256 SHA256:... comment (ED25519)".
  std::istringstream line(Run({"-l", "-f", key_.string()}, ""));
  std::string size;
  std::string fingerprint;
  line >> size >> fingerprint;
  return fingerprint;
}

std::string SshKeygen::Sign(const std::string& message, const std::string& signature_namespace) {
  return Run({"-q", "-Y", "sign", "-f", key_.string(), "-n", signature_namespace}, message);
}

std::string SshKeygen::Run(std::vector<std::string> arguments, const std::string& input) {
  using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;
  // Files, because a pipe can block the two programs.
  const File in(std::tmpfile(), &std::fclose);
  const File out(std::tmpfile(), &std::fclose);
  if (!in || !out || std::fwrite(input.data(), 1, input.size(), in.get()) != input.size() ||
      std::fflush(in.get()) != 0) {
    throw ClientRequestError("Cannot write a temporary file.");
  }
  std::rewind(in.get());
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, fileno(in.get()), STDIN_FILENO);
  posix_spawn_file_actions_adddup2(&actions, fileno(out.get()), STDOUT_FILENO);
  arguments.insert(arguments.begin(), "ssh-keygen");
  std::vector<char*> argv;
  for (auto& argument : arguments) {
    argv.push_back(argument.data());
  }
  argv.push_back(nullptr);
  pid_t child = 0;
  const int started = posix_spawnp(&child, "ssh-keygen", &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  int status = -1;
  if (started != 0) {
    throw ClientRequestError("Cannot start ssh-keygen. Install the OpenSSH client.");
  }
  if (waitpid(child, &status, 0) != child || status != 0) {
    // ssh-keygen wrote the cause to the standard error.
    throw ClientRequestError("ssh-keygen cannot use the SSH key.");
  }
  std::string text;
  std::array<char, 4096> part{};
  std::rewind(out.get());
  while (const auto size = std::fread(part.data(), 1, part.size(), out.get())) {
    text.append(part.data(), size);
  }
  return text;
}

}  // namespace naim::cli
