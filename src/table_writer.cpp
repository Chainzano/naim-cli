#include "naim/cli/table_writer.h"

#include <algorithm>
#include <ostream>

#include "naim/cli/terminal_text.h"

namespace naim::cli {

using nlohmann::json;

void TableWriter::Write(const json& answer, std::ostream& out) {
  if (IsTable(answer)) {
    WriteTable(answer, out);
  } else if (answer.is_array()) {
    for (const auto& value : answer) {
      out << Cell(value) << "\n";
    }
  } else if (answer.is_object()) {
    for (const auto& [name, value] : answer.items()) {
      if (!IsTable(value)) {
        out << TerminalText::Line(name) << ": " << Cell(value) << "\n";
      }
    }
    for (const auto& [name, value] : answer.items()) {
      if (IsTable(value)) {
        out << "\n" << TerminalText::Line(name) << ":\n";
        WriteTable(value, out);
      }
    }
  } else {
    out << Cell(answer) << "\n";
  }
}

bool TableWriter::IsTable(const json& value) {
  return value.is_array() && !value.empty() &&
         std::ranges::all_of(value, [](const json& row) { return row.is_object(); });
}

void TableWriter::WriteTable(const json& rows, std::ostream& out) {
  constexpr std::size_t kLongest = 60;
  std::vector<std::string> columns;
  for (const auto& row : rows) {
    for (const auto& [name, value] : row.items()) {
      if (!value.is_structured() && !std::ranges::contains(columns, name)) {
        columns.push_back(name);
      }
    }
  }
  if (columns.empty()) {
    for (const auto& row : rows) {
      out << Cell(row) << "\n";
    }
    return;
  }
  // The columns that identify a row come first and stay complete.
  const auto identifies = [](const std::string& name) { return name == "id" || name == "name"; };
  std::ranges::stable_partition(columns, identifies);
  // Keep the original keys for row lookups.
  std::vector<std::vector<std::string>> lines(1);
  for (const auto& name : columns) {
    lines.front().push_back(TerminalText::Line(name));
  }
  for (const auto& row : rows) {
    auto& line = lines.emplace_back();
    for (const auto& name : columns) {
      const auto value = row.find(name);
      const auto text = value == row.end() || value->is_null() ? "" : Cell(*value);
      line.push_back(identifies(name) ? text : TerminalText::Short(text, kLongest));
    }
  }
  std::vector<std::size_t> widths(columns.size());
  for (const auto& line : lines) {
    for (std::size_t at = 0; at < line.size(); ++at) {
      widths[at] = std::max(widths[at], TerminalText::Width(line[at]));
    }
  }
  for (const auto& line : lines) {
    std::string text;
    for (std::size_t at = 0; at < line.size(); ++at) {
      text += line[at] + std::string(widths[at] - TerminalText::Width(line[at]) + 2, ' ');
    }
    out << text.substr(0, text.find_last_not_of(' ') + 1) << "\n";
  }
}

std::string TableWriter::Cell(const json& value) {
  return TerminalText::Line(value.is_string() ? value.get<std::string>() : value.dump());
}

}  // namespace naim::cli
