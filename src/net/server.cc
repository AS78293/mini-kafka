#include "net/server.h"

#include <exception>

#include "common/file_descriptor.h"
#include "net/frame.h"
#include "net/socket.h"

namespace mk {

void echoOneClient(int listenFd) {
  const FileDescriptor client = acceptClient(listenFd);
  try {
    while (const auto frame = readFrame(client.get())) {
      writeFrame(client.get(), *frame);
    }
  } catch (const std::exception&) {
    // Nothing to report: closing the connection is the whole response.
  }
}

}  // namespace mk
