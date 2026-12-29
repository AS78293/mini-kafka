#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace mk {

inline constexpr std::size_t kMaxKeyValueSize = 1 << 20;  // 1 MiB

struct Message {
  std::string key;  // empty means no key
  std::string value;
};

// Returns one message in the on-disk format of DESIGN.md section 6.
std::string encodeMessage(std::string_view key, std::string_view value);

// data must be exactly one encoded message. Throws DecodeError otherwise.
Message decodeMessage(std::string_view data);

}  // namespace mk
