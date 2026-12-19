#include "naim/cli/controller_tool_runner.h"

#include <stdexcept>
#include <utility>

#include "naim/client/controller_address.h"
#include "naim/operations/route_table.h"

namespace naim::cli {

using nlohmann::json;

ControllerToolRunner::ControllerToolRunner(const std::string& address,
                                           client::ClientCredentials credentials,
                                           client::ClientOptions options)
    : transport_(client::ControllerAddress(address), std::move(options)),
      credentials_(std::move(credentials)) {}

json ControllerToolRunner::Run(const std::string& tool, const json& arguments) {
  const auto* route = operations::RouteTable::Instance().Find("mcp-transport.endpoint");
  // A request without a version header is a request of version 2025-03-26.
  const json message{{"jsonrpc", "2.0"},
                     {"id", 1},
                     {"method", "tools/call"},
                     {"params", {{"name", tool}, {"arguments", arguments}}}};
  const auto response = transport_.Send(
      {.method = route->method, .target = route->path, .body = message.dump()}, credentials_);
  const auto answer = json::parse(response.body, nullptr, false);
  if (response.Succeeded() && answer.is_object() && answer.contains("result")) {
    return answer.at("result");
  }
  throw std::runtime_error(Reason(response, answer));
}

std::string ControllerToolRunner::Reason(const client::ClientResponse& response,
                                         const json& answer) {
  const auto code = answer.is_object() ? answer.value("code", json()) : json();
  if (response.status == 401) {
    return "The controller refused the access key.";
  }
  if (code == "host_forbidden") {
    return "The MCP endpoint of the controller does not accept this address. Use its public "
           "address, or add the host to NAIM_MCP_ALLOWED_HOSTS of the controller.";
  }
  return "The controller did not run the tool: HTTP status " + std::to_string(response.status) +
         (code.is_string() ? ", " + code.get<std::string>() : "") + ".";
}

}  // namespace naim::cli
