#pragma once

#include <chrono>
#include <condition_variable>
#include <iosfwd>
#include <list>
#include <mutex>
#include <nlohmann/json.hpp>
#include <stop_token>
#include <thread>
#include <vector>

#include "naim/api/mcp/mcp_answer.h"
#include "naim/api/mcp/mcp_protocol.h"
#include "naim/api/mcp/mcp_tool_runner.h"

namespace naim::cli {

// Serves one MCP client over two streams. Each line is one JSON message. The
// tool calls run in other threads, so the client can cancel them, and each
// other message gets its answer at once.
class McpStdioServer final {
 public:
  // Several threads use the runner at the same time. `stop` must end its active
  // calls.
  McpStdioServer(std::istream& in, std::ostream& out, controller::McpToolRunner& tools,
                 std::stop_source stop);

  // At the end of the input it waits for the calls, but not longer than the
  // time. Then it stops them.
  void Run(std::chrono::milliseconds end_time = std::chrono::seconds(10));

 private:
  struct Call {
    nlohmann::json message;
    // null: a batch of messages. Nothing can cancel it.
    nlohmann::json id;
    bool active = false;
    bool cancelled = false;
  };

  static bool IsSlow(const nlohmann::json& message);
  void Read();
  void Answer(const std::string& line);
  void Add(nlohmann::json message);
  void Cancel(const nlohmann::json& message);
  // A thread that runs the calls, the oldest first.
  void Work();
  // The caller of these functions has the mutex.
  std::list<Call>::iterator Waiting();
  void Print(const controller::McpAnswer& answer);

  std::istream& in_;
  std::ostream& out_;
  controller::McpProtocol protocol_;
  std::stop_source stop_;
  // For the output and the calls.
  std::mutex mutex_;
  std::condition_variable changed_;
  bool end_of_input_ = false;
  // The calls that wait or run.
  std::list<Call> calls_;
  // Last: the threads use the other members.
  std::vector<std::jthread> workers_;
};

}  // namespace naim::cli
