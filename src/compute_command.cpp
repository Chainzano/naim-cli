#include "naim/cli/compute_command.h"

#include <CLI/CLI.hpp>
#include <stdexcept>

#include "naim/cli/child_process.h"
#include "naim/client/client_request_error.h"

#ifdef __linux__
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "naim/client/client.h"
#include "naim/client/controller_address.h"
#include "naim/client/model_cache.h"
#include "naim/core/atomic_file.h"
#include "naim/host/app/hostd_system_telemetry_collector.h"
#include "naim/security/crypto_utils.h"
#endif

namespace naim::cli {

ComputeCommand::ComputeCommand(CLI::App &module)
    : command_(module.add_subcommand("compute", "Run inference on a local GPU")) {
  command_->subcommand_fallthrough(false);
  command_->add_option("--config", config_, "Path to the local model catalog")->required();
  command_->add_option("--device", device_, "NVIDIA device index")->required();
  command_->add_option("--action", action_, "inventory, sync, fetch, infer, or unload")
      ->required()
      ->check(CLI::IsMember({"inventory", "sync", "fetch", "infer", "unload"}));
  command_->add_option("--model", model_, "Catalog model ID for inference");
  command_->add_option("--min-vram-mib", minimum_, "Minimum free VRAM for inference");
}

bool ComputeCommand::Selected() const { return command_->parsed(); }

#ifdef __linux__
namespace {

using Json = nlohmann::json;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::uint64_t kMaxVramMib = 1U << 24U;
constexpr std::string_view kRuntime = "/opt/rc-naim/run.cjs";

void Require(bool condition, std::string_view message) {
  if (!condition) {
    throw std::runtime_error(std::string(message));
  }
}

bool IsHex(std::string_view text, std::size_t count) {
  return text.size() == count && text.find_first_not_of("0123456789abcdef") == text.npos;
}

bool ValidModelId(std::string_view id) {
  constexpr std::string_view alnum =
      "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  return !id.empty() && id.size() <= 48 && alnum.find(id.front()) != alnum.npos &&
         id.find_first_not_of(
             "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKL"
             "MNOPQRSTUVWXYZ._-") == id.npos;
}

std::string Trim(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == text.npos) {
    return {};
  }
  return std::string(text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
}

std::uint64_t NowMillis() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

std::uint64_t Unsigned(const Json &value, std::uint64_t limit) {
  Require(value.is_number_unsigned() && value.get<std::uint64_t>() <= limit,
          "The compute catalog contains a number outside its permitted range.");
  return value.get<std::uint64_t>();
}

Json ReadJson(const fs::path &path) {
  Require(fs::is_regular_file(path) && fs::file_size(path) <= 64U * 1024U,
          "The compute catalog or residence state is invalid.");
  std::ifstream input(path);
  return Json::parse(input);
}

fs::path LocalPath(const Json &item, bool mount_source = false) {
  const auto value = item.get<std::string>();
  Require(value.find('\0') == value.npos && value.find_first_of("\r\n") == value.npos &&
              fs::path(value).is_absolute(),
          "Use absolute local paths in the compute catalog.");
  const auto path = fs::canonical(value);
  Require(!mount_source || (fs::is_regular_file(path) &&
                            path.string().find_first_of(",\"\r\n") == path.string().npos),
          "A container mount requires a regular file and a path with no commas "
          "or quotation marks.");
  return path;
}

struct Library {
  std::shared_ptr<client::Client> client;
  fs::path directory;
  std::uint64_t quota = 0;
  Json sizes = Json::object();
};

// Use the controller identity and the exact local policy as the snapshot key.
// Never persist the access key or a controller file path with the snapshot.
Library Synchronize(const Json &data, const fs::path &state, bool refresh) {
  const auto &source = data.at("library");
  const auto url = source.at("controller").get<std::string>();
  const client::ControllerAddress address(url);
  Require(address.UsesTls() || address.Host() == "127.0.0.1" || address.Host() == "::1",
          "Use HTTPS or a loopback controller.");
  const auto directory = LocalPath(source.at("cache_dir"));
  const auto key_file = LocalPath(source.at("access_key_file"));
  struct stat st{};
  Require(stat(directory.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == geteuid() &&
              !(st.st_mode & 0077) &&
              directory.string().find_first_of(",\"\r\n") == std::string::npos,
          "The model cache requires a private local directory.");
  Require(stat(key_file.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
              !(st.st_mode & 0077) && st.st_size > 0 && st.st_size <= 4096,
          "Use an owner-only access key file.");
  const auto ttl = Unsigned(source.at("sync_seconds"), 3600);
  const auto quota = Unsigned(source.at("max_cache_bytes"), 1ULL << 50);
  Require(ttl && quota, "Use positive synchronization and cache limits.");
  std::ifstream input(key_file);
  std::string key;
  std::getline(input, key);
  Require(!key.empty() && input.peek() == EOF, "Expected one access key.");
  client::ClientOptions options;
  options.connect_timeout = 3s;
  options.timeout = 30s;
  options.max_response_bytes = 16U * 1024U * 1024U;
  Library result{
      std::make_shared<client::Client>(url, client::ClientCredentials::AccessKey(key), options),
      directory, quota};
  const auto snapshot = state / "library-snapshot.json";
  const auto policy = ComputeSha256Hex(data.dump() + "\n" + ComputeSha256Hex(key));
  const auto now = NowMillis();
  if (!refresh && fs::is_regular_file(snapshot)) {
    try {
      const auto saved = ReadJson(snapshot);
      const auto sampled = Unsigned(saved.at("updated_ms"), now);
      if (saved.at("policy") == policy && now - sampled < ttl * 1000 &&
          saved.at("sizes").is_object()) {
        result.sizes = saved.at("sizes");
        return result;
      }
    } catch (const std::exception &) {
      // Ignore a damaged or future snapshot and require a new controller response.
    }
  }
  const auto response = result.client->Call({.operation = "models.list", .timeout = 5s});
  Require(response.Succeeded(), "NAIM model library synchronization failed.");
  const auto payload = response.Json();
  const auto &items = payload.at("items");
  Require(items.is_array(), "Invalid NAIM library response.");
  for (const auto &entry : data.at("models")) {
    const auto id = entry.at("library_id").get<std::string>();
    Require(id.starts_with("model-") && IsHex(std::string_view(id).substr(6), 64),
            "Use the full model ID from models.list.");
    const Json *match = nullptr;
    for (const auto &item : items) {
      if (!item.contains("id") || item.at("id") != id) continue;
      Require(!match, "Ambiguous model ID in the NAIM library.");
      match = &item;
    }
    if (!match || !match->value("compute_export", false) || match->at("format") != "gguf" ||
        match->at("part_count") != 1 || match->at("size_bytes") > quota)
      continue;
    const auto size = Unsigned(match->at("size_bytes"), quota);
    if (size > 0) result.sizes[id] = size;
  }
  WriteLocalFileAtomically(
      snapshot,
      Json{{"policy", policy}, {"updated_ms", now}, {"sizes", result.sizes}}.dump() + "\n");
  std::cerr << "NAIM_LIBRARY_SYNC " << result.sizes.size() << '\n';
  return result;
}

struct Model {
  std::string id;
  fs::path path;
  std::string sha256;
  std::uint64_t vram_mib;
  std::string library_id = {};
};

struct Catalog {
  std::string image;
  fs::path runtime;
  fs::path state;
  std::uint64_t reserve_mib;
  std::uint64_t idle_seconds;
  std::vector<Model> models;
  std::optional<Library> library = std::nullopt;
};

bool CacheModel(const Catalog &catalog, const Model &model) {
  const auto &lib = catalog.library.value();
  const bool fetched = client::EnsureModelCached(
      *lib.client, model.library_id, model.sha256,
      lib.sizes.at(model.library_id).get<std::uint64_t>(), lib.directory, lib.quota);
  std::cerr << (fetched ? "NAIM_CACHE_DOWNLOAD " : "NAIM_CACHE_HIT ") << model.id << '\n';
  return fetched;
}

Catalog ReadCatalog(const std::string &path, unsigned device, std::string_view action) {
  Require(fs::path(path).is_absolute(), "Use an absolute compute catalog path.");
  const auto data = ReadJson(path);
  const auto &devices = data.at("devices");
  Require(devices.is_array() && !devices.empty() && devices.size() <= 16,
          "Configure between one and sixteen compute devices.");
  std::set<unsigned> selected;
  for (const auto &entry : devices) {
    const auto index = static_cast<unsigned>(Unsigned(entry, 999));
    Require(selected.insert(index).second, "A device is listed twice in the compute catalog.");
  }
  Require(selected.contains(device), "The NVIDIA device is outside the configured device list.");

  Catalog catalog{
      .image = data.at("image").get<std::string>(),
      .runtime = LocalPath(data.at("runtime"), true),
      .state = LocalPath(data.at("state_dir")),
      .reserve_mib = Unsigned(data.at("reserve_mib"), kMaxVramMib),
      .idle_seconds = Unsigned(data.at("idle_seconds"), 86400),
      .models = {},
  };
  struct stat status{};
  Require(stat(catalog.state.c_str(), &status) == 0 && S_ISDIR(status.st_mode) &&
              status.st_uid == geteuid() && (status.st_mode & 0022) == 0,
          "The compute state directory must be private and owned by the "
          "current user.");
  Require(
      catalog.image.starts_with("sha256:") && IsHex(std::string_view(catalog.image).substr(7), 64),
      "Use the SHA-256 ID of a local container image.");
  Require(catalog.idle_seconds > 0, "The model idle timeout must be greater than zero.");
  const auto &entries = data.at("models");
  Require(entries.is_array() && !entries.empty() && entries.size() <= 32,
          "Configure between one and thirty-two compute models.");
  if (action == "unload") return catalog;
  if (data.contains("library")) {
    catalog.library = Synchronize(data, catalog.state, action != "inventory");
  } else {
    Require(action != "sync" && action != "fetch", "Configure a model library first.");
  }
  std::set<std::string> ids;
  for (const auto &entry : entries) {
    Model model{entry.at("id").get<std::string>(),
                {},
                entry.at("sha256").get<std::string>(),
                Unsigned(entry.at("vram_mib"), kMaxVramMib)};
    if (catalog.library) {
      Require(!entry.contains("path"), "A library model cannot specify a local path.");
      model.library_id = entry.at("library_id").get<std::string>();
      model.path = catalog.library->directory / (model.sha256 + ".gguf");
    } else {
      model.path = LocalPath(entry.at("path"), true);
    }
    Require(ValidModelId(model.id) && ids.insert(model.id).second && IsHex(model.sha256, 64) &&
                model.path.extension() == ".gguf" && model.vram_mib > 0,
            "The compute catalog contains an invalid or duplicate model.");
    if (!catalog.library || catalog.library->sizes.contains(model.library_id))
      catalog.models.push_back(std::move(model));
  }
  return catalog;
}

struct FileCloser {
  void operator()(std::FILE *file) const { std::fclose(file); }
};

using TempFile = std::unique_ptr<std::FILE, FileCloser>;

struct CommandResult {
  int code;
  std::string text;
};

CommandResult RunCommand(std::vector<std::string> command, std::string timeout,
                         std::FILE *in = nullptr, std::size_t limit = 4096) {
  TempFile output(std::tmpfile());
  TempFile empty(std::fopen("/dev/null", "r"));
  Require(output && empty, "Cannot open local command streams.");
  command.insert(command.begin(), {"timeout", "--kill-after=2s", std::move(timeout)});
  const auto status = ChildProcess::Run(std::move(command), in ? in : empty.get(), output.get());
  Require(std::fseek(output.get(), 0, SEEK_SET) == 0, "Cannot read local command output.");
  std::string text(limit + 1U, '\0');
  const auto size = std::fread(text.data(), 1, text.size(), output.get());
  Require(std::ferror(output.get()) == 0 && size <= limit, "Local command output is invalid.");
  text.resize(size);
  return {status, std::move(text)};
}

struct Gpu {
  std::string uuid;
  std::string name;
  std::uint64_t total;
  std::uint64_t free;
  std::uint64_t observed;
};

Gpu SampleGpu(const std::string &selector, bool by_uuid = false) {
  const auto memory = RunCommand({"nvidia-smi", "--id=" + selector,
                                  "--query-gpu=index,memory.total,memory.used,"
                                  "memory.free,utilization.gpu,temperature.gpu",
                                  "--format=csv,noheader,nounits"},
                                 "4s");
  const auto observed = NowMillis();
  const auto snapshot =
      hostd::HostdSystemTelemetryCollector::ParseNvidiaSmiQueryOutput(memory.text);
  Require(memory.code == 0 && snapshot && !snapshot->degraded && snapshot->devices.size() == 1,
          "Cannot read NVIDIA memory telemetry.");
  const auto &sample = snapshot->devices.front();
  Require(sample.total_vram_mb > 0 && sample.free_vram_mb >= 0 &&
              sample.free_vram_mb <= sample.total_vram_mb &&
              (by_uuid || sample.gpu_device == selector),
          "The NVIDIA device returned invalid memory telemetry.");
  const auto identity = RunCommand(
      {"nvidia-smi", "--id=" + selector, "--query-gpu=uuid,name", "--format=csv,noheader,nounits"},
      "4s");
  const auto line = Trim(identity.text);
  const auto separator = line.find(',');
  Require(identity.code == 0 && separator != line.npos && line.find_first_of("\r\n") == line.npos,
          "Cannot read NVIDIA device identity.");
  auto uuid = Trim(std::string_view(line).substr(0, separator));
  auto name = Trim(std::string_view(line).substr(separator + 1));
  Require(uuid.size() == 40 && uuid.starts_with("GPU-") &&
              uuid.find_first_not_of("0123456789abcdefABCDEF-", 4) == uuid.npos && !name.empty() &&
              name.size() <= 128 && (!by_uuid || uuid == selector),
          "The NVIDIA device returned an invalid identity.");
  return {std::move(uuid), std::move(name), static_cast<std::uint64_t>(sample.total_vram_mb),
          static_cast<std::uint64_t>(sample.free_vram_mb), observed};
}

class DeviceLock {
 public:
  explicit DeviceLock(const fs::path &path) {
    // A bounded child keeps the lock if its parent is interrupted.
    fd_ = open(path.c_str(), O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_RDWR, 0600);
    if (fd_ == -1) {
      throw std::runtime_error("Cannot open the compute GPU lock.");
    }
    struct stat status{};
    if (fstat(fd_, &status) != 0 || !S_ISREG(status.st_mode) || status.st_uid != geteuid()) {
      close(fd_);
      throw std::runtime_error("The compute GPU lock has invalid ownership or type.");
    }
    acquired_ = flock(fd_, LOCK_EX | LOCK_NB) == 0;
    if (!acquired_ && errno != EWOULDBLOCK) {
      close(fd_);
      throw std::runtime_error("Cannot lock the compute GPU.");
    }
  }

  DeviceLock(const DeviceLock &) = delete;
  DeviceLock &operator=(const DeviceLock &) = delete;
  ~DeviceLock() { close(fd_); }
  bool Acquired() const { return acquired_; }

 private:
  int fd_;
  bool acquired_;
};

struct Residence {
  std::string container;
  std::string model;
  std::string sha256;
  std::uint64_t last_used;
  bool active;
};

std::optional<Residence> ReadResidence(const fs::path &path) {
  if (!fs::exists(path)) {
    return std::nullopt;
  }
  const auto value = ReadJson(path);
  Residence result{value.at("container").get<std::string>(), value.at("model").get<std::string>(),
                   value.at("sha256").get<std::string>(),
                   value.at("last_used").get<std::uint64_t>(), value.at("active").get<bool>()};
  Require(result.container.starts_with("naim-warm-") &&
              IsHex(std::string_view(result.container).substr(10), 32) &&
              ValidModelId(result.model) && IsHex(result.sha256, 64),
          "The compute residence state contains an invalid entry.");
  return result;
}

void SaveResidence(const fs::path &path, const Residence &resident) {
  WriteLocalFileAtomically(path, Json{{"container", resident.container},
                                      {"model", resident.model},
                                      {"sha256", resident.sha256},
                                      {"last_used", resident.last_used},
                                      {"active", resident.active}}
                                         .dump() +
                                     "\n");
}

constexpr std::string_view kOwnerLabel = "org.naim.compute.owner";
constexpr std::string_view kDeviceLabel = "org.naim.compute.device";

std::string Owner(const Catalog &catalog, const Gpu &gpu) {
  return ComputeSha256Hex(catalog.state.string() + "\n" + gpu.uuid);
}

std::string ContainerId(const Residence &resident, const std::string &owner) {
  const auto result = RunCommand(
      {"docker", "ps", "-aq", "--no-trunc", "--filter", "name=^/" + resident.container + "$",
       "--filter", "label=" + std::string(kOwnerLabel) + "=" + owner},
      "5s");
  Require(result.code == 0, "Cannot verify the compute container owner.");
  const auto id = Trim(result.text);
  Require(id.empty() || IsHex(id, 64), "The compute container identity is ambiguous.");
  return id;
}

void RemoveResidence(const fs::path &state, const Residence &resident, const Gpu &gpu,
                     const std::string &owner, std::string_view reason) {
  const auto id = ContainerId(resident, owner);
  if (!id.empty()) {
    const auto removed = RunCommand({"docker", "rm", "--force", id}, "8s");
    Require(removed.code == 0 || ContainerId(resident, owner).empty(),
            "Cannot unload the owned compute container.");
  }
  fs::remove(state);
  std::cerr << "NAIM_MODEL_EVICT " << resident.model << ' ' << gpu.uuid << ' ' << resident.container
            << ' ' << reason << '\n';
}

bool Ready(const Residence &resident, const std::string &id) {
  if (id.empty()) {
    return false;
  }
  const auto health =
      RunCommand({"docker", "exec", id, "node", std::string(kRuntime), "--health"}, "2s");
  return health.code == 0 && Trim(health.text) == resident.model;
}

std::string Fingerprint(const Catalog &catalog, const Model &model) {
  return ComputeSha256Hex(catalog.image + "\n" + ComputeFileSha256Hex(catalog.runtime.string()) +
                          "\n" + model.path.string() + "\n" + model.sha256);
}

std::string_view EvictionReason(const Catalog &catalog, const Gpu &gpu, const Residence &resident) {
  if (resident.active) {
    return "interrupted";
  }
  if (gpu.free < catalog.reserve_mib) {
    return "pressure";
  }
  const auto now = NowMillis();
  if (resident.last_used > now || now - resident.last_used >= catalog.idle_seconds * 1000U) {
    return "idle";
  }
  const auto model = std::ranges::find(catalog.models, resident.model, &Model::id);
  if (model == catalog.models.end() || Fingerprint(catalog, *model) != resident.sha256) {
    return "catalog";
  }
  return {};
}

std::string BindMount(const fs::path &path, const std::string &target) {
  return "type=bind,src=" + path.string() + ",dst=" + target + ",readonly";
}

Residence LoadModel(const Catalog &catalog, const fs::path &state, const Gpu &gpu,
                    const Model &model, const std::string &owner) {
  Require(ComputeFileSha256Hex(model.path.string()) == model.sha256,
          "The GGUF file does not match the SHA-256 in the catalog.");
  Residence resident{"naim-warm-" + ComputeSha256Hex(RandomTokenBase64()).substr(0, 32), model.id,
                     Fingerprint(catalog, model), NowMillis(), true};
  SaveResidence(state, resident);
  try {
    const auto run = RunCommand({"docker",
                                 "run",
                                 "--detach",
                                 "--rm",
                                 "--name",
                                 resident.container,
                                 "--pull",
                                 "never",
                                 "--label",
                                 std::string(kOwnerLabel) + "=" + owner,
                                 "--label",
                                 std::string(kDeviceLabel) + "=" + gpu.uuid,
                                 "--gpus",
                                 "device=" + gpu.uuid,
                                 "--network",
                                 "none",
                                 "--read-only",
                                 "--tmpfs",
                                 "/tmp:rw,noexec,nosuid,nodev,size=64m",
                                 "--cap-drop",
                                 "ALL",
                                 "--security-opt",
                                 "no-new-privileges",
                                 "--pids-limit",
                                 "128",
                                 "--memory",
                                 "4g",
                                 "--cpus",
                                 "2",
                                 "--mount",
                                 BindMount(catalog.runtime, std::string(kRuntime)),
                                 "--mount",
                                 BindMount(model.path, "/opt/rc-naim/" + model.id + ".gguf"),
                                 "--env",
                                 "NAIM_MODEL_ID=" + model.id,
                                 "--entrypoint",
                                 "node",
                                 catalog.image,
                                 std::string(kRuntime),
                                 "--serve"},
                                "15s");
    const auto id = Trim(run.text);
    Require(run.code == 0 && IsHex(id, 64), "Cannot start the compute model container.");
    const auto deadline = Clock::now() + 30s;
    while (Clock::now() < deadline) {
      if (Ready(resident, id)) {
        std::cerr << "NAIM_MODEL_LOAD " << model.id << ' ' << gpu.uuid << ' ' << resident.container
                  << '\n';
        return resident;
      }
      if (ContainerId(resident, owner).empty()) {
        break;
      }
      std::this_thread::sleep_for(150ms);
    }
    throw std::runtime_error("The NAIM model did not become ready.");
  } catch (...) {
    RemoveResidence(state, resident, gpu, owner, "load_failed");
    throw;
  }
}

LocalResult Inventory(const Catalog &catalog, const Gpu &gpu, bool available,
                      const std::optional<Residence> &resident) {
  Json cold = Json::array();
  Json warm = Json::array();
  if (available) {
    if (resident) {
      warm.push_back(resident->model);
    }
    for (const auto &model : catalog.models) {
      if ((resident && resident->model == model.id) ||
          gpu.free >= catalog.reserve_mib + model.vram_mib) {
        cold.push_back(model.id);
      }
    }
  }
  Json report{{"uuid", gpu.uuid},
              {"name", gpu.name},
              {"total_mib", gpu.total},
              {"free_mib", gpu.free},
              {"observed_ms", gpu.observed},
              {"catalog", std::move(cold)},
              {"models", std::move(warm)}};
  return {.answer = report, .text = report.dump() + "\n", .failure = {}};
}

TempFile ReadPrompt() {
  std::array<char, 4097> bytes{};
  const auto size = std::fread(bytes.data(), 1, bytes.size(), stdin);
  Require(std::ferror(stdin) == 0 && size != 0 && size <= 4096,
          "Supply a nonempty prompt of at most 4096 bytes.");
  TempFile input(std::tmpfile());
  Require(input && std::fwrite(bytes.data(), 1, size, input.get()) == size &&
              std::fseek(input.get(), 0, SEEK_SET) == 0,
          "Cannot stage the inference prompt.");
  return input;
}

LocalResult Infer(const Catalog &catalog, const Gpu &gpu, const fs::path &state, const Model &model,
                  std::optional<Residence> resident, std::uint64_t minimum,
                  const std::string &owner, std::FILE *prompt) {
  if (catalog.library && (!resident || resident->model != model.id)) {
    Require(gpu.free >= minimum, "Insufficient VRAM for this request.");
    CacheModel(catalog, model);
  }
  if (resident && resident->model != model.id) {
    RemoveResidence(state, *resident, gpu, owner, "switch");
    resident.reset();
  }

  const auto memory = SampleGpu(gpu.uuid, true);
  const auto required = std::max(minimum, catalog.reserve_mib + (resident ? 0U : model.vram_mib));
  Require(memory.free >= required, "The selected NVIDIA device has insufficient free VRAM.");
  if (!resident) {
    resident = LoadModel(catalog, state, gpu, model, owner);
  } else {
    resident->active = true;
    SaveResidence(state, *resident);
    std::cerr << "NAIM_MODEL_REUSE " << model.id << ' ' << gpu.uuid << ' ' << resident->container
              << '\n';
  }

  try {
    Require(SampleGpu(gpu.uuid, true).free >= catalog.reserve_mib,
            "The loaded model leaves less than the configured VRAM reserve.");
    const auto id = ContainerId(*resident, owner);
    Require(!id.empty(), "The owned compute container disappeared.");
    const auto result = RunCommand(
        {"docker", "exec", "--interactive", id, "node", std::string(kRuntime), "--complete"}, "40s",
        prompt, 24U * 1024U);
    Require(result.code == 0 && !result.text.empty(), "The NAIM inference request failed.");
    resident->active = false;
    resident->last_used = NowMillis();
    SaveResidence(state, *resident);
    return {.answer = Json{{"output", result.text}}, .text = result.text, .failure = {}};
  } catch (...) {
    RemoveResidence(state, *resident, gpu, owner, "infer_failed");
    throw;
  }
}

}  // namespace
#endif

LocalResult ComputeCommand::Run(const GlobalOptions &options) const {
  (void)options;
#ifdef __linux__
  const bool inference = action_ == "infer";
  const bool needs_model = inference || action_ == "fetch";
  if ((needs_model ? !ValidModelId(model_) : !model_.empty()) || (!inference && minimum_ != 0) ||
      minimum_ > kMaxVramMib) {
    throw client::ClientRequestError(
        "Use a catalog model ID and a valid VRAM minimum for inference.");
  }

  const auto catalog = ReadCatalog(config_, device_, action_);
  if (action_ == "sync") {
    Json ids = Json::array();
    for (const auto &model : catalog.models) ids.push_back(model.id);
    Json report{{"catalog", ids}};
    return {.answer = report, .text = report.dump() + "\n", .failure = {}};
  }
  const auto selected = std::ranges::find(catalog.models, model_, &Model::id);
  if (needs_model && selected == catalog.models.end()) {
    throw client::ClientRequestError(
        "The requested model is absent from the local compute catalog.");
  }
  if (action_ == "fetch") {
    Json report{{"model", model_},
                {"sha256", selected->sha256},
                {"downloaded", CacheModel(catalog, *selected)}};
    return {.answer = report, .text = report.dump() + "\n", .failure = {}};
  }
  TempFile prompt;
  if (inference) {
    prompt = ReadPrompt();
  }

  auto gpu = SampleGpu(std::to_string(device_));
  const auto state = catalog.state / (gpu.uuid + ".json");
  const auto owner = Owner(catalog, gpu);
  const DeviceLock lock(catalog.state / (gpu.uuid + ".lock"));
  if (!lock.Acquired()) {
    if (action_ == "inventory") {
      return Inventory(catalog, gpu, false, std::nullopt);
    }
    throw std::runtime_error("The compute GPU is busy.");
  }

  auto resident = ReadResidence(state);
  if (action_ == "unload") {
    if (resident) {
      RemoveResidence(state, *resident, gpu, owner, "requested");
    }
    return {};
  }
  if (resident) {
    auto reason = EvictionReason(catalog, gpu, *resident);
    if (reason.empty() && !Ready(*resident, ContainerId(*resident, owner))) {
      reason = "unavailable";
    }
    if (!reason.empty()) {
      RemoveResidence(state, *resident, gpu, owner, reason);
      resident.reset();
      gpu = SampleGpu(gpu.uuid, true);
    }
  }
  if (inference) {
    return Infer(catalog, gpu, state, *selected, std::move(resident), minimum_, owner,
                 prompt.get());
  }
  return Inventory(catalog, gpu, true, resident);
#else
  throw client::ClientRequestError("Local GPU compute requires Linux.");
#endif
}

}  // namespace naim::cli
