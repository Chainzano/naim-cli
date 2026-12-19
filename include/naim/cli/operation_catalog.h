#pragma once

#include <iosfwd>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "naim/operations/operation.h"

namespace naim::cli {

// Shows the operations of the registry.
class OperationCatalog final {
 public:
  // An empty module: all operations. Throws ClientRequestError for a module
  // without an operation.
  static void List(const std::string& module, bool json, std::ostream& out);
  static void Describe(const operations::Operation& operation, bool json, std::ostream& out);

 private:
  static nlohmann::json Json(const operations::Operation& operation);
  static void WriteFields(const std::string& title,
                          const std::vector<operations::OperationField>& fields,
                          std::ostream& out);
};

}  // namespace naim::cli
