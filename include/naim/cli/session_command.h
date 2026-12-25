#pragma once

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>

#include "naim/cli/answer_writer.h"
#include "naim/cli/exit_code.h"
#include "naim/cli/global_options.h"
#include "naim/client/client.h"

namespace CLI {
class App;
}

namespace naim::cli {

// Account registration and personal sessions with an SSH key.
class SessionCommand final {
 public:
  explicit SessionCommand(CLI::App& app);
  SessionCommand(const SessionCommand&) = delete;
  SessionCommand& operator=(const SessionCommand&) = delete;

  // nullopt: the command line has another command.
  std::optional<ExitCode> Run(const GlobalOptions& options, const AnswerWriter& answer,
                             std::istream& input) const;

 private:
  ExitCode Register(const GlobalOptions& options, const AnswerWriter& answer,
                    std::istream& input) const;
  ExitCode Login(const GlobalOptions& options, const AnswerWriter& answer) const;
  static ExitCode Logout(const GlobalOptions& options, const AnswerWriter& answer);
  // A session that the program cannot keep ends at once.
  static void Save(const GlobalOptions& options, const std::string& address,
                   const std::string& token);
  static client::ClientResponse End(const GlobalOptions& options, const std::string& address,
                                    const std::string& token);
  // The option, or the first key of the user with a usual name.
  std::filesystem::path KeyFile() const;

  CLI::App* register_ = nullptr;
  CLI::App* login_ = nullptr;
  CLI::App* logout_ = nullptr;
  std::string username_;
  std::optional<std::string> ssh_key_;
};

}  // namespace naim::cli
