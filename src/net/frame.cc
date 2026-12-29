#include "net/frame.h"

#include <sys/socket.h>

#include <cerrno>
#include <cstdint>
#include <span>
#include <system_error>

#include "common/bytes.h"

namespace mk {

namespace {

void checkLength(std::size_t length) {
  if (length == 0 || length > kMaxFrameSize) {
    throw BadFrameLength("bad frame length " + std::to_string(length), length);
  }
}

// Calls recv until out is full or the connection closes. Returns the number
// of bytes received.
std::size_t receive(int fd, std::span<char> out) {
  std::size_t done = 0;
  while (done < out.size()) {
    const ssize_t n = ::recv(fd, out.data() + done, out.size() - done, 0);
    if (n == 0) break;  // closed
    if (n < 0) {
      if (errno == EINTR) continue;
      throw std::system_error(errno, std::generic_category(), "recv");
    }
    done += static_cast<std::size_t>(n);
  }
  return done;
}

}  // namespace

std::optional<std::string> readFrame(int fd) {
  std::string header(4, '\0');
  const std::size_t got = receive(fd, header);
  if (got == 0) return std::nullopt;
  if (got < header.size()) throw TruncatedFrame("closed inside a frame length");

  const std::uint32_t length = ByteReader{header}.getU32();
  checkLength(length);  // before allocating

  std::string body(length, '\0');
  if (receive(fd, body) < body.size()) {
    throw TruncatedFrame("closed inside a frame");
  }
  return body;
}

void writeFrame(int fd, std::string_view body) {
  checkLength(body.size());

  // One buffer, so that the length and body are sent together.
  ByteWriter frame;
  frame.putBytes(body);  // u32 length, then the body

  std::string_view rest = frame.data();
  while (!rest.empty()) {
    const ssize_t n = ::send(fd, rest.data(), rest.size(), 0);
    if (n < 0) {
      if (errno == EINTR) continue;
      throw std::system_error(errno, std::generic_category(), "send");
    }
    rest.remove_prefix(static_cast<std::size_t>(n));
  }
}

}  // namespace mk
