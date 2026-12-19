# Command line program of NAIM.
#
#   naim-cli-core   all logic of the program except the entry point. Most
#                   commands call a controller through Naim::Client. The
#                   commands for this computer use Naim::Api, Naim::Host and
#                   Naim::Install.
#   naim-cli        thin executable (main.cpp).
#
# The program is not a part of the Naim CMake package.

file(GLOB_RECURSE NAIM_CLI_CORE_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
list(FILTER NAIM_CLI_CORE_SOURCES EXCLUDE REGEX "_tests\\.cpp$")

add_library(naim-cli-core ${NAIM_CLI_CORE_SOURCES})
target_include_directories(naim-cli-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(
  naim-cli-core
  PUBLIC
    naim-client
    naim-operations
    naim-api
    naim-hostd-core
    naim-launcher-core
    naim-server-connector-core
  PRIVATE
    CLI11::CLI11
)
set_source_files_properties(src/cli_app.cpp PROPERTIES
  COMPILE_DEFINITIONS "NAIM_CLI_VERSION=\"${PROJECT_VERSION}\"")
naim_enable_strict_warnings(naim-cli-core)

add_executable(naim-cli main.cpp)
target_link_libraries(naim-cli PRIVATE naim-cli-core)
naim_enable_strict_warnings(naim-cli)
