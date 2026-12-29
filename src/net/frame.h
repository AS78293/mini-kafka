#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace mk {

// A frame is a u32 length, then that many bytes.
inline constexpr std::size_t kMaxFrameSize = 2 << 20;  // 2 MiB

// The length is 0 or over the limit. The next frame can't be found after
// this, so the connection has to be closed.
class BadFrameLength : public std::runtime_error {
 public:
  BadFrameLength(const std::string& message, std::size_t length)
      : std::runtime_error{message}, length_{length} {}
  std::size_t length() const { return length_; }

 private:
  std::size_t length_;
};

// The other side closed the connection part way through a frame.
class TruncatedFrame : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Waits for a whole frame and returns its contents. Returns nullopt if the
// other side closed the connection between frames. Socket errors throw
// std::system_error.
std::optional<std::string> readFrame(int fd);

// Sends one whole frame.
void writeFrame(int fd, std::string_view body);

}  // namespace mk
