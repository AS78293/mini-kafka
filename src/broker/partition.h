#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string_view>

#include "storage/log.h"

namespace mk {

// One partition of a topic: a Log that threads can share. One mutex covers
// every Log call, including reads.
class Partition {
 public:
  // Pass stopping = true for a partition made after the broker began to stop.
  explicit Partition(const std::filesystem::path& path, bool stopping = false)
      : log_{path}, stopping_{stopping} {}

  std::uint64_t append(std::string_view key, std::string_view value) {
    std::uint64_t offset = 0;
    {
      const std::lock_guard lock{mutex_};
      offset = log_.append(key, value);
    }
    // Notify after unlocking, so woken readers can take the lock at once.
    changed_.notify_all();
    return offset;
  }

  // Waits until the message at offset exists, the timeout passes or the broker
  // stops.
  void waitFor(std::uint64_t offset, std::chrono::milliseconds timeout) const {
    std::unique_lock lock{mutex_};  // wait_for unlocks it while asleep
    // The condition is checked again after every wakeup, real or not.
    changed_.wait_for(lock, timeout, [&] {
      return log_.endOffset() > offset || stopping_;
    });
  }

  // Wakes every waiting reader, and stops later ones from waiting.
  void stopWaiting() {
    {
      const std::lock_guard lock{mutex_};
      stopping_ = true;
    }
    changed_.notify_all();
  }
  Message read(std::uint64_t offset) const {
    const std::lock_guard lock{mutex_};
    return log_.read(offset);
  }
  // Messages below this offset are never changed, so they stay readable after
  // the lock is released.
  std::uint64_t endOffset() const {
    const std::lock_guard lock{mutex_};
    return log_.endOffset();
  }

 private:
  mutable std::mutex mutex_;  // mutable: const readers must lock it too
  mutable std::condition_variable changed_;
  Log log_;
  bool stopping_;
};

}  // namespace mk
