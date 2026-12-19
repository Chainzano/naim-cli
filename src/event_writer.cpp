#include "naim/cli/event_writer.h"

#include <nlohmann/json.hpp>
#include <ostream>
#include <utility>

namespace naim::cli {

using nlohmann::json;

bool EventWriter::OnEvent(const client::ServerEvent& event) {
  auto data = json::parse(event.data, nullptr, false);
  if (data.is_discarded()) {
    data = event.data;
  }
  json line{{"event", event.name}, {"data", std::move(data)}};
  if (!event.id.empty()) {
    line["id"] = event.id;
  }
  // A reader must get an event before the next one comes.
  out_ << line.dump(-1, ' ', false, json::error_handler_t::replace) << std::endl;
  return out_.good();
}

}  // namespace naim::cli
