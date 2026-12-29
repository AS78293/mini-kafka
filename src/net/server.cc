#include "net/server.h"

#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <chrono>
#include <exception>
#include <string>
#include <thread>

#include "net/frame.h"
#include "protocol/request_handler.h"

namespace mk {

namespace {

// Closing a socket that still has unread data resets the connection, which can
// destroy a reply the client hasn't read yet. So finish sending, then throw
// away what the client sent, for a short while at most.
void drainBeforeClose(int fd) {
  ::shutdown(fd, SHUT_WR);
  const timeval wait{0, 100'000};  // 100 ms
  ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
  char ignored[4096];
  while (std::chrono::steady_clock::now() < deadline &&
         ::recv(fd, ignored, sizeof ignored, 0) > 0) {
  }
}

}  // namespace

Server::Server(TopicManager& topics, OffsetStore& offsets, std::uint16_t port)
    : topics_{topics}, offsets_{offsets}, listener_{listenOnLoopback(port)} {
  ignoreSigpipe();
  acceptThread_ = std::thread{[this] { acceptLoop(); }};
}

void Server::stop() {
  stopping_ = true;
  if (acceptThread_.joinable()) acceptThread_.join();
  listener_.socket = {};  // refuse new connections
  topics_.stopWaiting();

  // Closing a socket doesn't reliably wake a thread blocked on it; shutting
  // it down does.
  for (auto& connection : connections_) {
    ::shutdown(connection.socket.get(), SHUT_RDWR);
  }
  for (auto& connection : connections_) connection.thread.join();
  connections_.clear();
  connectionCount_ = 0;
}

void Server::acceptLoop() {
  while (!stopping_) {
    // Wake every 200 ms to check the flag and tidy up.
    pollfd entry{listener_.socket.get(), POLLIN, 0};
    const int ready = ::poll(&entry, 1, 200);
    joinFinished();
    if (ready <= 0) continue;
    try {
      addConnection();
    } catch (const std::exception&) {
      // Out of descriptors or threads. Don't spin.
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
}

void Server::addConnection() {
  FileDescriptor client = acceptClient(listener_.socket.get());
  Connection& connection = connections_.emplace_back();
  connection.socket = std::move(client);
  try {
    connection.thread = std::thread{[this, &connection] {
      serve(connection.socket.get());
      // Tell the client now; the descriptor is closed after the join.
      ::shutdown(connection.socket.get(), SHUT_RDWR);
      connection.done = true;
    }};
  } catch (...) {
    connections_.pop_back();
    throw;
  }
  connectionCount_ = connections_.size();
}

void Server::joinFinished() {
  connections_.remove_if([](Connection& connection) {
    if (!connection.done) return false;
    connection.thread.join();
    return true;
  });
  connectionCount_ = connections_.size();
}

void Server::serve(int client) {
  try {
    while (const auto request = readFrame(client)) {
      writeFrame(client, handleRequest(*request, topics_, offsets_));
    }
  } catch (const BadFrameLength& e) {
    // The next frame can't be found, so reply and close.
    try {
      const Status status =
          e.length() == 0 ? Status::kBadRequest : Status::kTooLarge;
      writeFrame(client, errorResponse(status, e.what()));
      drainBeforeClose(client);
    } catch (const std::exception&) {
    }
  } catch (const std::exception&) {
    // The client disconnected mid-frame or the socket failed: close quietly.
  }
}

}  // namespace mk
