#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <tuple>

#include "storage/log.h"

namespace mk {

// Saves how far each group has read, in __offsets.log. Thread-safe.
class OffsetStore {
 public:
  // Replays the log in dataDir. The last commit for each key wins.
  explicit OffsetStore(const std::filesystem::path& dataDir);

  void commit(std::string_view group, std::string_view topic,
              std::uint32_t partition, std::uint64_t nextOffset);

  // 0 if never committed.
  std::uint64_t committed(std::string_view group, std::string_view topic,
                          std::uint32_t partition) const;

 private:
  using Key = std::tuple<std::string, std::string, std::uint32_t>;

  mutable std::mutex mutex_;  // guards both of the members below
  Log log_;
  std::map<Key, std::uint64_t> offsets_;
};

}  // namespace mk
