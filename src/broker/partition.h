#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>

#include "storage/log.h"

namespace mk {

// One partition of a topic. A thin wrapper around Log for now: it gets a lock
// in phase 6 and waiting readers in phase 7, so it is NOT thread-safe yet.
class Partition {
 public:
  explicit Partition(const std::filesystem::path& path) : log_{path} {}

  std::uint64_t append(std::string_view key, std::string_view value) {
    return log_.append(key, value);
  }
  Message read(std::uint64_t offset) const { return log_.read(offset); }
  std::uint64_t endOffset() const { return log_.endOffset(); }

 private:
  Log log_;
};

}  // namespace mk
