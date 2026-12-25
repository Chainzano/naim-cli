#include "naim/cli/operation_commands.h"

#include <CLI/CLI.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "naim/cli/api_command.h"
#include "naim/cli/command_line.h"
#include "naim/cli/global_options.h"
#include "naim/cli/operation_arguments.h"
#include "naim/client/client_request_error.h"
#include "naim/client/request_builder.h"
#include "naim/operations/operation_input_schema.h"
#include "naim/operations/operation_registry.h"

namespace {

using naim::operations::Operation;
using naim::operations::OperationField;
using nlohmann::json;

void Expect(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error("operation_commands_tests: " + message);
  }
}

template <typename Command>
std::optional<naim::cli::OperationCall> Call(const std::vector<std::string>& line,
                                             const std::string& input = {}) {
  CLI::App app;
  app.allow_windows_style_options(false);
  naim::cli::GlobalOptions options;
  options.AddTo(app);
  const Command command(app);
  std::vector<const char*> argv{"naim-cli"};
  for (const auto& word : line) {
    argv.push_back(word.c_str());
  }
  app.parse(naim::cli::CommandLine::Arguments(static_cast<int>(argv.size()), argv.data()));
  std::istringstream in(input);
  return command.Call(in);
}

json Arguments(const std::vector<std::string>& line, const std::string& input = {}) {
  return Call<naim::cli::OperationCommands>(line, input)->arguments;
}

template <typename Command>
void ExpectRefused(const std::vector<std::string>& line, const std::string& text) {
  try {
    Call<Command>(line);
  } catch (const naim::client::ClientRequestError& error) {
    Expect(std::string(error.what()).contains(text), std::string("wrong error: ") + error.what());
    return;
  } catch (const CLI::ParseError&) {
    Expect(text.empty(), "the parser refuses " + line.back());
    return;
  }
  Expect(false, "a wrong command is accepted: " + line.back());
}

json Example(const OperationField& field) {
  if (field.items == "string") {
    const std::string value = field.values.empty() ? "[a,b]" : field.values.front();
    return json::array({value, value});
  }
  if (field.type == "array") {
    return json::array({json{{"a", 1}}});
  }
  if (field.type == "object") {
    return json{{"a", 1}};
  }
  if (field.type == "integer") {
    return 5;
  }
  if (field.type == "number") {
    return 0.5;
  }
  if (field.type == "boolean") {
    return true;
  }
  return field.values.empty() ? "-a b" : field.values.front();
}

void AddOption(const OperationField& field, const json& value, std::vector<std::string>& line) {
  for (const auto& one : field.items == "string" ? value : json::array({value})) {
    line.push_back(naim::cli::OperationCommand::OptionName(field.name));
    line.push_back(one.is_string() ? one.get<std::string>() : one.dump());
  }
}

// The parity gate: each operation has a command with all its arguments.
void TestAllOperations() {
  for (const auto& operation : naim::operations::OperationRegistry::All()) {
    std::vector<std::string> line;
    std::istringstream words(operation.name);
    for (std::string word; std::getline(words, word, '.');) {
      line.push_back(word);
    }
    json expected = json::object();
    for (auto name : naim::operations::OperationInputSchema::PathArguments(operation.path)) {
      if (name.ends_with('*')) {
        name.pop_back();
      }
      line.push_back("value-of-" + name);
      expected[name] = line.back();
    }
    if (operation.method == "*") {
      line.insert(line.end(), {"--method", "PUT"});
      expected["method"] = "PUT";
    }
    for (const auto& field : operation.query) {
      const auto value = Example(field);
      expected["query"][field.name] = value.is_string() ? value.get<std::string>() : value.dump();
      AddOption(field, value, line);
    }
    if (operation.revision) {
      expected["body"]["revision"] = 5;
      line.insert(line.end(), {"--revision", "5"});
    }
    for (const auto& field : operation.fields) {
      if (expected.contains(field.name)) {
        if (field.required) {
          expected["body"][field.name] = expected[field.name];
        }
        continue;
      }
      expected["body"][field.name] = Example(field);
      AddOption(field, expected["body"][field.name], line);
    }
    const auto call = Call<naim::cli::OperationCommands>(line);
    Expect(call && &call->operation == &operation, operation.name + " has no command");
    Expect(call->arguments == expected,
           operation.name + " has other arguments: " + call->arguments.dump());
    naim::client::RequestBuilder::Build(
        naim::cli::OperationArguments::Request(operation, call->arguments));
  }
}

void TestBody() {
  // The options change the fields of the complete body.
  Expect(Arguments({"models", "quantize", "--json", "-", "--quantization", "Q8_0"},
                   R"({"source_path":"a","quantization":"b"})") ==
             json{{"body", {{"source_path", "a"}, {"quantization", "Q8_0"}}}},
         "wrong complete body");
  Expect(Arguments({"plane", "start", "a"}) == json{{"id", "a"}}, "wrong singular name");
  Expect(Arguments({"models", "jobs"}) == json::object(), "a command above another has no call");
  // The client and the controller say what is missing.
  Expect(Arguments({"planes", "start"}) == json::object(), "a value came from nothing");
  Expect(Arguments({"knowledge", "block", "create", "--body=--json"})["body"]["body"] == "--json",
         "a field with the name body is lost");

  using Commands = naim::cli::OperationCommands;
  ExpectRefused<Commands>({"models", "quantize", "--json", "[1]", "--quantization", "Q8_0"},
                          "not an object");
  ExpectRefused<Commands>({"models", "quantize", "--json", "{"}, "--json is not JSON");
  ExpectRefused<Commands>({"events", "list", "--limit", "5", "--limit", "6"}, "");
  ExpectRefused<Commands>({"planes", "start", "a", "b"}, "");
  ExpectRefused<Commands>({"planes", "start", "a", "--unknown", "b"}, "");
  ExpectRefused<Commands>({"planes"}, "");
  // An empty variable in a script must not change the command.
  ExpectRefused<Commands>({"nodes", "revoke", "a", "--json", ""}, "--json is not JSON");
  ExpectRefused<Commands>({"planes", "start", "a", "--subject="}, "no value after '='");
  Expect(Arguments({"models", "quantize", "--json", "[[]]"})["body"] ==
             json::array({json::array()}),
         "a list in a list is another value");
}

void TestKnowledgeUnregister() {
  using Commands = naim::cli::OperationCommands;
  const std::string path = "/api/v1/knowledge-vault/unregister";
  const std::string updated_at = "2026-12-21 12:34:56";
  const json body{{"service_id", "vault-archive"},
                  {"expected_node_name", "external"},
                  {"expected_updated_at", updated_at},
                  {"confirm", true}};
  const auto call = Call<Commands>({
      "knowledge", "unregister", "--service-id", "vault-archive", "--expected-node-name", "external",
      "--expected-updated-at", updated_at, "--confirm", "true",
  });
  Expect(call && call->operation.name == "knowledge.unregister" &&
             call->arguments == json{{"body", body}},
         "unregister must send the registration identity and a Boolean confirmation");
  const auto request = naim::client::RequestBuilder::Build(
      naim::cli::OperationArguments::Request(call->operation, call->arguments));
  Expect(request.method == "POST" && request.target == path && request.body &&
             json::parse(*request.body) == body,
         "unregister must send the body to the exact POST route");

  const auto check = Call<Commands>({
      "knowledge", "unregister", "--service-id", "vault-archive", "--confirm", "false",
  });
  const auto check_request = naim::client::RequestBuilder::Build(
      naim::cli::OperationArguments::Request(check->operation, check->arguments));
  Expect(check_request.body &&
             json::parse(*check_request.body) == json{{"service_id", "vault-archive"}, {"confirm", false}},
         "unregister must send a check with only the service ID and false");

  const auto api = Call<naim::cli::ApiCommand>({"api", "POST", path, "--json", body.dump()});
  Expect(api && api->operation.name == "knowledge.unregister" && api->arguments == call->arguments,
         "the unregister route must take precedence over forwarding");
  ExpectRefused<Commands>({"knowledge", "unregister", "--confirm", "1"},
                          "another type than boolean");
}

void TestApi() {
  using naim::cli::ApiCommand;
  const auto start = Call<ApiCommand>({"api", "POST", "/api/v1/planes/a/start"});
  Expect(start->operation.name == "planes.start" && start->arguments == json{{"id", "a"}},
         "wrong operation of a route");
  const auto events =
      Call<ApiCommand>({"api", "GET", "/api/v1/events", "--query", "limit=5", "--query", "a=b=c"});
  Expect(events->arguments == json{{"query", {{"limit", "5"}, {"a", "b=c"}}}}, "wrong query");
  const auto forward =
      Call<ApiCommand>({"api", "PUT", "/api/v1/planes/a/office/goals/1", "--json", "[1]"});
  Expect(forward->operation.name == "office.forward" &&
             forward->arguments ==
                 json{{"id", "a"}, {"path", "goals/1"}, {"method", "PUT"}, {"body", {1}}},
         "wrong forwarded request: " + forward->arguments.dump());
  ExpectRefused<ApiCommand>({"api", "GET", "/api/v1/other"}, "No operation has this");
  ExpectRefused<ApiCommand>({"api", "PUT", "/api/v1/planes/a/start"}, "No operation has this");
  ExpectRefused<ApiCommand>({"api", "GET", "/api/v1/events?limit=5"}, "--query");
  ExpectRefused<ApiCommand>({"api", "GET", "/api/v1/events", "--query", "limit"}, "name=value");
  ExpectRefused<ApiCommand>({"api", "GET", "/api/v1/events", "--query", "a=1", "--query", "a=2"},
                            "two times");
}

}  // namespace

int operation_commands_tests() {
  TestAllOperations();
  TestBody();
  TestKnowledgeUnregister();
  TestApi();
  return 0;
}
