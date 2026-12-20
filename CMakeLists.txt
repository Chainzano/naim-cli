# naim-cli: the command line program of NAIM.
#
#   naim-cli-core   all logic of the program except the entry point.
#   naim-cli        thin executable (main.cpp).
#   naim-cli-tests  all src/*_tests.cpp.
#
# The library comes from its package image (naim/libnaim-dev) or from a build
# folder of naim-node. See scripts/build-with-library.sh.
cmake_minimum_required(VERSION 3.22)
project(naim-cli LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# A release gives 0.3.<commits>. The releases of naim-node were 0.2.<commits>.
set(NAIM_CLI_VERSION "0.3.0" CACHE STRING "Version of naim-cli")

find_package(Naim CONFIG REQUIRED COMPONENTS Client Operations Api Host Install Connector)
find_package(CLI11 CONFIG REQUIRED)
# Private libraries are next to the program in the image.
include("${Naim_DIR}/runtime-library-paths.cmake")

file(GLOB_RECURSE NAIM_CLI_CORE_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
set(NAIM_CLI_TEST_SOURCES ${NAIM_CLI_CORE_SOURCES})
list(FILTER NAIM_CLI_CORE_SOURCES EXCLUDE REGEX "_tests\\.cpp$")
list(FILTER NAIM_CLI_TEST_SOURCES INCLUDE REGEX "_tests\\.cpp$")

add_library(naim-cli-core STATIC ${NAIM_CLI_CORE_SOURCES})
target_include_directories(naim-cli-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(
  naim-cli-core
  PUBLIC
    Naim::Client
    Naim::Operations
    Naim::Api
    Naim::Host
    Naim::Install
    Naim::Connector
  PRIVATE
    CLI11::CLI11
)
set_source_files_properties(src/cli_app.cpp PROPERTIES
  COMPILE_DEFINITIONS "NAIM_CLI_VERSION=\"${NAIM_CLI_VERSION}\"")
naim_enable_strict_warnings(naim-cli-core)

add_executable(naim-cli main.cpp)
target_link_libraries(naim-cli PRIVATE naim-cli-core)
naim_enable_strict_warnings(naim-cli)

include(CTest)
if(BUILD_TESTING)
  add_executable(naim-cli-tests tests/main.cpp ${NAIM_CLI_TEST_SOURCES})
  target_include_directories(naim-cli-tests PRIVATE "${NAIM_SHARE_DIR}/tests/include")
  target_link_libraries(naim-cli-tests PRIVATE naim-cli-core)
  naim_enable_strict_warnings(naim-cli-tests)
  foreach(source IN LISTS NAIM_CLI_TEST_SOURCES)
    get_filename_component(suite "${source}" NAME_WE)
    add_test(NAME "${suite}" COMMAND naim-cli-tests "${suite}")
    set_tests_properties("${suite}" PROPERTIES TIMEOUT 120)
  endforeach()

  # These tests start the program. mcp-stdio and node-record-script use files of
  # the library package.
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  get_filename_component(NAIM_LIBRARY_DIR "${NAIM_SHARE_DIR}/../../.." ABSOLUTE)
  add_test(NAME naim-cli-node COMMAND "${Python3_EXECUTABLE}" -I
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/naim_cli_node_tests.py" "$<TARGET_FILE:naim-cli>")
  add_test(NAME node-record-script COMMAND "${Python3_EXECUTABLE}" -I
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/node_record_script_tests.py" "$<TARGET_FILE:naim-cli>"
    "${NAIM_LIBRARY_DIR}/scripts/deploy/naim-node-record.py")
  add_test(NAME mcp-stdio COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp/stdio_tests.py" --cli "$<TARGET_FILE:naim-cli>")
  set_tests_properties(naim-cli-node node-record-script PROPERTIES TIMEOUT 180)
  set_tests_properties(mcp-stdio PROPERTIES TIMEOUT 120
    ENVIRONMENT "NAIM_SHARE_DIR=${NAIM_SHARE_DIR}")
endif()
