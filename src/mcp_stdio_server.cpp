#include "naim/cli/mcp_stdio_server.h"

#include <algorithm>
#include <istream>
#include <ostream>
#include <string>
#include <utility>

#include "naim/text/json_depth.h"

namespace naim::cli {

using nlohmann::json;

namespace {

// The controller runs the same number of requests for one access key.
constexpr std::size_t kMaxWorkers = 16;

}  // namespace

McpStdioServer::McpStdioServer(std::istream& in, std::ostream& out,
                               controller::McpToolRunner& tools, std::stop_source stop)
    : in_(in), out_(out), protocol_(tools), stop_(std::move(stop)) {}

void McpStdioServer::Run(const std::chrono::milliseconds end_time) {
  Read();
  {
    std::unique_lock lock(mutex_);
    end_of_input_ = true;
    changed_.notify_all();
    changed_.wait_for(lock, end_time, [this] { return calls_.empty(); });
  }
  stop_.request_stop();
  workers_.clear();
}

void McpStdioServer::Read() {
  for (std::string line; std::getline(in_, line);) {
    if (line.find_first_not_of(" \t\r") != std::string::npos) {
      Answer(line);
    }
  }
}

void McpStdioServer::Answer(const std::string& line) {
  const bool too_deep = JsonDepth::IsTooDeep(line);
  auto message = too_deep ? json() : json::parse(line, nullptr, false);
  if (IsSlow(message)) {
    Add(std::move(message));
    return;
  }
  if (message.is_object() && message.value("method", json()) == "notifications/cancelled") {
    Cancel(message);
    return;
  }
  const auto answer = too_deep                 ? controller::McpProtocol::DepthError()
                      : message.is_discarded() ? controller::McpProtocol::ParseError()
                                               : protocol_.Handle(message, nullptr);
  const std::lock_guard lock(mutex_);
  Print(answer);
}

bool McpStdioServer::IsSlow(const json& message) {
  return message.is_array() ||
         (message.is_object() && message.value("method", json()) == "tools/call");
}

void McpStdioServer::Add(json message) {
  auto id = message.is_object() ? message.value("id", json()) : json();
  const std::lock_guard lock(mutex_);
  calls_.push_back({.message = std::move(message), .id = std::move(id)});
  if (workers_.size() < std::min(calls_.size(), kMaxWorkers)) {
    workers_.emplace_back([this] { Work(); });
  }
  changed_.notify_all();
}

void McpStdioServer::Cancel(const json& message) {
  const auto params = message.value("params", json());
  const auto id = params.is_object() ? params.value("requestId", json()) : json();
  if (id.is_null()) {
    return;
  }
  const std::lock_guard lock(mutex_);
  calls_.remove_if([&](const Call& call) { return !call.active && call.id == id; });
  for (auto& call : calls_) {
    call.cancelled = call.cancelled || call.id == id;
  }
}

void McpStdioServer::Work() {
  std::unique_lock lock(mutex_);
  while (true) {
    changed_.wait(lock, [this] { return end_of_input_ || Waiting() != calls_.end(); });
    const auto call = Waiting();
    if (call == calls_.end()) {
      return;
    }
    call->active = true;
    lock.unlock();
    const auto answer = protocol_.Handle(call->message, nullptr);
    lock.lock();
    if (!call->cancelled) {
      Print(answer);
    }
    calls_.erase(call);
    changed_.notify_all();
  }
}

std::list<McpStdioServer::Call>::iterator McpStdioServer::Waiting() {
  return std::ranges::find(calls_, false, &Call::active);
}

void McpStdioServer::Print(const controller::McpAnswer& answer) {
  if (answer.body) {
    // A dump has no line end. A wrong byte of an error text must not stop it.
    out_ << answer.body->dump(-1, ' ', false, json::error_handler_t::replace) << '\n'
         << std::flush;
  }
}

}  // namespace naim::cli
