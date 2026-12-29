#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

#include "common/file_descriptor.h"
#include "storage/message.h"

namespace mk {

// The append-only file behind one partition. Not thread-safe.
class Log {
 public:
  // Opens or creates the file. Until recovery is written (phase 3), a file
  // that already holds data is refused.
  explicit Log(const std::filesystem::path& path);

  // Returns the new message's offset. If it throws, the log is unchanged.
  std::uint64_t append(std::string_view key, std::string_view value);

  // Throws std::out_of_range if offset >= endOffset().
  Message read(std::uint64_t offset) const;

  std::uint64_t endOffset() const { return index_.size(); }

 private:
  FileDescriptor file_;
  std::vector<std::uint64_t> index_;  // byte position of each message
  std::uint64_t size_ = 0;            // bytes of complete messages
  bool broken_ = false;  // a failed write could not be cut off
};

}  // namespace mk
