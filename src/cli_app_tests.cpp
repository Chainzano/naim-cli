#include "naim/cli/cli_app.h"

#include <httplib.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "naim/cli/child_process.h"
#include "naim/cli/private_file.h"
#include "naim/cli/ssh_keygen.h"
#include "test_environment.h"
#include "naim/client/sha256.h"
#include "naim/operations/operation_registry.h"

namespace {

using nlohmann::json;

void Expect(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error("cli_app_tests: " + message);
  }
}

// Removes the variables that name a controller or a credential, until the end
// of the test.
class CleanEnvironment final {
 public:
  CleanEnvironment() {
    for (const auto* name :
         {"NAIM_CONTROLLER", "NAIM_CONTROLLER_SESSION_TOKEN", "NAIM_CONTROLLER_TOKEN",
          "NAIM_CONTROLLER_BEARER_TOKEN", "NAIM_CONTROLLER_COOKIE", "XDG_CONFIG_HOME"}) {
      const char* value = std::getenv(name);
      before_.emplace_back(name, value != nullptr ? std::optional<std::string>(value)
                                                  : std::nullopt);
      cli_test::Clear(name);
    }
    // The user can have a file with an address.
    cli_test::Set("XDG_CONFIG_HOME", "/nonexistent");
  }
  ~CleanEnvironment() {
    for (const auto& [name, value] : before_) {
      if (value) {
        cli_test::Set(name.c_str(), value->c_str());
      } else {
        cli_test::Clear(name.c_str());
      }
    }
  }

 private:
  std::vector<std::pair<std::string, std::optional<std::string>>> before_;
};

class Server final {
 public:
  Server() {
    const auto handler = [this](const httplib::Request& request, httplib::Response& response) {
      const std::lock_guard lock(mutex_);
      last_ = request;
      response.status = status;
      response.set_content(body, type);
    };
    server_.Get(".*", handler);
    server_.Post(".*", handler);
    server_.Delete(".*", handler);
    port_ = server_.bind_to_any_port("127.0.0.1");
    thread_ = std::thread([this] { server_.listen_after_bind(); });
    server_.wait_until_ready();
  }
  ~Server() {
    server_.stop();
    thread_.join();
  }
  std::string Address() const { return "127.0.0.1:" + std::to_string(port_); }
  httplib::Request Last() {
    const std::lock_guard lock(mutex_);
    return last_;
  }

  int status = 200;
  std::string body = "{}";
  std::string type = "application/json";

 private:
  std::mutex mutex_;
  httplib::Request last_;
  httplib::Server server_;
  int port_ = 0;
  std::thread thread_;
};

struct Result {
  int code = 0;
  std::string out;
  std::string error;
};

Result Run(const std::vector<std::string>& arguments, const std::string& input = {}) {
  std::vector<const char*> argv{"naim-cli"};
  for (const auto& argument : arguments) {
    argv.push_back(argument.c_str());
  }
  std::istringstream in(input);
  std::ostringstream out;
  std::ostringstream error;
  naim::cli::CliApp app(in, out, error);
  const int code = app.Run(static_cast<int>(argv.size()), argv.data());
  return {.code = code, .out = out.str(), .error = error.str()};
}

void TestCommandLine() {
  Expect(Run({"--help"}).code == 0 && Run({"--help"}).out.contains("op"), "there is no help");
  Expect(Run({"--version"}).code == 0 && !Run({"--version"}).out.empty(), "there is no version");
  for (const auto& wrong : std::vector<std::vector<std::string>>{
           {}, {"op"}, {"other"}, {"op", "run"}, {"op", "list", "--output", "xml"},
           {"op", "list", "--module", "other"}, {"op", "describe", "planes.other"},
           {"op", "run", "planes.list", "--timeout", "-1"}}) {
    const auto result = Run(wrong);
    Expect(result.code == 2 && result.out.empty() && !result.error.empty(),
           "a wrong command has the code " + std::to_string(result.code));
  }
}

void TestCatalog() {
  const auto& all = naim::operations::OperationRegistry::All();
  const auto list = json::parse(Run({"op", "list", "--output", "json"}).out);
  Expect(list.size() == all.size(), "the list does not have all operations");
  for (std::size_t at = 0; at < all.size(); ++at) {
    Expect(list[at].at("name") == all[at].name && list[at].at("input").is_object(),
           "the list has a wrong operation " + all[at].name);
    const auto text = Run({"op", "describe", all[at].name});
    Expect(text.code == 0 && text.out.contains(all[at].path), all[at].name + " has no text");
  }
  const auto planes = Run({"op", "list", "--module", "planes"}).out;
  Expect(planes.contains("planes.start") && !planes.contains("models.list"),
         "the list has another module");
  const auto quantize = Run({"op", "describe", "models.quantize"}).out;
  Expect(quantize.contains("Arguments in \"body\"") && quantize.contains("necessary"),
         "the text does not have the body: " + quantize);
  const auto forward =
      json::parse(Run({"op", "describe", "office.forward", "--output", "json"}).out).at("input");
  Expect(forward.at("properties").contains("path") && forward.at("properties").contains("method") &&
             forward.at("required") == json{"id", "path", "method"},
         "the schema has other arguments than the command: " + forward.dump());
}

void TestRun() {
  Server server;
  server.body = R"({"planes":[]})";
  const auto list =
      Run({"op", "run", "planes.list", "--controller", server.Address(), "--output", "json"});
  Expect(list.code == 0 && json::parse(list.out) == json{{"planes", json::array()}} &&
             server.Last().path == "/api/v1/planes" &&
             !server.Last().has_header("Authorization"),
         "wrong answer of planes.list: " + list.error);

  // A number is a text in a path and in a query.
  Run({"op", "run", "events.list", "--controller", server.Address(), "--args",
       R"({"query":{"limit":5}})"});
  Expect(server.Last().get_param_value("limit") == "5", "wrong query");

  const auto body = Run({"op", "run", "chat.memory.search", "--controller", server.Address(),
                         "--subject", "alice", "--args", "-"},
                        R"({"id":"a","body":{"query":"tea"}})");
  Expect(body.code == 0 && json::parse(server.Last().body) == json{{"query", "tea"}} &&
             server.Last().get_header_value("X-Naim-Subject-Id") == "alice",
         "wrong request from the standard input: " + body.error);

  // The answer can be another file than JSON.
  server.type = "text/plain";
  server.body = "a\nb";
  Expect(Run({"op", "run", "planes.list", "--controller", server.Address()}).out == "a\nb",
         "the answer is not the same");
}

void TestRefusals() {
  Server server;
  server.status = 403;
  for (const auto& [body, reason] : std::vector<std::pair<std::string, std::string>>{
           {R"({"error":{"message":"no access"}})", "no access"},
           {R"({"status":"x","message":"not now"})", "not now"},
           {R"({"error":"code"})", "code"},
           {R"({"other":1})", R"({"other":1})"},
           {"text", "text"},
           {R"({"message":"a\u001b[2Jb"})", "a [2Jb"}}) {
    server.body = body;
    const auto result = Run({"op", "run", "planes.list", "--controller", server.Address()});
    Expect(result.code == 1 && result.out.empty() &&
               result.error == "error: HTTP status 403: " + reason + "\n",
           "wrong refusal: " + result.error);
  }
  const auto none = Run({"op", "run", "planes.list", "--controller", "127.0.0.1:1"});
  Expect(none.code == 3 && none.out.empty(), "no answer has another code");

  // The program cannot write the answer.
  server.status = 200;
  std::istringstream in;
  std::ostream lost(nullptr);
  std::ostringstream error;
  const auto address = server.Address();
  const std::vector<const char*> command{"naim-cli",     "planes",       "list",
                                         "--controller", address.c_str()};
  naim::cli::CliApp app(in, lost, error);
  Expect(app.Run(static_cast<int>(command.size()), command.data()) == 3 &&
             error.str().contains("Cannot write"),
         "a lost answer is complete");
}

void TestStream() {
  Server server;
  server.type = "text/event-stream";
  server.body = "id: 7\nevent: office.state\ndata: {\"a\":1}\n\nevent: office.error\ndata: x\n\n";
  const std::vector<std::string> command{
      "op", "run", "office.stream", "--args", R"({"id":"a"})", "--controller", server.Address()};
  const auto complete = Run(command);
  Expect(complete.code == 1 && complete.error.contains("stream failure") &&
             complete.out == "{\"data\":{\"a\":1},\"event\":\"office.state\",\"id\":\"7\"}\n"
                             "{\"data\":\"x\",\"event\":\"office.error\",\"id\":\"7\"}\n",
         "wrong events: " + complete.out + complete.error);
  server.body = "data: 1\n\n";
  Expect(Run(command).code == 3, "a lost stream is complete");
  server.status = 404;
  server.type = "application/json";
  server.body = R"({"message":"no plane"})";
  Expect(Run(command).code == 1, "a refusal is a stream");

  server.status = 200;
  server.body = "{}";
  const auto wrong_type = Run(command);
  Expect(wrong_type.code == 3 && wrong_type.error.contains("did not return an event stream"),
         "a successful HTTP response without events is a complete stream");

  const std::vector<std::string> chat{
      "op", "run", "chat.stream", "--args", R"({"id":"a","body":{"messages":[]}})",
      "--controller", server.Address()};
  server.type = "text/event-stream";
  const std::string done = "event: done\ndata: [DONE]\n\n";
  server.body = "event: complete\ndata: {\"completion_status\":\"completed\"}\n\n" + done;
  Expect(Run(chat).code == 0, "a completed chat stream failed");
  server.body = "event: response.completed\ndata: {\"completion_status\":\"completed\"}\n\n" + done;
  Expect(Run(chat).code == 3, "a public completion without text succeeded");
  server.body = done;
  const auto missing_outcome = Run(chat);
  Expect(missing_outcome.code == 3 && missing_outcome.error.contains("before a completion event"),
         "a transport end marker was accepted without a completed chat reply");
  server.body = "event: complete\ndata: {\"completion_status\":\"incomplete_due_to_limits\","
                "\"stop_reason\":\"max_continuations_reached\"}\n\n" + done;
  const auto incomplete = Run(chat);
  Expect(incomplete.code == 3 && incomplete.out.contains("incomplete_due_to_limits") &&
             incomplete.error.contains("max_continuations_reached"),
         "an incomplete chat stream lost its outcome");
  server.body = "event: response.tool_required\ndata: {\"completion_status\":\"tool_required\"}\n\n" +
                done;
  const auto tool_request = Run(chat);
  Expect(tool_request.code == 0 && tool_request.out.contains("response.tool_required"),
         "a completed request for a client tool was lost");
  server.body = "event: response.failed\ndata: {\"error\":{\"code\":\"response_budget\"}}\n\n" + done;
  const auto refused = Run(chat);
  Expect(refused.code == 1 && refused.out.contains("response.failed") &&
             refused.error.contains("response_budget"),
         "a public response failure lost its outcome");
}

void TestArguments() {
  const auto refused = [](const std::string& operation, const std::string& arguments,
                          const std::string& text) {
    const auto result =
        Run({"op", "run", operation, "--controller", "127.0.0.1:1", "--args", arguments});
    Expect(result.code == 2 && result.error.contains(text),
           "wrong error for " + arguments + ": " + result.error);
  };
  refused("planes.get", "{", "not JSON");
  refused("planes.get", "[]", "not a JSON object");
  refused("planes.get", "@/nonexistent", "Cannot read the file");
  refused("planes.get", "{}", "'id' is missing");
  refused("planes.get", R"({"id":"a","other":1})", "no argument 'other'");
  refused("planes.get", R"({"id":"a","body":{}})", "no argument 'body'");
  refused("planes.get", R"({"id":"a","method":"PUT"})", "no argument 'method'");
  refused("planes.get", R"({"id":{"a":1}})", "'id' is not a text");
  refused("planes.get", R"({"id":12345678901234567890123})", "'id' is not a text");
  refused("events.list", R"({"query":[]})", "'query' is not an object");
  refused("events.list", R"({"query":{"limit":null}})", "'limit' is not a text");

  Server server;
  const auto forward = Run({"op", "run", "office.forward", "--controller", server.Address(),
                            "--args", R"({"id":"a","path":"goals/1","method":"GET"})"});
  Expect(forward.code == 0 && server.Last().path == "/api/v1/planes/a/office/goals/1",
         "wrong forwarded request: " + forward.error);
}

// The options of the program after a command, and commands below a command.
void TestCommands() {
  Server server;
  const std::vector<std::string> program{"--controller", server.Address(), "--output", "json"};
  const auto run = [&](std::vector<std::string> command) {
    command.insert(command.end(), program.begin(), program.end());
    return Run(command);
  };
  Expect(run({"planes", "start", "a"}).code == 0 && server.Last().method == "POST" &&
             server.Last().path == "/api/v1/planes/a/start",
         "wrong request of planes start");
  Expect(run({"models", "jobs"}).code == 0 && server.Last().method == "GET",
         "wrong parent command");
  Expect(run({"nodes", "assignments", "retry", "--id", "5"}).code == 0 && server.Last().method == "POST",
         "wrong command below a command");
  const auto before = server.Last().path;
  for (const auto& wrong : std::vector<std::vector<std::string>>{
           {"planes", "start"},
           {"nodes", "assignments", "retry", "--id", "5", "secret"},
           {"nodes", "assignments", "retry", "--id", "5", "--node", "secret"},
           {"models", "jobs", "delete", "a", "secret"},
           {"planes", "start", "a", "--other", "secret"},
           {"op", "list", "--output", "secret"},
           {"op", "list", "--timeout", "secret"},
           {"knowledge", "block", "delete", "a", "--reason=", "--service-id=secret"}}) {
    const auto result = run(wrong);
    Expect(result.code == 2 && result.out.empty() && !result.error.contains("secret"),
           "a wrong command is accepted: " + wrong.at(1) + " " + result.error);
  }
  Expect(server.Last().path == before, "a wrong command sent a request");
}

void TestConnection() {
  Server server;
  const auto none = Run({"op", "run", "planes.list"});
  Expect(none.code == 2 && none.error.contains("no controller address"), none.error);
  for (const auto* remote : {"naim.example.com", "10.0.0.1:18080", "127.example.com:1",
                             "localhost.example.com", "[::2]:1", "127.0.0.1.5", "127.0.0.999",
                             "127.1", "127.", "localhost."}) {
    const auto result = Run({"op", "run", "planes.list", "--controller", remote});
    Expect(result.code == 2 && result.error.contains("must start with https://"),
           std::string("an address without a scheme is accepted: ") + remote);
  }
  // The host of this address is example.com.
  const auto user = Run({"op", "run", "planes.list", "--controller", "localhost:1@example.com"});
  Expect(user.code == 2 && user.error.contains("not valid"), "an address has a user");
  for (const auto* local : {"localhost:1", "127.0.0.1:1", "[::1]:1", "http://127.0.0.1:1"}) {
    Expect(Run({"op", "run", "planes.list", "--controller", local}).code == 3,
           std::string("a local address is refused: ") + local);
  }

  cli_test::Set("NAIM_CONTROLLER", server.Address().c_str());
  cli_test::Set("NAIM_CONTROLLER_BEARER_TOKEN", "from-environment");
  Expect(Run({"op", "run", "planes.list"}).code == 0 &&
             server.Last().get_header_value("Authorization") == "Bearer from-environment",
         "the environment is not used");

  const auto file = std::filesystem::temp_directory_path() /
                    ("naim-cli-key-" + std::to_string(std::hash<std::thread::id>{}(
                                           std::this_thread::get_id())));
#ifdef _WIN32
  naim::cli::PrivateFile::Create(file, "from-file\n");
  Expect(naim::cli::ChildProcess::Run({"icacls.exe", file.string(), "/grant", "*S-1-1-0:(R)"}) == 0,
         "cannot give Everyone access to the test key");
  const auto open = Run({"op", "run", "planes.list", "--key-file", file.string()});
  Expect(open.code == 2 && open.error.contains("Windows file permissions"),
         "other users can read the key file: " + open.error);
  std::filesystem::remove(file);
  naim::cli::PrivateFile::Create(file, "from-file\n");
#else
  std::ofstream(file) << "from-file\n";
  using std::filesystem::perms;
  for (const auto rights : {perms::group_read, perms::others_read}) {
    std::filesystem::permissions(file, perms::owner_read | rights);
    const auto open = Run({"op", "run", "planes.list", "--key-file", file.string()});
    Expect(open.code == 2 && open.error.contains("chmod 600"),
           "other users can read the key file: " + open.error);
  }
  std::filesystem::permissions(file, perms::owner_read);
#endif
  const auto with_file = Run({"op", "run", "planes.list", "--key-file", file.string()});
  std::filesystem::remove(file);
  Expect(with_file.code == 0 &&
             server.Last().get_header_value("Authorization") == "Bearer from-file",
         "the file with the key is not used");
  const auto missing = Run({"op", "run", "planes.list", "--key-file", file.string()});
  Expect(missing.code == 2 && missing.error.contains("--key-file"),
         "a key file that is missing is ignored");
  Expect(Run({"op", "run", "planes.list", "--key-file", ""}).code == 2,
         "an empty name of the key file is the credential of the environment");
}

// A controller that checks only the steps of the sign-in. The check of the
// signature is in cli_session_http_service_tests.
void TestLogin() {
  const auto folder = std::filesystem::temp_directory_path() /
                      ("naim-cli-login-" + std::to_string(cli_test::ProcessId()));
  std::filesystem::create_directories(folder);
  cli_test::Set("XDG_CONFIG_HOME", folder.string().c_str());
  cli_test::Clear("NAIM_CONTROLLER");
  cli_test::Clear("NAIM_CONTROLLER_BEARER_TOKEN");
  const auto key = (folder / "key").string();
  Expect(naim::cli::ChildProcess::Run({"ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", key}) == 0,
         "cannot make a key");

  httplib::Server server;
  std::string host = "127.0.0.1";
  json challenge;
  json verify;
  std::string token;
  std::string ended;
  const std::string invite = "naim_inv_" + std::string(64, 'a');
  const auto invite_hash = naim::client::Sha256::Of(invite);
  const auto fingerprint = naim::cli::SshKeygen(key).Fingerprint();
  std::string public_key;
  {
    std::ifstream file(key + ".pub");
    std::getline(file, public_key);
  }
  json registration;
  json registration_verify;
  int registration_status = 200;
  server.Post("/api/v1/auth/ssh/register/begin", [&](const auto& request, auto& response) {
    registration = json::parse(request.body);
    const auto message = "naim-ssh-register\n" + host + "\nalice\n" + fingerprint + "\n" +
                         invite_hash + "\nr\n";
    response.set_content(json{{"challenge_id", "r"}, {"message", message}}.dump(),
                         "application/json");
  });
  server.Post("/api/v1/auth/ssh/register/finish", [&](const auto& request, auto& response) {
    registration_verify = json::parse(request.body);
    response.status = registration_status;
    response.set_content(
        json{{"status", "registered"}, {"username", "alice"}, {"fingerprint", fingerprint}}.dump(),
        "application/json");
  });
  server.Post("/api/v1/auth/cli/challenge", [&](const auto& request, auto& response) {
    challenge = json::parse(request.body);
    const auto message = "naim-cli-auth\n" + host + "\nalice\nrandom\n";
    response.set_content(json{{"challenge_id", "c"}, {"message", message}}.dump(),
                         "application/json");
  });
  server.Post("/api/v1/auth/cli/verify", [&](const auto& request, auto& response) {
    verify = json::parse(request.body);
    response.set_content(R"({"token":"secret","expires_at":"2099"})", "application/json");
  });
  server.Get("/api/v1/planes", [&](const auto& request, auto& response) {
    token = request.get_header_value("X-NAIM-Session-Token");
    response.status = token.empty() ? 401 : 200;
    response.set_content("{}", "application/json");
  });
  server.Post("/api/v1/auth/logout",
              [&](const auto& request, auto& response) {
                ended = request.get_header_value("X-NAIM-Session-Token");
                response.set_content("{}", "application/json");
              });
  const auto address = "127.0.0.1:" + std::to_string(server.bind_to_any_port("127.0.0.1"));
  std::thread thread([&] { server.listen_after_bind(); });
  server.wait_until_ready();

  const auto refused = Run({"planes", "list", "--controller", address});
  const auto login =
      Run({"login", "alice", "--ssh-key", key, "--controller", address, "--output", "json"});
  const auto list = Run({"planes", "list", "--controller", "http://" + address + "/"});
  naim::cli::PrivateFile::Check(folder / "naim" / "sessions.json");
  const auto logout = Run({"logout", "--controller", address});
  const auto after = Run({"planes", "list", "--controller", address});
  // The file of the sessions cannot be in a file.
  ended.clear();
  cli_test::Set("XDG_CONFIG_HOME", key.c_str());
  const auto not_kept = Run({"login", "alice", "--ssh-key", key, "--controller", address});
  cli_test::Set("XDG_CONFIG_HOME", folder.string().c_str());
  const std::vector<std::string> register_args{
      "register", "alice", "--ssh-key", key, "--controller", address, "--output", "json"};
  const auto insecure = Run({"register", "alice", "--ssh-key", key, "--controller",
                             "http://remote.example.invalid"}, invite);
  Expect(insecure.code == 2 && insecure.error.contains("HTTPS") &&
             !insecure.error.contains(invite), "registration must refuse remote HTTP");
  const auto missing_invite = Run(register_args);
  const bool no_register_without_invite = registration.is_null();
  const auto missing_option = Run({"register", "alice", "--controller", address}, invite);
  std::filesystem::remove(key + ".pub");
  const auto registered = Run(register_args, invite + "\r\n");
  const auto registration_request = registration;
  const auto signed_registration = registration_verify;
  const auto after_registration = Run({"planes", "list", "--controller", address});
  registration_status = 403;
  challenge = nullptr;
  const auto registration_refused = Run(register_args, invite + "\n");
  const bool login_after_refusal = !challenge.is_null();
  host = "other.example.com";
  registration_verify = nullptr;
  const auto wrong_registration_host = Run(register_args, invite + "\n");
  verify = nullptr;
  const auto relayed = Run({"login", "alice", "--ssh-key", key, "--controller", address});
  const auto no_key = Run({"login", "alice", "--ssh-key", "/nonexistent", "--controller", address});
  server.stop();
  thread.join();
  std::filesystem::remove_all(folder);
  cli_test::Set("XDG_CONFIG_HOME", "/nonexistent");

  Expect(refused.code == 1 && refused.error.contains("naim-cli login"), "there is no hint");
  Expect(login.code == 0 && !login.out.contains("secret") && login.out.contains("2099"),
         "wrong login: " + login.out + login.error);
  Expect(challenge.at("username") == "alice" &&
             challenge.at("fingerprint").get<std::string>().starts_with("SHA256:"),
         "wrong challenge request");
  Expect(list.code == 0, "the session is not used");
  Expect(logout.code == 0 && after.code == 1, "the session does not end");
  Expect(not_kept.code == 3 && ended == "secret", "a session without a file continues");
  Expect(relayed.code == 2 && verify.is_null() && relayed.error.contains("another host"),
         "the message of another controller gets a signature");
  Expect(missing_invite.code == 2 && no_register_without_invite &&
             missing_invite.error.contains("standard input") && missing_option.code == 2,
         "registration starts without an invitation or key");
  Expect(registered.code == 0 && registered.out.contains("2099") &&
             !registered.out.contains("secret") && !registered.out.contains(invite) &&
             !registered.error.contains(invite) && after_registration.code == 0,
         "registration does not complete sign-in: " + registered.error);
  Expect(registration_request ==
             json{{"username", "alice"}, {"invite_token", invite}, {"public_key", public_key}},
         "wrong registration request");
  Expect(signed_registration.at("challenge_id") == "r" &&
             signed_registration.at("signature").get<std::string>().contains("SSH SIGNATURE"),
         "registration does not sign the challenge");
  Expect(registration_refused.code == 1 && !login_after_refusal,
         "a refused registration starts a sign-in");
  Expect(wrong_registration_host.code == 2 && registration_verify.is_null(),
         "registration signs for another controller");
  Expect(no_key.code == 2 && no_key.error.contains("ssh-keygen cannot use"),
         "a missing key is accepted");
}

}  // namespace

int cli_app_tests() {
  const CleanEnvironment environment;
  TestCommandLine();
  TestCatalog();
  TestRun();
  TestRefusals();
  TestStream();
  TestArguments();
  TestCommands();
  TestConnection();
  TestLogin();
  return 0;
}
