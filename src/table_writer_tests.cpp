#include "naim/cli/table_writer.h"

#include <sstream>
#include <stdexcept>
#include <string>

namespace {

using nlohmann::json;

void ExpectText(const json& answer, const std::string& expected) {
  std::ostringstream out;
  naim::cli::TableWriter::Write(answer, out);
  if (out.str() != expected) {
    throw std::runtime_error("table_writer_tests: wrong text of " + answer.dump() + ":\n" +
                             out.str());
  }
}

}  // namespace

int table_writer_tests() {
  ExpectText(json::parse(R"([{"count":12,"name":"a"},{"name":"Имя","more":{"x":1},"on":true}])"),
             "name  count  on\n"
             "a     12\n"
             "Имя          true\n");
  ExpectText(json::parse(R"({"items":[{"id":"a"}],"none":[],"state":"ok","more":{"x":1}})"),
             "more: {\"x\":1}\n"
             "none: []\n"
             "state: ok\n"
             "\n"
             "items:\n"
             "id\n"
             "a\n");
  // A control character can change the terminal.
  ExpectText(json{{"text", "a\n\u001b[2J"}}, "text: a  [2J\n");
  ExpectText(json::array({json{{"text", std::string(61, 'a')}}}),
             "text\n" + std::string(57, 'a') + "...\n");
  ExpectText(json::array({1, "a"}), "1\na\n");
  ExpectText("a", "a\n");
  // Rows without a simple value.
  ExpectText(json::array({json{{"a", json::object()}}}), "\n\n");
  return 0;
}
