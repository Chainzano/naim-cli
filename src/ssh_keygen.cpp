#include "naim/cli/ssh_keygen.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#include "naim/cli/child_process.h"
#include "naim/cli/private_file.h"
#include "naim/client/client_request_error.h"

namespace naim::cli {

using client::ClientRequestError;

namespace {

bool NeedsPemPublicKey(const std::filesystem::path& key) {
  auto public_key = key;
  public_key += ".pub";
  std::error_code error;
  if (std::filesystem::exists(public_key, error) || !std::filesystem::is_regular_file(key, error)) {
    return false;
  }

  std::array<char, 64> header{};
  std::ifstream file(key);
  file.getline(header.data(), header.size());
  const std::string_view type(header.data());
  return type.starts_with("-----BEGIN PRIVATE KEY-----") ||
         type.starts_with("-----BEGIN ENCRYPTED PRIVATE KEY-----") ||
         type.starts_with("-----BEGIN RSA PRIVATE KEY-----");
}

std::string ReadPublicKey(const std::filesystem::path& path) {
  std::ifstream file(path);
  std::string line;
  std::getline(file, line);
  if (line.ends_with('\r')) {
    line.pop_back();
  }
  if (line.starts_with("ssh-") || line.starts_with("ecdsa-") || line.starts_with("sk-")) {
    return line;
  }
  return {};
}

}  // namespace

const std::string& SshKeygen::PemPublicKey() {
  if (pem_public_key_.empty() && NeedsPemPublicKey(key_)) {
    pem_public_key_ = Run({"-y", "-f", key_}, "");
  }
  return pem_public_key_;
}

std::string SshKeygen::PublicKey() {
  auto public_key = ReadPublicKey(key_);
  if (!public_key.empty()) {
    return public_key;
  }
  auto sidecar = key_;
  sidecar += ".pub";
  public_key = ReadPublicKey(sidecar);
  if (!public_key.empty()) {
    return public_key;
  }

  const auto& pem_public_key = PemPublicKey();
  public_key = pem_public_key.empty() ? Run({"-y", "-f", key_}, "") : pem_public_key;
  return public_key.substr(0, public_key.find_first_of("\r\n"));
}

std::string SshKeygen::Fingerprint() {
  const auto& public_key = PemPublicKey();
  // For example "256 SHA256:... comment (ED25519)".
  std::istringstream line(
      public_key.empty() ? Run({"-l", "-f", key_}, "")
                         : Run({"-l", "-f", "-"}, public_key));
  std::string size;
  std::string fingerprint;
  line >> size >> fingerprint;
  return fingerprint;
}

std::string SshKeygen::Sign(const std::string& message, const std::string& signature_namespace) {
  const auto sign = [&](const std::filesystem::path& key) {
    return Run({"-q", "-Y", "sign", "-f", key, "-n", signature_namespace}, message);
  };
  const auto& public_key = PemPublicKey();
  if (public_key.empty()) {
    return sign(key_);
  }

  // OpenSSH needs a public sidecar to sign with a PEM file. Leave the input alone.
  const PrivateDirectory directory(std::filesystem::temp_directory_path());
  const auto key = directory.Path() / "key";
  std::error_code error;
  const auto source = std::filesystem::absolute(key_, error);
  if (error) {
    throw ClientRequestError("Cannot resolve the SSH key path.");
  }
#ifdef _WIN32
  // Windows can require additional privileges to make a symbolic link.
  PrivateFile::Check(source);
  std::ifstream original(source, std::ios::binary);
  if (!original) {
    throw ClientRequestError("Cannot open the SSH key.");
  }
  PrivateFile::Create(key, {std::istreambuf_iterator<char>(original), {}});
#else
  std::filesystem::create_symlink(source, key, error);
  if (error) {
    throw ClientRequestError("Cannot link the SSH key in the temporary directory.");
  }
#endif
  auto public_path = key;
  public_path += ".pub";
  std::ofstream sidecar(public_path);
  sidecar << public_key;
  sidecar.close();
  if (!sidecar) {
    throw ClientRequestError("Cannot write the temporary public SSH key.");
  }
  return sign(key);
}

std::string SshKeygen::Run(std::vector<std::filesystem::path> arguments, const std::string& input) {
  using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;
  // Files, because a pipe can block the two programs.
#ifdef _WIN32
  const PrivateDirectory directory(std::filesystem::temp_directory_path());
  std::FILE* in_file = nullptr;
  std::FILE* out_file = nullptr;
  _wfopen_s(&in_file, (directory.Path() / "in").c_str(), L"w+b");
  _wfopen_s(&out_file, (directory.Path() / "out").c_str(), L"w+b");
  const File in(in_file, &std::fclose);
  const File out(out_file, &std::fclose);
#else
  const File in(std::tmpfile(), &std::fclose);
  const File out(std::tmpfile(), &std::fclose);
#endif
  if (!in || !out || std::fwrite(input.data(), 1, input.size(), in.get()) != input.size() ||
      std::fflush(in.get()) != 0) {
    throw ClientRequestError("Cannot write a temporary file.");
  }
  std::rewind(in.get());
  arguments.insert(arguments.begin(), "ssh-keygen");
  if (ChildProcess::RunNative(arguments, in.get(), out.get()) != 0) {
    // ssh-keygen wrote the cause to the standard error.
    throw ClientRequestError("ssh-keygen cannot use the SSH key.");
  }
  std::string text;
  std::array<char, 4096> part{};
  std::rewind(out.get());
  while (const auto size = std::fread(part.data(), 1, part.size(), out.get())) {
    text.append(part.data(), size);
  }
  return text;
}

}  // namespace naim::cli
