#include "naim/cli/db_init_command.h"

#include <CLI/CLI.hpp>

#include "naim/state/sqlite_store.h"

namespace naim::cli {

DbInitCommand::DbInitCommand(CLI::App& app) {
  auto* db = app.add_subcommand("db", "The database of a control node on this computer");
  db->require_subcommand(1);
  command_ = db->add_subcommand("init", "Make the database, or update it to this version");
  command_->subcommand_fallthrough(false);
  command_->add_option("--db", db_path_, "The file of the database")->capture_default_str();
}

bool DbInitCommand::Selected() const { return command_->parsed(); }

LocalResult DbInitCommand::Run(const GlobalOptions&) const {
  ControllerStore(db_path_).Initialize();
  return {.answer = {{"db", db_path_}}, .text = "initialized db: " + db_path_ + "\n"};
}

}  // namespace naim::cli
