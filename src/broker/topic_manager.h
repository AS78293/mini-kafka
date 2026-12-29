#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "broker/partition.h"

namespace mk {

// 1 to 100 characters from a-z 0-9 . _ - starting with a letter or digit.
// Names become folder names, so this also keeps paths inside the data folder.
bool validTopicName(std::string_view name);

// 64-bit FNV-1a. Unlike std::hash, the result never changes between builds.
std::uint64_t fnv1a(std::string_view data);

class Topic {
 public:
  // Opens partitions 0 to count-1 in the folder.
  Topic(const std::filesystem::path& folder, std::uint32_t count,
        bool stopping);

  std::uint32_t partitionCount() const {
    return static_cast<std::uint32_t>(partitions_.size());
  }
  // index must be below partitionCount().
  Partition& partition(std::uint32_t index) { return *partitions_[index]; }

  // The same key always gets the same partition. An empty key takes turns.
  std::uint32_t choosePartition(std::string_view key);

 private:
  std::vector<std::unique_ptr<Partition>> partitions_;
  std::atomic<std::uint32_t> next_{0};
};

// Owns every topic. Topics are never removed, so references stay valid for as
// long as the manager does. Thread-safe.
class TopicManager {
 public:
  // Loads the topics already in dataDir. New topics get partitionCount
  // partitions; existing ones keep the number they have.
  TopicManager(std::filesystem::path dataDir, std::uint32_t partitionCount);

  // Returns nullptr if there is no such topic.
  Topic* find(std::string_view name);

  // name must satisfy validTopicName.
  Topic& findOrCreate(const std::string& name);

  // Wakes all waiting reads; none will wait again. Used when stopping.
  void stopWaiting();

 private:
  // These expect mutex_ to be held (or no other threads to exist yet).
  Topic* findLocked(std::string_view name);
  Topic& load(const std::string& name);

  std::filesystem::path dataDir_;
  std::uint32_t partitionCount_;
  std::mutex mutex_;  // guards topics_ and the creation of topic folders
  std::map<std::string, Topic, std::less<>> topics_;
  bool stopping_ = false;
};

}  // namespace mk
