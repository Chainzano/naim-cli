#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "naim/cli/cli_app.h"
#include "naim/install/install/launcher_install_service.h"
#include "naim/security/crypto_utils.h"
#include "naim/state/sqlite_store.h"

namespace {

void Expect(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error("local_commands_tests: " + message);
  }
}

// An empty folder, and the program with files in it.
class Computer final {
 public:
  Computer()
      : folder(std::filesystem::temp_directory_path() /
               ("naim-cli-local-" + std::to_string(getpid()))),
        db((folder / "controller.sqlite").string()) {
    std::filesystem::create_directories(folder);
  }
  ~Computer() {
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
  }

  int Run(const std::vector<std::string>& arguments) {
    std::vector<const char*> argv{"naim-cli"};
    for (const auto& argument : arguments) {
      argv.push_back(argument.c_str());
    }
    std::istringstream in;
    std::ostringstream app_output;
    std::ostringstream app_error;
    std::ostringstream service_output;
    // The services of the library write to the standard output.
    auto* before = std::cout.rdbuf(service_output.rdbuf());
    const int code = naim::cli::CliApp(in, app_output, app_error)
                         .Run(static_cast<int>(argv.size()), argv.data());
    std::cout.rdbuf(before);
    out = service_output.str() + app_output.str();
    error = app_error.str();
    return code;
  }

  std::string Write(const std::string& name, const std::string& text) const {
    const auto path = folder / name;
    std::ofstream(path) << text;
    return path.string();
  }

  const std::filesystem::path folder;
  const std::string db;
  std::string out;
  std::string error;
};

void TestFirstAdministrator() {
  Computer computer;
  const auto key = computer.Write(
      "id.pub",
      "ssh-ed25519 "
      "AAAAC3NzaC1lZDI1NTE5AAAAIAABAgMEBQYHCAkKCwwNDg8QERITFBUWFxgZGhscHR4f admin@example\n");
  Expect(computer.Run({"access", "bootstrap", "anna", "--ssh-key", key, "--db", computer.db}) == 2,
         "a missing database is not a wrong command");
  Expect(computer.Run({"db", "init", "--db", computer.db}) == 0, "no database: " + computer.error);

  const auto private_key = computer.Write("id", "-----BEGIN OPENSSH PRIVATE KEY-----\n");
  Expect(computer.Run({"access", "bootstrap", "anna", "--ssh-key", private_key, "--db",
                       computer.db}) == 1,
         "a private key is accepted");
  Expect(naim::ControllerStore(computer.db).LoadUserCount() == 0,
         "a wrong key leaves a user without a key");

  Expect(computer.Run({"access", "bootstrap", "anna", "--ssh-key", key, "--db", computer.db}) == 0,
         "no administrator: " + computer.error);
  Expect(computer.out.contains("SHA256:") && computer.out.contains("naim-cli login anna"),
         "the next step is missing: " + computer.out);
  naim::ControllerStore store(computer.db);
  const auto users = store.LoadUsers();
  Expect(users.size() == 1 && users.front().role == "admin" &&
             store.LoadActiveUserSshKeys(users.front().id).size() == 1,
         "the administrator has no key");

  Expect(computer.Run({"access", "bootstrap", "boris", "--ssh-key", key, "--db", computer.db}) ==
             1,
         "a second first administrator");
  Expect(store.LoadUserCount() == 1, "the refused command adds a user");
}

void TestNodeConnect() {
  Computer computer;
  const auto key = computer.Write("node.pub", naim::GenerateSigningKeypair().public_key_base64);
  Expect(computer.Run({"node", "connect", "n1", "--public-key", key, "--db", computer.db}) == 2 &&
             !std::filesystem::exists(computer.db),
         "the command makes a database");
  Expect(computer.Run({"db", "init", "--db", computer.db}) == 0, "no database: " + computer.error);
  Expect(computer.Run({"node", "connect", "n1", "--public-key", key, "--db", computer.db,
                       "--transport", "up"}) == 2,
         "a wrong transport is accepted");
  Expect(computer.Run({"node", "connect", "n1", "--public-key", key, "--db", computer.db}) == 0,
         "no connection: " + computer.error);
  const auto node = naim::ControllerStore(computer.db).LoadRegisteredHost("n1");
  Expect(node && node->registration_state == "registered" && node->transport_mode == "out" &&
             node->status_message == "registered by naim-cli node connect",
         "wrong record of the node");
}

void TestNodeState() {
  Computer computer;
  const auto state = computer.folder.string();
  Expect(computer.Run({"node", "state", "show", "--state-root", state}) == 1 &&
             computer.error.contains("--node"),
         "a node without a name: " + computer.error);
  Expect(computer.Run({"node", "state", "show", "--node", "n1", "--state-root", state}) == 0,
         "no state: " + computer.error);
  const auto config = computer.Write(
      "config.toml", "[hostd]\nnode_name = \"n2\"\nstate_root = \"" + state + "\"\n");
  Expect(computer.Run({"node", "state", "show", "--config", config}) == 0 &&
             computer.out.contains("n2"),
         "the configuration file is not used: " + computer.out + computer.error);
  Expect(computer.Run({"node", "restore", "--node", "n1"}) == 2, "a restoration without a phase");
  const auto empty = computer.Write("onboarding.key", "");
  Expect(computer.Run({"node", "run", "--node", "n1", "--onboarding-key-file", empty}) == 1 &&
             computer.error.contains("has no key"),
         "an empty key is accepted: " + computer.error);
}

std::string Read(const std::filesystem::path& path) {
  std::ifstream file(path);
  return {std::istreambuf_iterator<char>(file), {}};
}

void TestNodeInstall() {
  Computer computer;
  const auto path = [&](const char* name) { return (computer.folder / name).string(); };
  const std::vector<std::string> files{"--config",      path("config.toml"),
                                       "--state-root",  path("state"),
                                       "--log-root",    path("log"),
                                       "--systemd-dir", path("units"),
                                       "--skip-systemctl"};
  const auto install = [&](std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"node", "install"});
    arguments.insert(arguments.end(), files.begin(), files.end());
    return computer.Run(arguments);
  };
  Expect(install({"--role", "compute"}) == 1 && computer.error.contains("--controller") &&
             !std::filesystem::exists(path("units")),
         "a node without a control node: " + computer.error);
  Expect(install({"--role", "worker"}) == 2, "an unknown role is accepted");

  Expect(install({"--role", "control,compute,connector", "--node", "n1", "--internal-listen-host",
                  "127.0.0.1", "--compose-mode", "skip", "--connector-port", "18399",
                  "--inventory-scan-interval-sec", "77", "--managed-disk-trim-interval-sec", "88",
                  "--mcp-allowed-hosts", "naim.example, 10.0.0.5", "--mcp-allowed-origins",
                  "https://app.example"}) == 0,
         "no installation: " + computer.error);
  const auto config = Read(path("config.toml"));
  for (const auto* line : {"compose_mode = \"skip\"", "listen_port = 18399", "roles = \"compute\"",
                           "inventory_scan_interval_sec = 77",
                           "managed_disk_trim_interval_sec = 88"}) {
    Expect(config.contains(line), "the configuration has not " + std::string(line));
  }
  Expect(install({"--role", "control,compute,connector", "--mcp-allowed-hosts", "a\"\nUser=b"}) == 1 &&
             computer.error.contains("--mcp-allowed-hosts"),
         "a list of hosts changes the service: " + computer.error);
  Expect(install({"--role", "connector"}) == 1 && computer.error.contains("role control") &&
             Read(path("config.toml")) == config,
         "an installation removes the role control: " + computer.error);
  Expect(install({"--role", "control,storage,connector"}) == 1 &&
             computer.error.contains("role compute") && Read(path("config.toml")) == config,
         "an installation removes the role compute: " + computer.error);
  Expect(install({"--role", "control,compute,connector", "--transport", "in"}) == 1 &&
             computer.error.contains("--transport"),
         "an option without effect is accepted: " + computer.error);
  const auto unit = [&](const char* name) { return Read(computer.folder / "units" / name); };
  const auto end = " --config " + path("config.toml") + "\n";
  Expect(unit("naim-node-controller.service").contains(" node run --role control" + end) &&
             unit("naim-node-hostd.service").contains(" node run" + end) &&
             unit("naim-server-connector.service").contains(" node run --role connector" + end) &&
             unit("naim-node-host-restore.service")
                 .contains(" node restore --phase storage" + end),
         "wrong services");
  Expect(unit("naim-node-controller.service")
                 .contains("\nEnvironment=\"NAIM_MCP_ALLOWED_HOSTS=naim.example, 10.0.0.5\"\n") &&
             unit("naim-node-controller.service")
                 .contains("\nEnvironment=\"NAIM_MCP_ALLOWED_ORIGINS=https://app.example\"\n"),
         "the service has no addresses for MCP");
  const auto node =
      naim::ControllerStore(path("state/controller.sqlite")).LoadRegisteredHost("n1");
  Expect(node && node->registration_state == "registered", "the local node is not registered");
  Expect(computer.Run({"node", "state", "show", "--config", path("config.toml")}) == 0 &&
             computer.out.contains("n1"),
         "the node cannot read its configuration: " + computer.error);
  Expect(computer.Run({"node", "run", "--role", "control", "--config", path("missing")}) == 1,
         "a server without a configuration");
  Expect(computer.Run({"node", "run", "--node", "n1"}) == 1 &&
             computer.error.contains("address of the control node"),
         "an agent without a control node: " + computer.error);
}

void TestConnectorInstall() {
  Computer computer;
  const auto path = [&](const char* name) { return (computer.folder / name).string(); };
  const auto install = [&](const std::string& config) {
    return computer.Run({"node", "install", "--role", "connector", "--connector-host", "127.0.0.2",
                         "--connector-port", "18398", "--config", config, "--state-root",
                         path("state"), "--log-root", path("log"), "--systemd-dir", path("units"),
                         "--skip-systemctl"});
  };
  Expect(install(path("node.conf")) == 1 && computer.error.contains(".toml"),
         "a configuration file that the node cannot read: " + computer.error);
  Expect(install(path("node.toml")) == 0, "no installation: " + computer.error);
  const auto config = Read(path("node.toml"));
  Expect(config.contains("listen_host = \"127.0.0.2\"") && config.contains("listen_port = 18398"),
         "wrong address of the connector: " + config);

  const auto restoration = computer.folder / "units" / "naim-node-host-restore.service";
  std::ofstream(restoration) << "[Unit]\n";
  const naim::launcher::InstallLayoutResolver layout;
  const naim::launcher::ProcessRunner programs;
  naim::launcher::LauncherInstallService(layout, programs)
      .ServiceCommand("uninstall", "connector",
                      naim::launcher::LauncherCommandLine(
                          {"--systemd-dir", path("units"), "--skip-systemctl"}));
  Expect(std::filesystem::exists(restoration) &&
             !std::filesystem::exists(computer.folder / "units" / "naim-server-connector.service"),
         "the removal of the connector removes the service of another role");
}

}  // namespace

int local_commands_tests() {
  TestFirstAdministrator();
  TestNodeConnect();
  TestNodeState();
  TestNodeInstall();
  TestConnectorInstall();
  return 0;
}
