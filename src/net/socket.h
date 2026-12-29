#pragma once

#include <cstdint>

#include "common/file_descriptor.h"

namespace mk {

struct Listener {
  FileDescriptor socket;
  std::uint16_t port;  // the port actually in use
};

// Makes writing to a disconnected socket return an error instead of killing
// the process. Call once at startup.
void ignoreSigpipe();

// Listens on 127.0.0.1 only. Port 0 asks the system for a free port.
Listener listenOnLoopback(std::uint16_t port);

// Waits for one client.
FileDescriptor acceptClient(int listenFd);

FileDescriptor connectToLoopback(std::uint16_t port);

// All of these but ignoreSigpipe throw std::system_error on failure.

}  // namespace mk
