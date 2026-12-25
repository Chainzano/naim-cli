#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <string>

int cli_app_tests();
#ifdef _WIN32
#include "naim/cli/private_file.h"
#endif

int custom_commands_tests(const std::string& executable);
int local_commands_tests();
int mcp_stdio_server_tests();
int operation_commands_tests();
int table_writer_tests();

// naim-cli-tests <suite>
int main(int argc, char** argv) {
#ifdef _WIN32
  // OpenSSH also uses this program as the passphrase prompt in session-parity.
  if (const char* passphrase = std::getenv("NAIM_TEST_KEY_PASSPHRASE")) {
    std::cout << passphrase << "\n";
    return 0;
  }
  // Test executable used as an editor, including paths and arguments with spaces.
  if (argc == 4 && std::string(argv[1]) == "--edit-fixture") {
    const auto path = std::filesystem::path(argv[3]);
    const auto action = std::string(argv[2]);
    naim::cli::PrivateFile::Check(path);
    if (action == "change") {
      std::ofstream out(path);
      out << R"({"plane_name":"a","features":{"one":5,"two":2}})";
      return out ? 0 : 1;
    }
    return action == "unchanged" ? 0 : 1;
  }
#endif
  const std::map<std::string, std::function<int()>> suites = {
      {"cli_app_tests", cli_app_tests},
      {"custom_commands_tests", [&] { return custom_commands_tests(argv[0]); }},
      {"local_commands_tests", local_commands_tests},
      {"mcp_stdio_server_tests", mcp_stdio_server_tests},
      {"operation_commands_tests", operation_commands_tests},
      {"table_writer_tests", table_writer_tests},
  };
  const auto suite = suites.find(argc == 2 ? argv[1] : "");
  if (suite == suites.end()) {
    std::cerr << "usage: naim-cli-tests <suite>\n";
    return 2;
  }
  try {
    return suite->second();
  } catch (const std::exception& error) {
    std::cerr << error.what() << "\n";
    return 1;
  }
}
