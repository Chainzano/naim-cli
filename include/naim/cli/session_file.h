#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace naim::cli {

// The file ~/.config/naim/sessions.json with one session for each controller.
// Only the user can read it.
class SessionFile final {
 public:
  // The token for the address of a controller. nullopt: there is no session.
  static std::optional<std::string> Find(const std::string& address);
  static void Save(const std::string& address, const std::string& token);
  static void Remove(const std::string& address);

 private:
  // Throws ClientRequestError if the user has no home folder.
  static std::filesystem::path Path();
  // Throws ClientRequestError for a file that is not valid.
  static nlohmann::json Read();
  static void Write(const nlohmann::json& sessions);
  // The same key for "localhost:18080" and "http://localhost:18080/".
  static std::string Key(const std::string& address);
};

}  // namespace naim::cli
