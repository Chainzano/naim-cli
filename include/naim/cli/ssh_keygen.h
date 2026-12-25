#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "naim/client/ssh_signer.h"

namespace naim::cli {

// Signs with the program ssh-keygen. It asks for a passphrase in the terminal
// or uses the key of the SSH agent.
class SshKeygen final : public client::SshSigner {
 public:
  // The file of the private key, or of the public key if the SSH agent has the
  // private one.
  explicit SshKeygen(std::filesystem::path key) : key_(std::move(key)) {}

  std::string PublicKey();
  std::string Fingerprint() override;
  std::string Sign(const std::string& message, const std::string& signature_namespace) override;

 private:
  const std::string& PemPublicKey();

  // The output of ssh-keygen. Throws ClientRequestError if it fails.
  static std::string Run(std::vector<std::filesystem::path> arguments, const std::string& input);

  std::filesystem::path key_;
  std::string pem_public_key_;
};

}  // namespace naim::cli
