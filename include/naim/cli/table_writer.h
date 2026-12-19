#pragma once

#include <iosfwd>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace naim::cli {

// Writes a JSON answer for a person: a list of objects is a table with the
// simple values, and an object has one line for each value. --output json gives
// all values.
class TableWriter final {
 public:
  static void Write(const nlohmann::json& answer, std::ostream& out);

 private:
  static bool IsTable(const nlohmann::json& value);
  static void WriteTable(const nlohmann::json& rows, std::ostream& out);
  static std::string Cell(const nlohmann::json& value);
};

}  // namespace naim::cli
