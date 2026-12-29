#include "net/socket.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <cerrno>
#include <csignal>
#include <system_error>

namespace mk {

namespace {

[[noreturn]] void throwErrno(const char* what, int error = errno) {
  throw std::system_error(error, std::generic_category(), what);
}

FileDescriptor tcpSocket() {
  FileDescriptor fd{::socket(AF_INET, SOCK_STREAM, 0)};
  if (!fd.valid()) throwErrno("socket");
  return fd;
}

// Addresses and ports go on the wire big-endian; htons and htonl convert.
sockaddr_in loopback(std::uint16_t port) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return address;
}

// A connect interrupted by a signal carries on by itself. Wait for the result.
void finishConnect(int fd) {
  pollfd entry{fd, POLLOUT, 0};
  while (::poll(&entry, 1, -1) < 0) {
    if (errno != EINTR) throwErrno("poll");
  }
  int error = 0;
  socklen_t size = sizeof error;
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) != 0) {
    throwErrno("getsockopt");
  }
  if (error != 0) throwErrno("connect", error);
}

}  // namespace

void ignoreSigpipe() { std::signal(SIGPIPE, SIG_IGN); }

Listener listenOnLoopback(std::uint16_t port) {
  FileDescriptor fd = tcpSocket();

  // Lets a restarted broker reuse its port straight away.
  const int yes = 1;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) != 0) {
    throwErrno("setsockopt");
  }

  sockaddr_in address = loopback(port);
  auto* generic = reinterpret_cast<sockaddr*>(&address);
  if (::bind(fd.get(), generic, sizeof address) != 0) throwErrno("bind");
  if (::listen(fd.get(), SOMAXCONN) != 0) throwErrno("listen");

  socklen_t size = sizeof address;
  if (::getsockname(fd.get(), generic, &size) != 0) throwErrno("getsockname");
  return Listener{std::move(fd), ntohs(address.sin_port)};
}

FileDescriptor acceptClient(int listenFd) {
  while (true) {
    FileDescriptor client{::accept(listenFd, nullptr, nullptr)};
    if (client.valid()) return client;
    if (errno != EINTR) throwErrno("accept");
  }
}

FileDescriptor connectToLoopback(std::uint16_t port) {
  FileDescriptor fd = tcpSocket();
  const sockaddr_in address = loopback(port);
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&address),
                sizeof address) != 0) {
    if (errno != EINTR) throwErrno("connect");
    finishConnect(fd.get());
  }
  return fd;
}

}  // namespace mk
