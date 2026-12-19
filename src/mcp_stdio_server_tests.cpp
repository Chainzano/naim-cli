#include "naim/cli/mcp_stdio_server.h"

#include <chrono>
#include <map>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using nlohmann::json;

void Expect(const bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error("mcp_stdio_server_tests: " + message);
  }
}

class Tools final : public naim::controller::McpToolRunner {
 public:
  explicit Tools(std::stop_token stop) : stop_(std::move(stop)) {}

  json Run(const std::string&, const json& arguments) override {
    if (arguments.at("operation") == "slow") {
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    if (arguments.at("operation") == "endless") {
      while (!stop_.stop_requested()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
      throw std::runtime_error("stopped");
    }
    if (arguments.at("operation") == "broken") {
      throw std::runtime_error("a reason with a wrong byte \xff\nand two lines");
    }
    return {{"structuredContent", arguments}, {"isError", false}};
  }

 private:
  std::stop_token stop_;
};

json Call(const json& id, const std::string& operation) {
  return {{"jsonrpc", "2.0"},
          {"id", id},
          {"method", "tools/call"},
          {"params", {{"name", "naim_read"}, {"arguments", {{"operation", operation}}}}}};
}

json Cancel(const json& id) {
  return {{"jsonrpc", "2.0"},
          {"method", "notifications/cancelled"},
          {"params", {{"requestId", id}}}};
}

// The answers in their order.
std::vector<json> Lines(const std::string& input, const std::chrono::milliseconds end_time) {
  std::istringstream in(input);
  std::ostringstream out;
  const std::stop_source stop;
  Tools tools(stop.get_token());
  naim::cli::McpStdioServer(in, out, tools, stop).Run(end_time);
  std::vector<json> answers;
  std::istringstream lines(out.str());
  for (std::string line; std::getline(lines, line);) {
    answers.push_back(json::parse(line));
  }
  return answers;
}

// The answers by their id.
std::map<std::string, json> Serve(const std::string& input) {
  std::map<std::string, json> answers;
  for (const auto& answer : Lines(input, std::chrono::seconds(10))) {
    const auto id = answer.is_array() ? std::string("batch") : answer.at("id").dump();
    Expect(answers.emplace(id, answer).second, "two answers for " + id);
  }
  return answers;
}

// 16 calls that never end, then more messages.
void TestFullServer() {
  std::string input;
  for (int id = 0; id < 20; ++id) {
    input += Call(id, "endless").dump() + "\n";
  }
  const json ping{{"jsonrpc", "2.0"}, {"id", "ping"}, {"method", "ping"}};
  // One call that runs and one that waits.
  input += Cancel(0).dump() + "\n" + Cancel(19).dump() + "\n" + ping.dump() + "\n";
  const auto start = std::chrono::steady_clock::now();
  const auto answers = Lines(input, std::chrono::milliseconds(200));
  Expect(std::chrono::steady_clock::now() - start < std::chrono::seconds(5),
         "the server does not stop its calls at the end");
  Expect(answers.size() == 19 && answers.front().at("id") == "ping",
         "wrong answers of a full server: " + json(answers).dump());
  for (const auto& answer : answers) {
    Expect(answer.at("id") != 0 && answer.at("id") != 19, "an answer to a cancelled call");
  }
}

void TestDepth() {
  const auto lists = [](const std::size_t levels) {
    return std::string(levels, '[') + std::string(levels, ']') + "\n";
  };
  const auto answers = Lines(lists(128) + lists(129) + lists(1000000), std::chrono::seconds(10));
  Expect(answers.size() == 3, "wrong number of answers to deep messages");
  int too_deep = 0;
  for (const auto& answer : answers) {
    // The batch with 128 levels is valid JSON, but its message is not valid.
    too_deep += answer.is_object() && answer.at("error").at("code") == -32600 &&
                        answer.at("error").at("message").get<std::string>().contains("128 levels")
                    ? 1
                    : 0;
  }
  Expect(too_deep == 2, "wrong answers to deep messages: " + json(answers).dump());
}

}  // namespace

int mcp_stdio_server_tests() {
  const json start{{"jsonrpc", "2.0"},
                   {"id", 1},
                   {"method", "initialize"},
                   {"params", {{"protocolVersion", "2025-11-25"}}}};
  const json ready{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}};
  const auto answers = Serve(start.dump() + "\n" + ready.dump() + "\r\n\n{\n" +
                             Call("slow", "slow").dump() + "\n" + Call(2, "fast").dump() + "\n" +
                             Call(3, "broken").dump() + "\n" +
                             json::array({Call(4, "a"), Call(5, "b")}).dump());
  Expect(answers.size() == 6, "wrong number of answers: " + std::to_string(answers.size()));
  Expect(answers.at("1").at("result").at("protocolVersion") == "2025-11-25", "no start");
  Expect(answers.at("null").at("error").at("code") == -32700, "no answer to wrong JSON");
  Expect(answers.at("\"slow\"").at("result").at("isError") == false,
         "the end of the input cut a call");
  Expect(answers.at("3").at("error").at("code") == -32603 &&
             answers.at("3").at("error").at("message").get<std::string>().contains("two lines"),
         "wrong answer of a broken call");
  Expect(answers.at("batch").size() == 2, "wrong answer to a batch");

  // 1 and "1" are different requests.
  const auto cancelled =
      Serve(Call(1, "slow").dump() + "\n" + Call("1", "slow").dump() + "\n" + Cancel(1).dump() +
            "\n" + Cancel(nullptr).dump() + "\n" + Cancel(9).dump() + "\n");
  Expect(cancelled.size() == 1 && cancelled.contains("\"1\""),
         "the client cancelled another call, or got an answer for a cancelled call");

  std::string many;
  for (int id = 0; id < 100; ++id) {
    many += Call(id, "fast").dump() + "\n";
  }
  Expect(Serve(many).size() == 100, "lost a call above the limit");
  TestFullServer();
  TestDepth();
  return 0;
}
