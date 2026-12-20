#include <exception>
#include <iostream>
#include <map>
#include <string>

int cli_app_tests();
int custom_commands_tests();
int local_commands_tests();
int mcp_stdio_server_tests();
int operation_commands_tests();
int table_writer_tests();

// naim-cli-tests <suite>
int main(int argc, char** argv) {
  const std::map<std::string, int (*)()> suites = {
      {"cli_app_tests", cli_app_tests},
      {"custom_commands_tests", custom_commands_tests},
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
