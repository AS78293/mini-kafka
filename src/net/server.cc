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

Server::Server(TopicManager& topics, std::uint16_t port)
    : topics_{topics}, listener_{listenOnLoopback(port)} {
  ignoreSigpipe();
}

void Server::run() {
  while (!stopping_) {
    // Wake every 200 ms to check the flag.
    pollfd entry{listener_.socket.get(), POLLIN, 0};
    if (::poll(&entry, 1, 200) <= 0) continue;
    try {
      const FileDescriptor client = acceptClient(listener_.socket.get());
      serve(client.get());
    } catch (const std::exception&) {
      // Accepting failed, perhaps out of descriptors. Don't spin.
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
}

void Server::serve(int client) {
  try {
    while (const auto request = readFrame(client)) {
      writeFrame(client, handleRequest(*request, topics_));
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
