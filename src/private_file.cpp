#include "naim/cli/private_file.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <objbase.h>
#include <sddl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <vector>

#include "naim/core/windows_private_directory.h"
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdlib>
#endif

#include <cerrno>
#include <stdexcept>
#include <system_error>

#include "naim/client/client_request_error.h"

namespace naim::cli {

#ifdef _WIN32
namespace {

struct LocalMemory {
  void operator()(void* value) const { LocalFree(value); }
};

using LocalBuffer = std::unique_ptr<void, LocalMemory>;

std::vector<std::byte> User() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    throw std::runtime_error("Cannot open the current Windows user token.");
  }
  DWORD bytes = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
  std::vector<std::byte> information(bytes);
  const bool read = GetTokenInformation(token, TokenUser, information.data(), bytes, &bytes);
  CloseHandle(token);
  if (!read) {
    throw std::runtime_error("Cannot read the current Windows user token.");
  }
  return information;
}

class Access final {
 public:
  Access() {
    const auto user = User();
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid,
                               &sid)) {
      throw std::runtime_error("Cannot read the Windows user SID.");
    }
    const LocalBuffer string(sid);
    const std::wstring rule = L"O:" + std::wstring(sid) + L"D:P(A;;FA;;;" + sid + L")";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(rule.c_str(), SDDL_REVISION_1,
                                                              &descriptor, nullptr)) {
      throw std::runtime_error("Cannot make a private Windows access list.");
    }
    descriptor_.reset(descriptor);
    value_.lpSecurityDescriptor = descriptor;
  }

  SECURITY_ATTRIBUTES* Get() { return &value_; }

 private:
  LocalBuffer descriptor_;
  SECURITY_ATTRIBUTES value_{sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE};
};

bool Trusted(PSID sid, PSID user) {
  return EqualSid(sid, user) || IsWellKnownSid(sid, WinLocalSystemSid) ||
         IsWellKnownSid(sid, WinBuiltinAdministratorsSid);
}

bool PrivateAcl(PACL acl, PSID user) {
  if (acl == nullptr) {
    return false;
  }
  for (DWORD index = 0; index < acl->AceCount; ++index) {
    void* raw = nullptr;
    if (!GetAce(acl, index, &raw)) {
      return false;
    }
    const auto* header = static_cast<const ACE_HEADER*>(raw);
    if ((header->AceFlags & INHERIT_ONLY_ACE) != 0 || header->AceType == ACCESS_DENIED_ACE_TYPE) {
      continue;
    }
    if (header->AceType != ACCESS_ALLOWED_ACE_TYPE ||
        !Trusted(&static_cast<ACCESS_ALLOWED_ACE*>(raw)->SidStart, user)) {
      return false;
    }
  }
  return true;
}

}  // namespace

void PrivateFile::Check(const std::filesystem::path& path) {
  PSID owner = nullptr;
  PACL acl = nullptr;
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  const auto status = GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT,
                                            OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                            &owner, nullptr, &acl, nullptr, &descriptor);
  const LocalBuffer security(descriptor);
  if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND) {
    return;
  }
  const auto user = User();
  const auto sid = reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid;
  if (status != ERROR_SUCCESS || owner == nullptr || !Trusted(owner, sid) ||
      !PrivateAcl(acl, sid)) {
    throw client::ClientRequestError("Cannot use " + path.string() +
                                     " with your credential. Restrict its Windows file permissions "
                                     "to your user account.");
  }
}

void PrivateFile::Create(const std::filesystem::path& path, const std::string& text) {
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path());
  }
  Access access;
  const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, access.Get(), CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    if (GetLastError() == ERROR_FILE_EXISTS) {
      throw client::ClientRequestError("The file " + path.string() + " exists already.");
    }
    throw std::runtime_error("Cannot make the file " + path.string() + ".");
  }
  bool complete = true;
  std::size_t offset = 0;
  while (offset < text.size()) {
    const auto size = static_cast<DWORD>(std::min(text.size() - offset, std::size_t{1} << 20));
    DWORD written = 0;
    if (!WriteFile(file, text.data() + offset, size, &written, nullptr) || written == 0) {
      complete = false;
      break;
    }
    offset += written;
  }
  if (!CloseHandle(file) || !complete) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    throw std::runtime_error("Cannot write the file " + path.string() + ".");
  }
}

PrivateDirectory::PrivateDirectory(const std::filesystem::path& parent) {
  GUID guid{};
  std::array<wchar_t, 39> name{};
  if (FAILED(CoCreateGuid(&guid)) ||
      StringFromGUID2(guid, name.data(), static_cast<int>(name.size())) == 0) {
    throw std::runtime_error("Cannot select a temporary directory name.");
  }
  path_ = parent / (std::wstring(L"naim-") + name.data());
  naim::CreateWindowsPrivateDirectory(path_);
}
#else

void PrivateFile::Check(const std::filesystem::path& path) {
  struct stat file {};
  // The reader of the file reports a file that is missing.
  if (stat(path.c_str(), &file) != 0 || !S_ISREG(file.st_mode) || file.st_uid != getuid()) {
    return;
  }
  if ((file.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
    throw client::ClientRequestError("Other users of this computer can use the file " +
                                     path.string() + " with your credential. Run: chmod 600 " +
                                     path.string());
  }
}

void PrivateFile::Create(const std::filesystem::path& path, const std::string& text) {
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path());
  }
  const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
  if (file < 0 && errno == EEXIST) {
    throw client::ClientRequestError("The file " + path.string() + " exists already.");
  }
  if (file < 0) {
    throw std::runtime_error("Cannot make the file " + path.string() + ".");
  }
  const bool written = write(file, text.data(), text.size()) == static_cast<ssize_t>(text.size());
  const bool closed = close(file) == 0;
  if (!written || !closed) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    throw std::runtime_error("Cannot write the file " + path.string() + ".");
  }
}

PrivateDirectory::PrivateDirectory(const std::filesystem::path& parent) {
  auto pattern = (parent / "naim-XXXXXX").string();
  if (mkdtemp(pattern.data()) == nullptr) {
    throw client::ClientRequestError("Cannot make a private temporary directory.");
  }
  path_ = pattern;
}
#endif

PrivateDirectory::~PrivateDirectory() {
  std::error_code ignored;
  if (!path_.empty()) {
    std::filesystem::remove_all(path_, ignored);
  }
}

}  // namespace naim::cli
