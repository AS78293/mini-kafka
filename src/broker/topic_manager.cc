#include "broker/topic_manager.h"

#include <algorithm>
#include <stdexcept>
#include <system_error>

namespace mk {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kTempPrefix = ".tmp-";

fs::path partitionFile(const fs::path& folder, std::uint32_t index) {
  return folder / (std::to_string(index) + ".log");
}

// The files must be exactly 0.log to (n-1).log for some n of at least 1.
std::uint32_t countPartitions(const fs::path& folder) {
  std::uint32_t count = 0;
  for (const auto& entry : fs::directory_iterator{folder}) {
    if (entry.path().extension() == ".log") ++count;
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!fs::exists(partitionFile(folder, i))) count = 0;
  }
  if (count == 0) {
    throw std::runtime_error("missing partition files in " + folder.string());
  }
  return count;
}

}  // namespace

bool validTopicName(std::string_view name) {
  const auto letterOrDigit = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
  };
  if (name.empty() || name.size() > 100 || !letterOrDigit(name.front())) {
    return false;
  }
  return std::all_of(name.begin(), name.end(), [&](char c) {
    return letterOrDigit(c) || c == '.' || c == '_' || c == '-';
  });
}

std::uint64_t fnv1a(std::string_view data) {
  std::uint64_t hash = 14695981039346656037ull;
  for (char c : data) {
    hash ^= static_cast<unsigned char>(c);
    hash *= 1099511628211ull;
  }
  return hash;
}

Topic::Topic(const fs::path& folder, std::uint32_t count, bool stopping) {
  partitions_.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    partitions_.push_back(
        std::make_unique<Partition>(partitionFile(folder, i), stopping));
  }
}

std::uint32_t Topic::choosePartition(std::string_view key) {
  if (key.empty()) return next_++ % partitionCount();
  return static_cast<std::uint32_t>(fnv1a(key) % partitionCount());
}

TopicManager::TopicManager(fs::path dataDir, std::uint32_t partitionCount)
    : dataDir_{std::move(dataDir)}, partitionCount_{partitionCount} {
  if (partitionCount_ == 0) {
    throw std::invalid_argument("a topic needs at least one partition");
  }
  fs::create_directories(dataDir_);

  // Collect first: the folder shouldn't change while it is being listed.
  std::vector<fs::path> folders;
  for (const auto& entry : fs::directory_iterator{dataDir_}) {
    if (entry.is_directory()) folders.push_back(entry.path());
  }
  for (const auto& folder : folders) {
    const std::string name = folder.filename().string();
    if (name.starts_with(kTempPrefix)) {
      fs::remove_all(folder);  // a topic that was never finished
    } else if (validTopicName(name)) {
      load(name);
    }
  }
}

Topic* TopicManager::find(std::string_view name) {
  const std::lock_guard lock{mutex_};
  return findLocked(name);
}

Topic* TopicManager::findLocked(std::string_view name) {
  const auto it = topics_.find(name);
  return it == topics_.end() ? nullptr : &it->second;
}

Topic& TopicManager::findOrCreate(const std::string& name) {
  // Held from the check to the insert, so only one thread creates a topic.
  const std::lock_guard lock{mutex_};
  if (Topic* topic = findLocked(name)) return *topic;
  if (!validTopicName(name)) throw std::invalid_argument("bad topic name");

  // The folder can already exist if opening it failed last time.
  const fs::path folder = dataDir_ / name;
  if (!fs::exists(folder)) {
    // Build it under a temporary name and rename, so that a crash can't
    // leave a topic with missing partitions.
    const fs::path temp = dataDir_ / (std::string{kTempPrefix} + name);
    fs::remove_all(temp);
    fs::create_directory(temp);
    for (std::uint32_t i = 0; i < partitionCount_; ++i) {
      Log{partitionFile(temp, i)};  // creates the empty file
    }
    fs::rename(temp, folder);
  }
  return load(name);
}

void TopicManager::stopWaiting() {
  // Collect first and release mutex_: never hold two locks at once.
  std::vector<Partition*> partitions;
  {
    const std::lock_guard lock{mutex_};
    stopping_ = true;  // for topics created from now on
    for (auto& [name, topic] : topics_) {
      for (std::uint32_t i = 0; i < topic.partitionCount(); ++i) {
        partitions.push_back(&topic.partition(i));
      }
    }
  }
  for (Partition* partition : partitions) partition->stopWaiting();
}

Topic& TopicManager::load(const std::string& name) {
  const fs::path folder = dataDir_ / name;
  // try_emplace builds the Topic in place, and only adds it if that worked.
  return topics_
      .try_emplace(name, folder, countPartitions(folder), stopping_)
      .first->second;
}

}  // namespace mk
