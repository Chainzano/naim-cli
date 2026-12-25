#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "naim/cli/cli_app.h"
#include "naim/cli/private_file.h"
#include "test_environment.h"
#include "naim/host/app/hostd_desired_state_path_support.h"
#include "naim/host/app/hostd_local_state_path_support.h"
#include "naim/host/app/hostd_local_state_repository.h"
#include "naim/install/install/launcher_install_service.h"
#include "naim/security/crypto_utils.h"
#include "naim/state/demo_state.h"
#include "naim/state/sqlite_store.h"
#include "naim/state/state_json.h"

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
               ("naim-cli-local-" + std::to_string(cli_test::ProcessId()))),
        db((folder / "controller.sqlite").string()) {
    std::filesystem::create_directories(folder);
    // An installation must not write to the folders of this computer, also for root.
    cli_test::Set("NAIM_INSTALL_ROOT", (folder / "root").string().c_str());
    std::filesystem::create_directories(folder / "root");
  }
  ~Computer() {
    cli_test::Clear("NAIM_INSTALL_ROOT");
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

// The answer of a command with --output json.
nlohmann::json Answer(Computer& computer, std::vector<std::string> arguments) {
  arguments.insert(arguments.begin(), {"--output", "json"});
  const int code = computer.Run(arguments);
  Expect(code == 0, arguments.back() + " fails: " + computer.error);
  return nlohmann::json::parse(computer.out);
}

std::string Read(const std::filesystem::path& path) {
  std::ifstream file(path);
  return {std::istreambuf_iterator<char>(file), {}};
}

void TestJsonAnswers() {
  Computer computer;
  const auto path = [&](const char* name) { return (computer.folder / name).string(); };
  Expect(Answer(computer, {"db", "init", "--db", computer.db}) ==
             nlohmann::json({{"db", computer.db}}),
         "wrong answer of db init");
  const auto key = computer.Write("node.pub", naim::GenerateSigningKeypair().public_key_base64);
  Expect(Answer(computer,
                {"node", "connect", "n1", "--public-key", key, "--db", computer.db}) ==
             nlohmann::json({{"node", "n1"}, {"registration_state", "registered"}}),
         "wrong answer of node connect");
  const auto issued = Answer(computer, {"access", "key", "issue", "--db", computer.db, "--name",
                                        "a", "--scopes", "controller:read", "--expires-in-sec",
                                        "60"});
  Expect(issued.contains("secret") && computer.out.contains("\n  \"id\""),
         "wrong answer of access key issue");

  const std::vector<std::string> node{"--node", "n1", "--state-root", path("state")};
  const auto with_node = [&](std::vector<std::string> arguments) {
    arguments.insert(arguments.end(), node.begin(), node.end());
    return arguments;
  };
  const auto state = Answer(computer, with_node({"node", "state", "show"}));
  Expect(state.at("node") == "n1" && state.at("state").is_null() &&
             state.at("applied_generation").is_null(),
         "wrong answer of node state show: " + state.dump());
  Expect(Answer(computer, with_node({"node", "runtime", "status"})).at("runtime_status").is_null(),
         "wrong answer of node runtime status");
  auto plan = with_node({"--output", "json", "node", "state", "plan", "--db", computer.db});
  Expect(computer.Run(plan) == 1 && computer.out.empty() &&
             computer.error.contains("no desired state"),
         "a plan without a wanted state: " + computer.out);

  naim::ControllerStore store(computer.db);
  store.ReplaceDesiredState(naim::BuildDemoState(), 1);
  const auto work = Answer(computer, {"node", "state", "plan", "--db", computer.db, "--node",
                                      "node-a", "--state-root", path("state"), "--artifacts-root",
                                      path("artifacts"), "--storage-root", path("storage")});
  Expect(work.at("node") == "node-a" && work.at("desired_generation") == 1 &&
             work.at("applied_generation").is_null() && !work.at("operations").empty() &&
             work.at("operations").front().contains("kind"),
         "wrong answer of node state plan: " + work.dump());
  // An adoption compares the files of the plane, and this computer has none.
  const int adopt = computer.Run({"--output", "json", "node", "state", "adopt", "--db", computer.db,
                                  "--node", "node-a", "--state-root", path("state"),
                                  "--artifacts-root", path("artifacts"), "--storage-root",
                                  path("storage")});
  Expect(adopt == 1 && computer.out.empty() && computer.error.contains("adoption"),
         "an adoption without the files of the plane: " + computer.out + computer.error);

  const auto connector =
      Answer(computer, {"node", "install", "--role", "connector", "--config", path("node.toml"),
                        "--state-root", path("state"), "--log-root", path("log"),
                        "--systemd-dir", path("units"), "--skip-systemctl"});
  Expect(connector.at("service") == "naim-server-connector.service" && !connector.contains("node"),
         "wrong answer of node install: " + connector.dump());
}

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
                       computer.db}) == 2,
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

void TestAccessKey() {
  Computer computer;
  const std::vector<std::string> key{"--db", computer.db, "--name", "release"};
  const auto run = [&](const std::string& action, std::vector<std::string> options) {
    std::vector<std::string> arguments{"access", "key", action};
    arguments.insert(arguments.end(), key.begin(), key.end());
    arguments.insert(arguments.end(), options.begin(), options.end());
    return computer.Run(arguments);
  };
  const std::vector<std::string> good{"--scopes", "controller:read,planes:write",
                                      "--expires-in-sec", "600"};
  Expect(run("issue", good) == 2 && !std::filesystem::exists(computer.db),
         "the command makes a database");
  Expect(computer.Run({"db", "init", "--db", computer.db}) == 0, "no database: " + computer.error);
  for (const char* lifetime : {"0", "59", "7201", "x"}) {
    Expect(run("issue", {"--scopes", "controller:read", "--expires-in-sec", lifetime}) == 2,
           std::string("a key with the life ") + lifetime);
  }
  for (const char* scopes : {"root:all", "", ",controller:read"}) {
    Expect(run("issue", {"--scopes", scopes, "--expires-in-sec", "600"}) == 2,
           "wrong scopes are accepted: " + std::string(scopes));
  }
  Expect(computer.Run({"access", "key", "issue", "--db", computer.db, "--name", "key-1",
                       "--scopes", "controller:read", "--expires-in-sec", "600"}) == 2,
         "a wrong name is accepted");

  Expect(run("issue", good) == 0, "no key: " + computer.error);
  const auto issued = nlohmann::json::parse(computer.out);
  const auto secret = issued.at("secret").get<std::string>();
  naim::ControllerStore store(computer.db);
  const auto hash = naim::ComputeSha256Hex(secret);
  const auto account = store.LoadActiveServiceAccountByTokenHash(hash);
  Expect(account && account->name == "release" && issued.at("expires_at") == account->expires_at &&
             account->expires_at < "2099" && issued.at("scopes").size() == 2,
         "the key does not open the control node: " + issued.at("name").dump());
  Expect(run("issue", good) == 1, "a second key with the same name");

  Expect(run("revoke", {}) == 0 && !store.LoadActiveServiceAccountByTokenHash(hash),
         "the key is not revoked: " + computer.error);
  const auto revoked = computer.out;
  Expect(run("revoke", {}) == 0 && computer.out == revoked, "a second revocation is not the same");
  Expect(computer.Run({"access", "key", "revoke", "--db", computer.db, "--name", "no"}) == 1,
         "an unknown key is revoked");
  const auto events = store.LoadAuthAuditEvents();
  Expect(events.size() == 2 && events.front().event_type == "access_key.revoke" &&
             events.back().event_type == "access_key.issue",
         "the audit log does not have the two changes");
  for (const auto& event : events) {
    Expect(!event.detail_json.contains(secret), "the audit log has the secret");
  }
}

void TestAccessGrant() {
  Computer computer;
  const auto path = [&](const char* name) { return (computer.folder / name).string(); };
  computer.Write("node.pub", R"(-----BEGIN PUBLIC KEY-----
MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAyax6X+iZkIuU1z1qY+2x
H6g6CkU4dXHVN9tDOdvJ56ww9F/XO+2+JmSL3EF5VQr+kVf5zoxdIqxKCnG5WtC9
79cHCFAbAlxbePlkTbO/wD73uruz2KaaO9LvvpN6H4IX+YOEhEbTHSSJdcsQlBBC
E+BGRyb0rf3Z7DjUgUzO0dl4M+lruaUoQdn2iz1QZ+dNizxmIPMQfZQgAyymM6do
cp/KigXUcJPzZdzrFd1HjeXbrTzms7rvLSPG1wr6nJs9Q4VMceaZU9NDMu1wyovx
pXBOt+h504ntwf7KJ6jQd6fQaDHB0WlmYsj8VkLVhTRlXsr9l3Lc/LBQjQhsZOlv
AwIDAQAB
-----END PUBLIC KEY-----
)");
  const auto accounts = computer.Write(
      "accounts.json",
      R"([{"name": "product-runtime", "plane_name": "product", "scopes": ["plane:access"]}])");
  const auto output = path("install/grant.json");
  const std::string plan(64, 'a');
  // Runs the command with good values, except for the changes.
  const auto issue = [&](const std::map<std::string, std::string>& changes) {
    std::map<std::string, std::string> options{{"--db", computer.db},
                                               {"--plan-fingerprint", plan},
                                               {"--node-public-key", path("node.pub")},
                                               {"--accounts", accounts},
                                               {"--output", output},
                                               {"--expires-in", "600"}};
    for (const auto& [name, value] : changes) {
      options[name] = value;
    }
    std::vector<std::string> arguments{"access", "grant", "issue"};
    for (const auto& [name, value] : options) {
      arguments.insert(arguments.end(), {name, value});
    }
    return computer.Run(arguments);
  };
  Expect(issue({}) == 2 && !std::filesystem::exists(computer.db), "the command makes a database");
  Expect(computer.Run({"db", "init", "--db", computer.db}) == 0, "no database: " + computer.error);
  naim::ControllerStore store(computer.db);

  const auto no_accounts = computer.Write("no-accounts.json", "[]");
  const auto wrong_scope =
      computer.Write("wrong-scope.json", R"([{"name": "product-runtime", "scopes": ["root:all"]}])");
  const std::vector<std::pair<std::string, std::string>> wrong_options{
      {"--plan-fingerprint", std::string(64, 'A')},
      {"--plan-fingerprint", std::string(63, 'a')},
      {"--node-public-key", accounts},
      {"--node-public-key", path("no.pub")},
      {"--accounts", path("node.pub")},
      {"--accounts", no_accounts},
      {"--accounts", wrong_scope},
      {"--expires-in", "299"},
      {"--expires-in", "3601"},
  };
  for (const auto& [name, value] : wrong_options) {
    Expect(issue({{name, value}}) == 2 && !std::filesystem::exists(output),
           "a wrong value is accepted: " + name + " " + value);
  }
  Expect(store.LoadInstallationGrants(true).empty(), "a wrong command makes a grant");

  Expect(issue({}) == 0, "no grant: " + computer.error);
  const auto answer = nlohmann::json::parse(computer.out);
  const auto text = Read(output);
  const auto grant = nlohmann::json::parse(text);
  const auto token = grant.at("token").get<std::string>();
  Expect(answer == nlohmann::json({{"id", grant.at("id")},
                                   {"output", output},
                                   {"expires_at", grant.at("expires_at")},
                                   {"status", "created"}}),
         "wrong answer of access grant issue: " + computer.out);
  Expect(grant.at("schema") == "naim.installation-grant.v1" &&
             grant.at("plan_fingerprint") == plan && grant.at("token_visible_once") == true &&
             grant.at("node_key_fingerprint") == naim::ComputeSha256Hex(Read(path("node.pub"))) &&
             grant.at("accounts").at(0).at("plane_name") == "product",
         "wrong file of the grant");
  naim::cli::PrivateFile::Check(output);
  const auto record =
      store.LoadActiveInstallationGrantByTokenHash(naim::ComputeSha256Hex(token));
  Expect(record && grant.at("id") == record->id, "the token does not open the grant");
  const auto events = store.LoadAuthAuditEvents();
  Expect(events.size() == 1 && events.front().event_type == "installation_grant.create" &&
             !events.front().detail_json.contains(token),
         "wrong audit log of the grant");

  Expect(issue({}) == 2 && Read(output) == text && store.LoadInstallationGrants(true).size() == 1,
         "the command replaces a file: " + computer.error);
}

void TestNodeReleaseQueue() {
  Computer computer;
  Expect(computer.Run({"db", "init", "--db", computer.db}) == 0, "no database: " + computer.error);
  const auto queue = [&](const std::string& images) {
    const auto manifest =
        computer.Write("manifest.json", R"({"tag": "r1", "images": )" + images + "}");
    return computer.Run(
        {"nodes", "release", "queue", "--db", computer.db, "--manifest", manifest});
  };
  Expect(queue(R"({"web-ui": "web-ui:1"})") == 1 && computer.error.contains("naim-cli"),
         "a manifest without an image for nodes: " + computer.error);
  Expect(queue(R"({"naim-cli": "naim-cli:1"})") == 0 &&
             nlohmann::json::parse(computer.out).at("cli_image") == "naim-cli:1",
         "the release is not queued: " + computer.error);
  const auto text = computer.Write("manifest.txt", "tag: r1");
  for (const auto& wrong : {text, computer.db + ".no", std::string()}) {
    Expect(computer.Run({"nodes", "release", "queue", "--db", computer.db, "--manifest", wrong}) ==
               2,
           "a manifest that is not JSON is accepted: " + wrong);
  }
  std::istringstream manifest(R"({"tag": "r2", "images": {"naim-cli": "naim-cli:2"}})");
  auto* before = std::cin.rdbuf(manifest.rdbuf());
  const int code =
      computer.Run({"nodes", "release", "queue", "--db", computer.db, "--manifest", "-"});
  std::cin.rdbuf(before);
  Expect(code == 0 && nlohmann::json::parse(computer.out).at("release_tag") == "r2",
         "the manifest of the standard input is not queued: " + computer.error);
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

// The state on the disk has the tokens of the plane, and the answer does not.
void TestNodeStateHasNoToken() {
  Computer computer;
  auto state = naim::BuildDemoState();
  state.instances.at(0).environment = {{"NAIM_PLANE_RUNTIME_TOKEN", "secret-1"},
                                       {"NAIM_SKILL_RUNNER_TOKEN", "secret-2"},
                                       {"PUBLIC", "shown"}};
  const naim::hostd::HostdLocalStatePathSupport paths;
  const naim::hostd::HostdLocalStateRepository repository(paths);
  const auto& node = state.instances.at(0).node_name;
  const auto folder = computer.folder.string();
  repository.SaveLocalAppliedState(folder, node, state, state.plane_name);
  const auto applied = repository.LoadLocalAppliedState(folder, node);
  Expect(applied && applied->instances.at(0).environment.contains("NAIM_PLANE_RUNTIME_TOKEN"),
         "the applied state has no token");
  Expect(computer.Run({"--output", "json", "node", "state", "show", "--node", node, "--state-root",
                       folder}) == 0 &&
             computer.out.contains("shown") && !computer.out.contains("secret-"),
         "the answer has a token of the plane, or no state: " + computer.error);
}

// Only the state on the disk has the tokens of the plane. This is no work.
void TestPlanOfUnchangedPlane() {
  Computer computer;
  const auto storage = (computer.folder / "storage").string();
  const auto state = naim::BuildDemoState();
  const auto node = state.instances.at(0).node_name;
  const auto folder = computer.folder.string();
  naim::ControllerStore store(computer.db);
  store.Initialize();
  store.ReplaceDesiredState(state, 1);
  const std::vector<std::string> plan{
      "node", "state",          "plan",   "--db",         computer.db, "--node",
      node,   "--storage-root", storage,  "--state-root", folder,      "--artifacts-root",
      folder};
  const naim::hostd::HostdLocalStatePathSupport paths;
  const naim::hostd::HostdLocalStateRepository repository(paths);
  auto applied = naim::SliceDesiredStateForNode(
      naim::hostd::HostdDesiredStatePathSupport().RebaseStateForRuntimeRoot(
          *store.LoadDesiredState(), storage, std::nullopt),
      node);
  applied.instances.at(0).environment["NAIM_PLANE_RUNTIME_TOKEN"] = "secret-1";
  repository.SaveLocalAppliedState(folder, node, applied, applied.plane_name);
  const auto work = Answer(computer, plan);
  Expect(work.at("operations").empty(), "an unchanged plane has work: " + work.dump());
  Expect(computer.Run(plan) == 0 && computer.out.contains("host-plans") &&
             !computer.out.contains("- ["),
         "the text shows work for an unchanged plane: " + computer.out);
}

void TestNodeState() {
  Computer computer;
  const auto state = computer.folder.string();
  Expect(computer.Run({"node", "state", "show", "--state-root", state}) == 2 &&
             computer.error.contains("--node"),
         "a node without a name: " + computer.error);
  Expect(computer.Run({"node", "state", "show", "--node", "n1", "--state-root", state}) == 0,
         "no state: " + computer.error);
  const auto config = computer.Write(
      "config.toml", "[hostd]\nnode_name = \"n2\"\nstate_root = \"" +
                         computer.folder.generic_string() + "\"\n");
  Expect(computer.Run({"node", "state", "show", "--config", config}) == 0 &&
             computer.out.contains("n2"),
         "the configuration file is not used: " + computer.out + computer.error);
  Expect(computer.Run({"node", "restore", "--node", "n1"}) == 2, "a restoration without a phase");
  const auto empty = computer.Write("onboarding.key", "");
  Expect(computer.Run({"node", "run", "--node", "n1", "--onboarding-key-file", empty}) == 2 &&
             computer.error.contains("has no key"),
         "an empty key is accepted: " + computer.error);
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
  Expect(install({"--role", "compute"}) == 2 && computer.error.contains("--controller") &&
             !std::filesystem::exists(path("units")),
         "a node without a control node: " + computer.error);
  Expect(install({"--role", "worker"}) == 2, "an unknown role is accepted");
  for (const auto& key : {std::string(), path("no.key"), computer.Write("empty.key", "\n")}) {
    Expect(install({"--controller", "http://127.0.0.1:1", "--role", "compute", "--node", "n1",
                    "--onboarding-key-file", key}) == 2 &&
               !std::filesystem::exists(path("units")),
           "a file without a key is accepted: " + key);
  }

  Expect(install({"--role", "control,compute,connector", "--node", "n1", "--internal-listen-host",
                  "127.0.0.1", "--compose-mode", "skip", "--connector-port", "18399",
                  "--inventory-scan-interval-sec", "77", "--managed-disk-trim-interval-sec", "88",
                  "--mcp-allowed-hosts", "naim.example, 10.0.0.5", "--mcp-allowed-origins",
                  "https://app.example"}) == 0,
         "no installation: " + computer.error);
  Expect(computer.out.contains("node_security=files written") &&
             std::filesystem::exists(computer.folder / "root/etc/apparmor.d/naim-skill-runner"),
         "the installation does not tell the state of the isolation files: " + computer.out);
  const auto config = Read(path("config.toml"));
  for (const auto* line : {"compose_mode = \"skip\"", "listen_port = 18399", "roles = \"compute\"",
                           "inventory_scan_interval_sec = 77",
                           "managed_disk_trim_interval_sec = 88"}) {
    Expect(config.contains(line), "the configuration has not " + std::string(line));
  }
  Expect(install({"--role", "control,compute,connector", "--mcp-allowed-hosts",
                  "a\"\nUser=b"}) == 2 &&
             computer.error.contains("--mcp-allowed-hosts"),
         "a list of hosts changes the service: " + computer.error);
  Expect(install({"--role", "connector"}) == 2 && computer.error.contains("role control") &&
             Read(path("config.toml")) == config,
         "an installation removes the role control: " + computer.error);
  Expect(install({"--role", "control,storage,connector"}) == 2 &&
             computer.error.contains("role compute") && Read(path("config.toml")) == config,
         "an installation removes the role compute: " + computer.error);
  Expect(install({"--role", "control,compute,connector", "--transport", "in"}) == 2 &&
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
  Expect(computer.Run({"node", "run", "--role", "control", "--config", path("missing")}) == 2,
         "a server without a configuration");
  Expect(computer.Run({"node", "run", "--node", "n1"}) == 2 &&
             computer.error.contains("address of the control node"),
         "an agent without a control node: " + computer.error);
}

void TestNodeSecurity() {
  Computer computer;
  const auto root = (computer.folder / "host").string();
  Expect(computer.Run({"node", "security", "--host-root", root}) == 2 &&
             computer.error.contains(root),
         "a missing root folder is accepted: " + computer.error);
  std::filesystem::create_directories(root);
  Expect(computer.Run({"node", "security", "--host-root", root}) == 1 &&
             computer.error.contains("sys/module"),
         "an unknown state of AppArmor is accepted: " + computer.error);
  const auto enabled = computer.folder / "host/sys/module/apparmor/parameters/enabled";
  std::filesystem::create_directories(enabled.parent_path());
  std::ofstream(enabled) << "N\n";
  Expect(Answer(computer, {"node", "security", "--host-root", root}).at("node_security") ==
                 "apparmor_off" &&
             std::filesystem::exists(computer.folder /
                                     "host/usr/lib/naim/security/runtime-network.py"),
         "no files for the isolation of containers");
  std::ofstream(enabled) << "Y\n";
  Expect(computer.Run({"node", "security", "--host-root", root}) == 1 &&
             computer.error.contains("apparmor_parser"),
         "AppArmor without its parser is accepted: " + computer.error);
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
  Expect(install(path("node.conf")) == 2 && computer.error.contains(".toml"),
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
      .ControlServices("uninstall", "connector",
                       {.systemd_dir = path("units"), .skip_systemctl = true});
  Expect(std::filesystem::exists(restoration) &&
             !std::filesystem::exists(computer.folder / "units" / "naim-server-connector.service"),
         "the removal of the connector removes the service of another role");
}

}  // namespace

int local_commands_tests() {
  TestJsonAnswers();
  TestFirstAdministrator();
  TestAccessKey();
  TestAccessGrant();
  TestNodeReleaseQueue();
  TestNodeConnect();
  TestNodeState();
  TestNodeStateHasNoToken();
  TestPlanOfUnchangedPlane();
  TestNodeInstall();
  TestNodeSecurity();
  TestConnectorInstall();
  return 0;
}
