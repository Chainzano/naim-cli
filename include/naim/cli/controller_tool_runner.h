#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "naim/api/mcp/mcp_tool_runner.h"
#include "naim/client/client_credentials.h"
#include "naim/client/client_options.h"
#include "naim/client/client_response.h"
#include "naim/client/http_transport.h"

namespace naim::cli {

// Runs the MCP tools in the controller, through its MCP endpoint. Several
// threads can use it.
class ControllerToolRunner final : public controller::McpToolRunner {
 public:
  ControllerToolRunner(const std::string& address, client::ClientCredentials credentials,
                       client::ClientOptions options);

  nlohmann::json Run(const std::string& tool, const nlohmann::json& arguments) override;

 private:
  // The reason of an answer that is not a result.
  static std::string Reason(const client::ClientResponse& response,
                            const nlohmann::json& answer);

  client::HttpTransport transport_;
  client::ClientCredentials credentials_;
};

}  // namespace naim::cli
