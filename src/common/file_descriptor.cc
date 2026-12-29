#include "common/file_descriptor.h"

#include <unistd.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace mk {

FileDescriptor::FileDescriptor(FileDescriptor&& other) noexcept
    : fd_{std::exchange(other.fd_, -1)} {}

FileDescriptor& FileDescriptor::operator=(FileDescriptor&& other) noexcept {
  if (this != &other) {
    reset();
    fd_ = std::exchange(other.fd_, -1);
  }
  return *this;
}

void FileDescriptor::reset() noexcept {
  // Errors are ignored: destructors must not throw. close is not retried,
  // because the descriptor may already be free and reused.
  if (valid()) ::close(fd_);
  fd_ = -1;
}

void writeAllAt(int fd, std::string_view data, std::uint64_t position) {
  while (!data.empty()) {
    const ssize_t n = ::pwrite(fd, data.data(), data.size(),
                               static_cast<off_t>(position));
    if (n < 0) {
      if (errno == EINTR) continue;  // interrupted by a signal: try again
      throw std::system_error(errno, std::generic_category(), "pwrite");
    }
    if (n == 0) throw std::runtime_error("pwrite wrote nothing");
    data.remove_prefix(static_cast<std::size_t>(n));
    position += static_cast<std::uint64_t>(n);
  }
}

void readAllAt(int fd, std::span<char> out, std::uint64_t position) {
  while (!out.empty()) {
    const ssize_t n =
        ::pread(fd, out.data(), out.size(), static_cast<off_t>(position));
    if (n < 0) {
      if (errno == EINTR) continue;
      throw std::system_error(errno, std::generic_category(), "pread");
    }
    if (n == 0) throw std::runtime_error("file ended during a read");
    out = out.subspan(static_cast<std::size_t>(n));
    position += static_cast<std::uint64_t>(n);
  }
}

}  // namespace mk
