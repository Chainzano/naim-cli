#include <httplib.h>

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "naim/cli/cli_app.h"
#include "naim/cli/upload_progress.h"
#include "test_environment.h"

namespace {

using nlohmann::json;

void Expect(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error("custom_commands_tests: " + message);
  }
}

// Sets a variable until the end of the test.
class Variable final {
 public:
  Variable(const char* name, const std::string& value) : name_(name) {
    if (const char* before = std::getenv(name)) {
      before_ = before;
    }
    cli_test::Set(name, value.c_str());
  }
  ~Variable() { before_ ? cli_test::Set(name_, before_->c_str()) : cli_test::Clear(name_); }

 private:
  const char* name_;
  std::optional<std::string> before_;
};

struct Result {
  int code = 0;
  std::string out;
  std::string error;
};

// A controller with one answer for each route.
class Controller final {
 public:
  using Answer = std::function<std::pair<int, std::string>(const json& body)>;

  Controller()
      : folder(std::filesystem::temp_directory_path() /
               ("naim-cli-custom-" + std::to_string(cli_test::ProcessId()))),
        config_("XDG_CONFIG_HOME", folder.string()),
#ifdef _WIN32
        temporary_("TEMP", folder.string()),
        temporary_secondary_("TMP", folder.string()) {
#else
        temporary_("TMPDIR", folder.string()) {
#endif
    std::filesystem::create_directories(folder);
    const auto handler = [this](const httplib::Request& request, httplib::Response& response) {
      const std::lock_guard lock(mutex_);
      const auto route = request.method + " " + request.path;
      const auto body = json::parse(request.body, nullptr, false);
      requests.emplace_back(route, body);
      subject = request.get_header_value("X-Naim-Subject-Id");
      const auto [status, text] =
          answers.contains(route) ? answers.at(route)(body) : std::pair(404, std::string("{}"));
      response.status = status;
      response.set_content(
          text, text.starts_with("event:") ? "text/event-stream" : "application/json");
    };
    server_.Get(".*", handler);
    server_.Post(".*", handler);
    server_.Patch(".*", handler);
    server_.Delete(".*", handler);
    port_ = server_.bind_to_any_port("127.0.0.1");
    thread_ = std::thread([this] { server_.listen_after_bind(); });
    server_.wait_until_ready();
  }
  ~Controller() {
    server_.stop();
    thread_.join();
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
  }

  void On(const std::string& route, const json& answer, int status = 200) {
    answers[route] = [=](const json&) { return std::pair(status, answer.dump()); };
  }
  Result Run(std::vector<std::string> arguments, const std::string& input = {}) {
    requests.clear();
    arguments.insert(arguments.end(), {"--controller", "127.0.0.1:" + std::to_string(port_)});
    std::vector<const char*> argv{"naim-cli"};
    for (const auto& argument : arguments) {
      argv.push_back(argument.c_str());
    }
    std::istringstream in(input);
    std::ostringstream out;
    std::ostringstream error;
    const int code =
        naim::cli::CliApp(in, out, error).Run(static_cast<int>(argv.size()), argv.data());
    return {code, out.str(), error.str()};
  }
  const json* BodyOf(const std::string& route) const {
    for (const auto& [name, body] : requests) {
      if (name == route) {
        return &body;
      }
    }
    return nullptr;
  }

  const std::filesystem::path folder;
  std::map<std::string, Answer> answers;
  std::vector<std::pair<std::string, json>> requests;
  // Of the last request.
  std::string subject;

 private:
  Variable config_;
  Variable temporary_;
#ifdef _WIN32
  Variable temporary_secondary_;
#endif
  std::mutex mutex_;
  httplib::Server server_;
  int port_ = 0;
  std::thread thread_;
};

void TestPlaneEdit([[maybe_unused]] const std::string& executable) {
  Controller controller;
  const json state{{"plane_name", "a"}, {"features", {{"one", 1}, {"two", 2}}}};
  const json patch{{"features", {{"one", 5}}}};
  const std::string update = "PATCH /api/v1/planes/a";
  const std::string restart = "POST /api/v1/planes/a/restart";
  controller.On("GET /api/v1/planes/a",
                {{"desired_state_v2", state}, {"desired_generation", 7}});
  controller.On("POST /api/v1/plane-editor/validation", {{"valid", true}, {"errors", {}}});
  controller.On(update, {{"saved", "yes"}, {"restart_required", true}});
  controller.On(restart, {{"restarted", "yes"}});

#ifdef _WIN32
  const auto change = "\"" + executable + "\" --edit-fixture change";
  const auto unchanged = "\"" + executable + "\" --edit-fixture unchanged";
  const auto failed = "\"" + executable + "\" --edit-fixture fail";
#else
  const auto unchanged = "true";
  const auto failed = "false";
  const auto script = (controller.folder / "my editor").string();
  std::ofstream(script) << "#!/bin/sh\nstat -c %a \"$2\" > \"$0.mode\"\nsed -i \"$1\" \"$2\"\n";
  std::filesystem::permissions(script, std::filesystem::perms::owner_all);
  const auto change = "'" + script + "' 's/\"one\": 1/\"one\": 5/'";
#endif
  const auto drafts = [&] {
    int count = 0;
    for (const auto& file : std::filesystem::directory_iterator(controller.folder)) {
      count += std::filesystem::is_regular_file(file.path() / "plane.json") ? 1 : 0;
    }
    return count;
  };
  {
    const Variable visual("VISUAL", change);
    auto result = controller.Run({"planes", "edit", "a"});
    Expect(result.code == 0 && result.out.contains("saved") && result.error.contains("restart"),
           "wrong edit: " + result.out + result.error);
    Expect(*controller.BodyOf(update) == json{{"patch", patch}, {"expected_generation", 7}} &&
               !controller.BodyOf(restart) &&
               *controller.BodyOf("POST /api/v1/plane-editor/validation") ==
                   json{{"plane_name", "a"}, {"patch", patch}},
           "wrong change of the plane");
#ifndef _WIN32
    std::string mode;
    std::ifstream(script + ".mode") >> mode;
    Expect(mode == "600", "wrong temporary file permissions");
#endif
    Expect(drafts() == 0, "a completed edit kept the temporary file");
    result = controller.Run({"plane", "edit", "a", "--restart"});
    Expect(result.code == 0 && controller.BodyOf(restart) && result.out.contains("restarted"),
           "the plane does not restart");
    controller.On(restart, {{"message", "busy"}}, 409);
    result = controller.Run({"plane", "edit", "a", "--restart"});
    Expect(result.code == 1 && result.error.contains("busy") &&
               result.error.contains("The change is saved"),
           "a refused restart hides the saved change: " + result.error);

    controller.On("POST /api/v1/plane-editor/validation",
                  {{"valid", true},
                   {"errors", json::array()},
                   {"warnings", {{{"message", "Data stays."}, {"detaches_data", true}}}}});
    result = controller.Run({"planes", "edit", "a"});
    Expect(result.code == 1 && result.error.contains("warning: Data stays.") &&
               result.error.contains("--detach-data") && !controller.BodyOf(update),
           "the plane loses its data without a question: " + result.error);
    result = controller.Run({"planes", "edit", "a", "--detach-data"});
    Expect(result.code == 0 && result.error.contains("warning: Data stays.") &&
               controller.BodyOf(update),
           "the flag does not save the change: " + result.error);

    // A change of the selected Skills keeps the generation.
    controller.answers["GET /api/v1/planes/a"] = [=, read = 0](const json&) mutable {
      auto answer = json{{"desired_state_v2", state}, {"desired_generation", 7}};
      answer["desired_state_v2"]["features"]["two"] = 2 + read++;
      return std::pair(200, answer.dump());
    };
    result = controller.Run({"planes", "edit", "a", "--detach-data"});
    Expect(result.code == 1 && result.error.contains("changed while") &&
               !controller.BodyOf(update),
           "an edit overwrites the change of another user");
    controller.On("GET /api/v1/planes/a",
                  {{"desired_state_v2", state}, {"desired_generation", 7}});

    controller.On(update, {{"message", "conflict"}}, 409);
    result = controller.Run({"planes", "edit", "a", "--detach-data"});
    Expect(result.code == 1 && result.error.contains("conflict") &&
               result.error.contains("Your text is in"),
           "a refused change loses the text");
    const auto kept = drafts();

    controller.On("POST /api/v1/plane-editor/validation",
                  {{"valid", false}, {"errors", {"too many"}}});
    result = controller.Run({"planes", "edit", "a"});
    Expect(result.code == 1 && result.error.contains("too many") && !controller.BodyOf(update) &&
               result.error.contains("Your text is in") && drafts() == kept + 1,
           "a wrong state is saved: " + result.error);
  }
  {
    const Variable visual("VISUAL", "");
    const Variable editor_variable("EDITOR", unchanged);
    Expect(controller.Run({"planes", "edit", "a"}).code == 0,
           "an empty variable hides the other variable");
  }
#ifndef _WIN32
  {
    // The editor gets Ctrl+C together with this program.
    const Variable visual("VISUAL", "kill -INT $PPID; kill -INT $PPID; true");
    Expect(controller.Run({"planes", "edit", "a"}).code == 0, "Ctrl+C in the editor is an error");
  }
#endif
  {
    const Variable visual("VISUAL", unchanged);
    const auto result = controller.Run({"planes", "edit", "a"});
    Expect(result.code == 0 && result.error.contains("no change") &&
               controller.requests.size() == 1,
           "an equal state is saved");
  }
  {
    const Variable visual("VISUAL", failed);
    Expect(controller.Run({"planes", "edit", "a"}).code == 2 && controller.requests.size() == 1,
           "an editor with an error saves the state");
  }
  const auto file = (controller.folder / "state.json").string();
  for (const auto* text : {"no json", R"({"plane_name":"a","features":{"one":null,"two":2}})"}) {
    std::ofstream(file) << text;
    const auto result = controller.Run({"planes", "edit", "a", "--file", file});
    Expect(result.code == 2 && controller.requests.size() == 1 && std::filesystem::exists(file),
           "a wrong file is sent: " + result.error);
  }
}

void TestModelAdd() {
  Controller controller;
  const std::string inspect = "POST /api/v1/model-library/inspection";
  const std::string download = "POST /api/v1/model-library/download";
  const json whole{{"source_repo", "owner/name"}, {"model_id", "name"}, {"target_subdir", "a"}};
  json repository{{"found", true}, {"gated", "auto"}, {"variants", json::array()},
                  {"download", whole}};
  controller.On(inspect, repository);
  controller.On(download, {{"job", {{"id", "j"}}}});
  auto result = controller.Run({"models", "add", "owner/name"});
  Expect(result.code == 0 && result.error.contains("gated") &&
             *controller.BodyOf(download) == whole,
         "wrong import of a repository: " + result.error);

  const auto variant = [](const std::string& name, const std::string& quantization) {
    return json{{"quantization", quantization},
                {"download", {{"source_urls", {name}}, {"model_id", name}}}};
  };
  repository["gated"] = false;
  repository["variants"] = {variant("a", "Q4_K_M"), variant("b", "Q8_0"), variant("c", "Q8_0")};
  controller.On(inspect, repository);
  result = controller.Run({"models", "add", "owner/name", "--quantization", "q4_k_m",
                           "--revision", "a/b", "--node", "s1", "--folder", "f"});
  Expect(result.code == 0 && *controller.BodyOf(inspect) == json{{"source_repo", "owner/name"},
                                                                 {"source_revision", "a/b"}} &&
             *controller.BodyOf(download) == json{{"source_urls", {"a"}},
                                                  {"model_id", "a"},
                                                  {"target_subdir", "f"},
                                                  {"target_node_name", "s1"}},
         "wrong import of a quantization: " + controller.requests.back().second.dump());
  Expect(controller.Run({"models", "add", "owner/name", "--all"}).code == 0 &&
             controller.BodyOf(download)->at("source_repo") == "owner/name",
         "wrong import of all files");
  for (const auto& [arguments, reason] : std::map<std::vector<std::string>, std::string>{
           {{}, "Q4_K_M"}, {{"--quantization", "Q8_0"}, "more than one"},
           {{"--quantization", "Q2"}, "Q4_K_M"}}) {
    std::vector<std::string> command{"models", "add", "owner/name"};
    command.insert(command.end(), arguments.begin(), arguments.end());
    result = controller.Run(command);
    Expect(result.code == 2 && result.error.contains(reason) && !controller.BodyOf(download),
           "a wrong selection starts an import: " + result.error);
  }
  controller.On(inspect, {{"found", false}});
  Expect(controller.Run({"models", "add", "owner/name"}).code == 2 && !controller.BodyOf(download),
         "a missing repository starts an import");
}

void TestModelRemove() {
  Controller controller;
  const std::string start = "DELETE /api/v1/model-library";
  const std::string jobs = "GET /api/v1/model-library/jobs";
  const std::string status = "POST /api/v1/model-library/deletion-status";
  // Gives the states one after the other. An empty text is an error of the
  // server.
  const auto states = [](std::vector<std::string> list, const std::function<json(json)>& make) {
    return [=, at = std::size_t{0}](const json&) mutable {
      const auto& state = list.at(std::min(at++, list.size() - 1));
      return std::pair(state.empty() ? 500 : 200, make(state).dump());
    };
  };
  const auto job = [](const json& state) {
    return json{
        {"jobs", {{{"id", "other"}, {"status", "failed"}}, {{"id", "j"}, {"status", state}}}}};
  };
  controller.On(start, {{"job", {{"id", "j"}}}}, 202);
  controller.answers[jobs] = states({"queued", "", "completed"}, job);
  auto result = controller.Run({"models", "remove", "m"});
  Expect(result.code == 0 && result.out.contains("completed") && controller.requests.size() == 4 &&
             *controller.BodyOf(start) == json{{"model_id", "m"}},
         "wrong deletion: " + result.out + result.error);
  controller.answers[jobs] = states({"failed"}, job);
  Expect(controller.Run({"models", "remove", "m"}).code == 1, "a failed deletion has no error");
  controller.On(jobs, {{"jobs", json::array()}});
  Expect(controller.Run({"models", "remove", "m"}).code == 3, "a lost deletion has no error");

  controller.On(start, {{"plan_id", "p"}, {"run_id", "r"}, {"state", "queued"}}, 202);
  controller.answers[status] =
      states({"issuing", "completed"}, [](const json& state) { return json{{"state", state}}; });
  result = controller.Run({"models", "remove", "m"});
  Expect(result.code == 0 && controller.requests.size() == 3 &&
             *controller.BodyOf(status) == json{{"plan_id", "p"}, {"run_id", "r"}},
         "wrong deletion of a training model: " + result.error);
  controller.On(start, {{"message", "in use"}}, 409);
  result = controller.Run({"models", "remove", "m"});
  Expect(result.code == 1 && result.error.contains("in use"), "a refused deletion has no error");
}

void TestChat() {
  Controller controller;
  const std::string route = "POST /api/v1/planes/a/interaction/chat/completions/stream";
  const auto event = [](const std::string& name, const json& data) {
    return "event: " + name + "\ndata: " + data.dump() + "\n\n";
  };
  const std::string done = "event: done\ndata: [DONE]\n\n";
  controller.answers[route] = [&](const json& body) {
    const auto count = std::to_string(body.at("messages").size());
    return std::pair(200, event("delta", {{"delta", "answer\n"}}) +
                              event("delta", {{"delta", "\u001b" + count}}) +
                              event("complete", {{"completion_status", "completed"}}) + done);
  };
  auto result = controller.Run({"chat", "ask", "a", "one", "--model", "m", "--language", "uk"});
  const json one{{"role", "user"}, {"content", "one"}};
  Expect(result.code == 0 && result.out == "answer\n 1\n" &&
             *controller.BodyOf(route) ==
                 json{{"messages", {one}}, {"model", "m"}, {"preferred_language", "uk"}},
         "wrong answer: " + result.out + result.error);
  result = controller.Run({"chat", "ask", "a"}, "one\n\ntwo\n");
  Expect(result.code == 0 && controller.requests.size() == 2 &&
             controller.requests.back().second.at("messages") ==
                 json{one,
                      {{"role", "assistant"}, {"content", "answer\n\u001b1"}},
                      {{"role", "user"}, {"content", "two"}}},
         "a conversation loses its messages");
  result = controller.Run({"chat", "ask", "a", "one", "--output", "json"});
  Expect(result.code == 0 && result.out.starts_with(R"({"data":{"delta":"answer\n"})"),
         "wrong JSON: " + result.out);
  controller.answers[route] = [&](const json&) {
    return std::pair(200, event("error", {{"error", {{"message", "too slow"}}}}) + done);
  };
  Expect(controller.Run({"chat", "ask", "a", "one", "--subject", "anna"}).code == 1 &&
             controller.subject == "anna",
         "the person is not in the request");
  for (const auto* output : {"table", "json"}) {
    result = controller.Run({"chat", "ask", "a", "one", "--output", output});
    Expect(result.code == 1 && result.error.contains("too slow"), "the error is lost");
  }
  controller.answers[route] = [&](const json&) {
    return std::pair(200, event("delta", {{"delta", "part"}}) + done);
  };
  result = controller.Run({"chat", "ask", "a", "one"});
  Expect(result.code == 3 && result.out == "part\n" &&
             result.error.contains("before a completion event"),
         "a transport end marker was accepted without a completed chat reply");
  controller.answers[route] = [&](const json&) {
    return std::pair(200, event("delta", {{"delta", "part"}}) +
                              event("complete", {{"completion_status", "incomplete_due_to_limits"},
                                                 {"stop_reason", "max_continuations_reached"}}) + done);
  };
  result = controller.Run({"chat", "ask", "a"}, "one\ntwo\n");
  Expect(result.code == 3 && result.out == "part\n" && controller.requests.size() == 1 &&
             result.error.contains("max_continuations_reached"),
         "an incomplete chat answer entered the conversation history");
  controller.answers[route] = [&](const json& body) {
    const auto count = body.at("messages").size();
    if (count > 1) {
      Expect(body.at("messages").at(1).at("content") == "public answer",
             "the public response did not enter the conversation history");
    }
    return std::pair(200, event("response.delta", {{"delta", "wrong attempt"}}) +
                              event("response.reset", {{"text", ""}}) +
                              event("response.delta", {{"delta", "public answer"}}) +
                              event("response.completed", {{"completion_status", "completed"},
                                                           {"text", "public answer"}}) + done);
  };
  result = controller.Run({"chat", "ask", "a"}, "one\ntwo\n");
  Expect(result.code == 0 && result.out == "public answer\npublic answer\n" &&
             controller.requests.size() == 2,
         "the terminal text differs from the completed public response");
  controller.answers[route] = [&](const json&) {
    return std::pair(200, event("response.delta", {{"delta", "partial"}}) +
                              event("response.failed", {{"error", {{"code", "response_budget"}}}}) +
                              done);
  };
  result = controller.Run({"chat", "ask", "a", "one"});
  Expect(result.code == 1 && result.out == "partial\n" && result.error.contains("response_budget"),
         "the public response failure or partial text was lost");

  controller.answers[route] = [&](const json&) {
    return std::pair(200, event("response.tool_required", {{"completion_status", "tool_required"}}) +
                              done);
  };
  result = controller.Run({"chat", "ask", "a", "one"});
  Expect(result.code == 3 && result.error.contains("requires a client tool"),
         "an application tool request was accepted as an answer");

  controller.On(route, {{"message", "no plane"}}, 404);
  result = controller.Run({"chat", "ask", "a"}, "one\ntwo\n");
  Expect(result.code == 1 && result.error.contains("no plane") && controller.requests.size() == 1,
         "a conversation continues after an error");
  controller.answers[route] = [&](const json&) {
    return std::pair(200, event("delta", {{"delta", "cut"}}));
  };
  Expect(controller.Run({"chat", "ask", "a", "one"}).code == 3, "a lost answer has no error");
  controller.answers[route] = [&](const json&) {
    std::raise(SIGINT);
    return std::pair(200, event("delta", {{"delta", "cut"}}) + done);
  };
  Expect(controller.Run({"chat", "ask", "a", "one"}).code == 3, "a stopped answer is complete");
  Expect(controller.Run({"chat", "ask", "a"}, "one\ntwo\n").code == 0 &&
             controller.requests.size() == 2 &&
             controller.requests.back().second.at("messages") ==
                 json::array({{{"role", "user"}, {"content", "two"}}}),
         "an interrupted request entered the conversation history");
}

void TestTrainingPlacement() {
  Controller controller;
  constexpr auto read = "GET /api/v1/training/drafts/draft-a";
  constexpr auto write = "PATCH /api/v1/training/drafts/draft-a";
  const auto configure = [&](const json& graph) {
    controller.On(read, {{"draft", {{"id", "draft-a"}, {"revision", 7}, {"graph", graph}}}});
  };
  const auto place = [&](std::vector<std::string> arguments, const std::string& block = "train-a") {
    arguments.insert(arguments.begin(), {"training", "draft", "place", "draft-a", block});
    return controller.Run(arguments);
  };
  const json prepare{{"id", "prepare-a"},
                     {"type", "verify"},
                     {"settings", {{"node_name", "gx10"}, {"dataset_id", "dataset-a"}}}};
  const json train{{"id", "train-a"},
                   {"type", "train"},
                   {"settings", {{"node_name", "old"}, {"gpu_ids", {"old-gpu"}}}},
                   {"advanced", {{"max_steps", 16}}}};
  const json graph{{"nodes", json::array({prepare, train})},
                   {"edges", json::array({{{"id", "edge-a"}}})}};
  configure(graph);
  controller.On(write, {{"draft", {{"revision", 8}}}});

  const auto initial = place({"--node", "gx10", "--gpu", "GPU-main", "--peer", "ms-395-0",
                              "--peer-gpu", "/dev/dri/renderD128"});
  auto expected = graph;
  auto& config = expected["nodes"][1]["settings"];
  config = {{"node_name", "gx10"}, {"gpu_ids", {"GPU-main"}},
            {"lora_peer_node", "ms-395-0"}, {"lora_peer_gpu", "/dev/dri/renderD128"}};
  const json expected_write{{"revision", 7}, {"graph", expected}};
  Expect(initial.code == 0 && controller.requests.size() == 2 &&
             controller.requests.back().first == write &&
             controller.requests.back().second == expected_write,
         "placement does not send the revised graph: " + initial.error);

  configure(expected);
  const auto unchanged = place({"--node", "gx10"});
  Expect(unchanged.code == 0 && controller.requests.size() == 1,
         "an unchanged placement saved a new revision");
  Expect(place({"--node", "ms-395-0", "--gpu", "GPU-main"}).code == 2 &&
             controller.requests.size() == 1,
         "the same primary and peer node are permitted");
  Expect(place({"--node", "new", "--peer", "ms-395-0"}).code == 2 &&
             controller.requests.size() == 1,
         "two-node placement accepted a GPU from the previous primary node");
  Expect(place({"--peer", "other", "--gpu", "GPU-1", "--gpu", "GPU-2"}).code == 2 &&
             controller.requests.size() == 1,
         "two-node LoRA accepted more than one primary GPU");
  Expect(place({"--peer", "ms-395-0"}, "prepare-a").code == 2 &&
             controller.requests.size() == 1,
         "a preparation block accepted a peer");
  Expect(place({"--node", "gx10"}, "missing").code == 2 && controller.requests.size() == 1,
         "a placement for an unknown block was saved");

  const auto changed_peer = place({"--peer", "new-peer"});
  const auto* body = controller.BodyOf(write);
  Expect(changed_peer.code == 0 && body &&
             body->at("graph").at("nodes").at(1).at("settings").at("lora_peer_gpu") == "0",
         "changing the peer retained its previous GPU");

  const auto solo = place({"--node", "new", "--solo"});
  body = controller.BodyOf(write);
  const json solo_settings{{"node_name", "new"}};
  Expect(solo.code == 0 && body &&
             body->at("graph").at("nodes").at(1).at("settings") == solo_settings,
         "solo placement retained devices from the previous nodes");

  const auto local = place({"--solo", "--gpu", "GPU-1", "--gpu", "GPU-2"});
  body = controller.BodyOf(write);
  const json local_settings{{"node_name", "gx10"}, {"gpu_ids", {"GPU-1", "GPU-2"}}};
  Expect(local.code == 0 && body &&
             body->at("graph").at("nodes").at(1).at("settings") == local_settings,
         "local placement lost one of its GPUs");

  const auto prepare_result = place({"--node", "ms-395-0"}, "prepare-a");
  body = controller.BodyOf(write);
  const json prepare_settings{{"node_name", "ms-395-0"}, {"dataset_id", "dataset-a"}};
  Expect(prepare_result.code == 0 && body &&
             body->at("graph").at("nodes").at(0).at("settings") == prepare_settings,
         "placement could not change a preparation block");

  auto other = graph;
  other["nodes"][1]["settings"]["method"] = "sft_qlora";
  configure(other);
  Expect(place({"--peer", "ms-395-0"}).code == 2 && controller.requests.size() == 1,
         "QLoRA accepted a peer");

  configure(graph);
  controller.On(write, {{"message", "Draft changed. Reload it before saving."}}, 409);
  const auto conflict = place({"--node", "gx10"});
  Expect(conflict.code == 1 && conflict.error.contains("Draft changed") &&
             controller.requests.size() == 2,
         "a stale placement ignored or retried a revision conflict");
}

void TestTrainingGroupPlacement() {
  Controller controller;
  constexpr auto read = "GET /api/v1/training/drafts/group-draft";
  constexpr auto write = "PATCH /api/v1/training/drafts/group-draft";
  const auto configure = [&](const json& graph) {
    controller.On(read, {{"draft", {{"id", "group-draft"}, {"revision", 12}, {"graph", graph}}}});
  };
  const auto place = [&](std::vector<std::string> arguments, const std::string& block = "fit") {
    arguments.insert(arguments.begin(), {"training", "draft", "place", "group-draft", block});
    return controller.Run(arguments);
  };
  const json fit{{"id", "fit"},
                 {"type", "train"},
                 {"settings", {{"method", "sft_lora"}, {"node_name", "previous"},
                               {"gpu_ids", {"old"}}, {"lora_peer_node", "old-peer"},
                               {"lora_peer_gpu", "old-peer-gpu"}}}};
  const json executor{{"id", "native-fit"},
                      {"type", "runtime.naim-text.train"},
                      {"settings", {{"parameters", {{"method", "sft_full"}}}}}};
  const json prepare{{"id", "prepare"}, {"type", "verify"}};
  const json graph{{"nodes", json::array({fit, executor, prepare})},
                   {"edges", json::array({{{"id", "edge-1"}}})}};
  configure(graph);
  controller.On(write, {{"draft", {{"revision", 13}}}});

  const std::vector<std::string> joint{
      "--mode", "joint", "--worker", "gx10=0", "--worker", "hpc1=0,1",
      "--worker", "ms-395-0=/dev/dri/renderD128"};
  const auto grouped = place(joint);
  const json members = json::array({
      {{"node_name", "gx10"}, {"gpu_ids", {"0"}}},
      {{"node_name", "hpc1"}, {"gpu_ids", {"0", "1"}}},
      {{"node_name", "ms-395-0"}, {"gpu_ids", {"/dev/dri/renderD128"}}},
  });
  const json joint_config{{"method", "sft_lora"},
                          {"node_name", "gx10"},
                          {"gpu_ids", {"0"}},
                          {"training_placement", {{"mode", "joint"}, {"workers", members}}}};
  auto grouped_graph = graph;
  grouped_graph["nodes"][0]["settings"] = joint_config;
  const json write_expected{{"revision", 12}, {"graph", grouped_graph}};
  const auto* body = controller.BodyOf(write);
  Expect(grouped.code == 0 && body && *body == write_expected,
         "joint placement did not preserve the graph and ordered workers: " + grouped.error);

  configure(grouped_graph);
  Expect(place(joint).code == 0 && controller.requests.size() == 1,
         "saving an unchanged group wrote a new revision");
  const auto conflict = place({"--node", "other"});
  Expect(conflict.code == 2 && conflict.error.contains("--clear-group") &&
             controller.requests.size() == 1,
         "an ordinary placement left stale members in the saved group");

  const auto cleared = place({"--clear-group", "--gpu", "GPU-main"});
  body = controller.BodyOf(write);
  const json single_config{{"method", "sft_lora"},
                           {"node_name", "gx10"},
                           {"gpu_ids", {"GPU-main"}}};
  Expect(cleared.code == 0 && body &&
             body->at("graph").at("nodes").at(0).at("settings") == single_config,
         "clearing a group did not permit a new local GPU selection");

  const auto local_group = place(
      {"--mode", "independent", "--worker", "hpc1=GPU-a,GPU-b"}, "native-fit");
  body = controller.BodyOf(write);
  const json local_workers = json::array({{{"node_name", "hpc1"},
                                         {"gpu_ids", {"GPU-a", "GPU-b"}}}});
  const json local_config{{"node_name", "hpc1"},
                          {"gpu_ids", {"GPU-a", "GPU-b"}},
                          {"parameters", {{"method", "sft_full"}}},
                          {"training_placement", {{"mode", "independent"},
                                                 {"workers", local_workers}}}};
  Expect(local_group.code == 0 && body &&
             body->at("graph").at("nodes").at(1).at("settings") == local_config,
         "one node with two GPUs cannot run an independent executor group: " + local_group.error);

  Expect(place(joint, "prepare").code == 2 && controller.requests.size() == 1,
         "a preparation stage accepted a GPU training group");
  for (const auto& invalid : std::vector<std::vector<std::string>>{
           {"--mode", "other", "--worker", "a=0,1"},
           {"--worker", "a=0,1"},
           {"--mode", "joint"},
           {"--mode", "joint", "--worker", "a=0"},
           {"--mode", "joint", "--worker", "a=0,0"},
           {"--mode", "joint", "--worker", "a=0,"},
           {"--mode", "joint", "--worker", "a=0", "--worker", "a=1"},
           {"--mode", "joint", "--worker", "a=0,1", "--peer", "b"},
           {"--mode", "joint", "--worker", "a=0,1", "--node", "b"},
           {"--mode", "joint", "--worker", "a=0,1", "--clear-group"}}) {
    const auto result = place(invalid);
    Expect(result.code == 2 && controller.requests.empty(),
           "invalid group placement reached the controller: " + result.error);
  }
}

void TestPairedLoraRecovery() {
  Controller controller;
  constexpr auto recover = "POST /api/v1/training/runs/run-a/blocks/train-a/recover";
  controller.On(recover, {{"run", {{"id", "run-a"}, {"status", "running"}}}});
  const auto result = controller.Run({"training", "recover", "run-a", "train-a",
                                      "--action", "resume_checkpoint"});
  const json body{{"action", "resume_checkpoint"}};
  Expect(result.code == 0 && controller.requests.size() == 1 &&
             controller.requests.front().first == recover &&
             controller.requests.front().second == body,
         "the controller did not receive the paired LoRA checkpoint action: " + result.error);
}

void TestUpload() {
  Controller controller;
  const auto file = (controller.folder / "data.jsonl").string();
  std::ofstream(file) << "{}\n";
  Expect(controller.Run({"training", "upload", file}).code == 2 && controller.requests.empty(),
         "an upload needs a node");
  controller.On("POST /api/v1/training/uploads", {{"message", "no storage"}}, 409);
  Expect(controller.Run({"training", "upload", file + "x", "--node", "s1"}).code == 2 &&
             controller.requests.empty(),
         "a missing file is not a wrong command");
  const auto result = controller.Run({"training", "upload", file, "--node", "s1"});
  Expect(result.code == 1 && result.error.contains("no storage"),
         "a refused upload has no error: " + result.error);

  std::ostringstream out;
  naim::cli::UploadProgress progress(out);
  for (const auto bytes : {0, 5, 10, 11, 100}) {
    Expect(progress.OnProgress({.id = "u",
                                .state = "uploading",
                                .confirmed_bytes = static_cast<std::uint64_t>(bytes),
                                .size_bytes = 100}),
           "the upload stops");
  }
  Expect(out.str() == "u: uploading 0%\nu: uploading 10%\nu: uploading 100%\n" &&
             progress.Id() == "u",
         "wrong progress: " + out.str());
}

}  // namespace

int custom_commands_tests(const std::string& executable) {
  TestPlaneEdit(executable);
  TestModelAdd();
  TestModelRemove();
  TestChat();
  TestUpload();
  TestTrainingPlacement();
  TestTrainingGroupPlacement();
  TestPairedLoraRecovery();
  return 0;
}
