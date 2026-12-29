#pragma once

#include <atomic>
#include <cstdint>

#include "broker/topic_manager.h"
#include "net/socket.h"

namespace mk {

// Serves one client at a time (threads come in phase 6).
class Server {
 public:
  // Starts listening. Port 0 asks the system for a free one.
  Server(TopicManager& topics, std::uint16_t port);

  std::uint16_t port() const { return listener_.port; }

  // Serves clients until stop() is called.
  void run();

  // Safe to call from another thread. For now, run() only notices once the
  // current client has disconnected.
  void stop() { stopping_ = true; }

 private:
  void serve(int client);

  TopicManager& topics_;
  Listener listener_;
  std::atomic<bool> stopping_{false};
};

}  // namespace mk
