#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "common/file_descriptor.h"
#include "storage/message.h"

namespace mk {

// Thrown when a log is damaged in a way that a crash can't explain.
class CorruptLogError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The append-only file behind one partition. Not thread-safe.
class Log {
 public:
  // Opens or creates the file and recovers it: an unfinished last message is
  // cut off. Throws CorruptLogError, leaving the file untouched, if the damage
  // is anywhere else.
  explicit Log(const std::filesystem::path& path);

  // Returns the new message's offset. If it throws, the log is unchanged.
  std::uint64_t append(std::string_view key, std::string_view value);

  // Throws std::out_of_range if offset >= endOffset().
  Message read(std::uint64_t offset) const;

  std::uint64_t endOffset() const { return index_.size(); }

 private:
  void recover(const std::filesystem::path& path);

  FileDescriptor file_;
  std::vector<std::uint64_t> index_;  // byte position of each message
  std::uint64_t size_ = 0;            // bytes of complete messages
  bool broken_ = false;  // a failed write could not be cut off
};

}  // namespace mk
