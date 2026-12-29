#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <list>
#include <thread>

#include "broker/offset_store.h"
#include "broker/topic_manager.h"
#include "common/file_descriptor.h"
#include "net/socket.h"

namespace mk {

// Accepts connections on one thread and serves each on a thread of its own.
class Server {
 public:
  // Starts listening and serving. Port 0 asks the system for a free one.
  Server(TopicManager& topics, OffsetStore& offsets, std::uint16_t port);
  ~Server() { stop(); }

  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  std::uint16_t port() const { return listener_.port; }

  // Wakes waiting reads, disconnects every client and joins every thread. Safe
  // to call twice, but not from two threads at once.
  void stop();

  // Connections whose threads haven't been joined yet.
  std::size_t connectionCount() const { return connectionCount_; }

 private:
  struct Connection {
    FileDescriptor socket;  // closed only after the thread has been joined
    std::thread thread;
    std::atomic<bool> done{false};
  };

  void acceptLoop();
  void addConnection();
  void joinFinished();
  void serve(int client);

  TopicManager& topics_;
  OffsetStore& offsets_;
  Listener listener_;
  std::atomic<bool> stopping_{false};
  std::atomic<std::size_t> connectionCount_{0};
  // Used only by the accept thread, and by stop() once that thread has ended,
  // so it needs no lock. A list never moves its elements.
  std::list<Connection> connections_;
  std::thread acceptThread_;  // last: it uses everything above
};

}  // namespace mk
