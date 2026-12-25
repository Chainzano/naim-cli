#include "naim/cli/child_process.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <utility>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#endif

#include "naim/client/client_request_error.h"

namespace naim::cli {

#ifdef _WIN32
namespace {

std::wstring QuoteArgument(const std::wstring& argument) {
  std::wstring quoted = L"\"";
  std::size_t backslashes = 0;
  for (const wchar_t character : argument) {
    if (character == '\\') {
      ++backslashes;
      continue;
    }
    quoted.append(character == '"' ? 2 * backslashes + 1 : backslashes, '\\');
    backslashes = 0;
    quoted += character;
  }
  quoted.append(2 * backslashes, '\\');
  quoted += '"';
  return quoted;
}

class Handles final {
 public:
  Handles() = default;
  Handles(const Handles&) = delete;
  Handles& operator=(const Handles&) = delete;
  ~Handles() {
    for (HANDLE handle : values) {
      if (handle != nullptr) {
        CloseHandle(handle);
      }
    }
  }

  std::array<HANDLE, 3> values{};
};

class Attributes final {
 public:
  Attributes() {
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    storage_.resize(size);
    list_ = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.data());
    if (!InitializeProcThreadAttributeList(list_, 1, 0, &size)) {
      list_ = nullptr;
    }
  }
  Attributes(const Attributes&) = delete;
  Attributes& operator=(const Attributes&) = delete;
  ~Attributes() {
    if (list_ != nullptr) {
      DeleteProcThreadAttributeList(list_);
    }
  }
  LPPROC_THREAD_ATTRIBUTE_LIST Get() const { return list_; }

 private:
  std::vector<std::byte> storage_;
  LPPROC_THREAD_ATTRIBUTE_LIST list_ = nullptr;
};

HANDLE StandardHandle(std::FILE* file, DWORD standard) {
  if (file == nullptr) {
    return GetStdHandle(standard);
  }
  return reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(file)));
}

std::filesystem::path ResolveProgram(const std::filesystem::path& program) {
  std::filesystem::path path(program);
  if (!path.has_extension()) {
    path += ".exe";
  }
  if (path.is_absolute()) {
    return path;
  }
  if (!path.has_parent_path()) {
    const wchar_t* environment = _wgetenv(L"PATH");
    std::wstring_view search = environment == nullptr ? L"" : environment;
    while (!search.empty()) {
      const auto end = search.find(';');
      std::wstring_view entry = search.substr(0, end);
      if (entry.size() >= 2 && entry.front() == '"' && entry.back() == '"') {
        entry.remove_prefix(1);
        entry.remove_suffix(1);
      }
      const std::filesystem::path directory(entry);
      std::error_code reason;
      if (directory.is_absolute() && std::filesystem::is_regular_file(directory / path, reason)) {
        return directory / path;
      }
      if (end == std::wstring_view::npos) {
        break;
      }
      search.remove_prefix(end + 1);
    }
  }
  throw client::ClientRequestError("Cannot find the program " + program.filename().string() +
                                   " on PATH.");
}

int RunWindows(const std::filesystem::path& program, std::wstring command, std::FILE* in,
               std::FILE* out) {
  const auto executable = ResolveProgram(program);
  const auto error = [&] {
    return client::ClientRequestError("Cannot start or wait for the program " +
                                      program.filename().string() + ".");
  };
  Handles handles;
  const std::array source{StandardHandle(in, STD_INPUT_HANDLE),
                          StandardHandle(out, STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE)};
  for (std::size_t index = 0; index < source.size(); ++index) {
    if (!DuplicateHandle(GetCurrentProcess(), source[index], GetCurrentProcess(),
                         &handles.values[index], 0, TRUE, DUPLICATE_SAME_ACCESS)) {
      throw error();
    }
  }
  Attributes attributes;
  if (attributes.Get() == nullptr ||
      !UpdateProcThreadAttribute(attributes.Get(), 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                 handles.values.data(), sizeof(handles.values), nullptr, nullptr)) {
    throw error();
  }
  STARTUPINFOEXW startup{};
  startup.StartupInfo.cb = sizeof(startup);
  startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  startup.StartupInfo.hStdInput = handles.values[0];
  startup.StartupInfo.hStdOutput = handles.values[1];
  startup.StartupInfo.hStdError = handles.values[2];
  startup.lpAttributeList = attributes.Get();
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                      EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo,
                      &process)) {
    throw error();
  }
  CloseHandle(process.hThread);
  DWORD exit_code = 0;
  const bool finished = WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0 &&
                        GetExitCodeProcess(process.hProcess, &exit_code);
  CloseHandle(process.hProcess);
  if (!finished) {
    throw error();
  }
  return static_cast<int>(exit_code);
}

}  // namespace

int ChildProcess::Run(std::vector<std::string> arguments, std::FILE* in, std::FILE* out) {
  return RunNative({arguments.begin(), arguments.end()}, in, out);
}

int ChildProcess::RunNative(const std::vector<std::filesystem::path>& arguments, std::FILE* in,
                            std::FILE* out) {
  std::wstring command;
  for (const auto& argument : arguments) {
    if (!command.empty()) {
      command += ' ';
    }
    command += QuoteArgument(argument.native());
  }
  return RunWindows(arguments.front(), std::move(command), in, out);
}

int ChildProcess::RunEditor(const std::string& command, const std::filesystem::path& file) {
  const auto start = command.find_first_not_of(" \t");
  if (start == std::string::npos) {
    throw client::ClientRequestError("The editor command is empty.");
  }
  const bool quoted = command[start] == '"';
  const auto first = start + (quoted ? 1 : 0);
  const auto end = command.find_first_of(quoted ? "\"" : " \t", first);
  if (quoted && end == std::string::npos) {
    throw client::ClientRequestError("Close the quote around the editor path.");
  }
  return RunWindows(command.substr(first, end - first),
                    std::filesystem::path(command).native() + L" " + QuoteArgument(file.native()),
                    nullptr, nullptr);
}
#else

int ChildProcess::Run(std::vector<std::string> arguments, std::FILE* in, std::FILE* out) {
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  if (in != nullptr) {
    posix_spawn_file_actions_adddup2(&actions, fileno(in), STDIN_FILENO);
  }
  if (out != nullptr) {
    posix_spawn_file_actions_adddup2(&actions, fileno(out), STDOUT_FILENO);
  }
  // The terminal sends Ctrl+C to this program too. Only the child decides what
  // it does.
  const auto interrupt = std::signal(SIGINT, SIG_IGN);
  const auto quit = std::signal(SIGQUIT, SIG_IGN);
  sigset_t defaults;
  sigemptyset(&defaults);
  sigaddset(&defaults, SIGINT);
  sigaddset(&defaults, SIGQUIT);
  posix_spawnattr_t attributes;
  posix_spawnattr_init(&attributes);
  posix_spawnattr_setsigdefault(&attributes, &defaults);
  posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF);
  std::vector<char*> argv;
  for (auto& argument : arguments) {
    argv.push_back(argument.data());
  }
  argv.push_back(nullptr);
  pid_t child = 0;
  const int error = posix_spawnp(&child, argv.front(), &actions, &attributes, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  posix_spawnattr_destroy(&attributes);
  int status = 0;
  while (error == 0 && waitpid(child, &status, 0) < 0 && errno == EINTR) {
  }
  std::signal(SIGINT, interrupt);
  std::signal(SIGQUIT, quit);
  if (error != 0) {
    throw client::ClientRequestError("Cannot start the program " + arguments.front() + ".");
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

int ChildProcess::RunNative(const std::vector<std::filesystem::path>& arguments, std::FILE* in,
                            std::FILE* out) {
  return Run({arguments.begin(), arguments.end()}, in, out);
}

int ChildProcess::RunEditor(const std::string& command, const std::filesystem::path& file) {
  return Run({"sh", "-c", command + " \"$1\"", "sh", file.string()});
}
#endif

}  // namespace naim::cli
