#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace mk {

// Owns a file descriptor (a file or a socket) and closes it exactly once.
// Move-only: two owners of one descriptor would close it twice.
class FileDescriptor {
 public:
  FileDescriptor() = default;  // empty
  explicit FileDescriptor(int fd) : fd_{fd} {}
  ~FileDescriptor() { reset(); }

  FileDescriptor(const FileDescriptor&) = delete;
  FileDescriptor& operator=(const FileDescriptor&) = delete;
  FileDescriptor(FileDescriptor&& other) noexcept;
  FileDescriptor& operator=(FileDescriptor&& other) noexcept;

  int get() const { return fd_; }
  bool valid() const { return fd_ >= 0; }

 private:
  void reset() noexcept;

  int fd_ = -1;
};

// Writes all of data at the given file position. Throws std::system_error.
void writeAllAt(int fd, std::string_view data, std::uint64_t position);

// Fills all of out from the given file position. Throws std::system_error on
// a read error and std::runtime_error if the file ends first.
void readAllAt(int fd, std::span<char> out, std::uint64_t position);

}  // namespace mk
