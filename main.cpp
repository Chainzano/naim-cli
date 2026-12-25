#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include <cstdio>
#include <iostream>

#include "naim/cli/cli_app.h"

int main(int argc, char** argv) {
#ifdef _WIN32
  // Preserve output bytes for binary downloads and the MCP stream.
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  return naim::cli::CliApp(std::cin, std::cout, std::cerr).Run(argc, argv);
}
