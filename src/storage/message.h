#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace mk {

inline constexpr std::size_t kMaxKeyValueSize = 1 << 20;  // 1 MiB

// On disk a message is a header (u32 length, u32 checksum), then `length`
// bytes: a u32 key length, the key and the value.
inline constexpr std::size_t kMessageHeaderSize = 8;
inline constexpr std::size_t kMinMessageLength = 4;
inline constexpr std::size_t kMaxMessageLength =
    kMinMessageLength + kMaxKeyValueSize;

struct Message {
  std::string key;  // empty means no key
  std::string value;
};

// Returns one message in the on-disk format of DESIGN.md section 6.
std::string encodeMessage(std::string_view key, std::string_view value);

// True if the stored checksum is right. data must be one whole message, at
// least kMessageHeaderSize bytes long.
bool checksumMatches(std::string_view data);

// data must be exactly one encoded message. Throws DecodeError otherwise.
Message decodeMessage(std::string_view data);

}  // namespace mk
