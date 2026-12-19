#include <iostream>

#include "naim/cli/cli_app.h"

int main(int argc, char** argv) {
  return naim::cli::CliApp(std::cin, std::cout, std::cerr).Run(argc, argv);
}
