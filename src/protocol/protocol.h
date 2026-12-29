#pragma once

#include <cstddef>
#include <cstdint>

namespace mk {

// The numbers of DESIGN.md section 10.
enum class RequestType : std::uint8_t {
  kProduce = 1,
  kFetch = 2,
  kCommit = 3,     // phase 8
  kGetOffset = 4,  // phase 8
};

enum class Status : std::uint8_t {
  kOk = 0,
  kBadRequest = 1,
  kUnknownType = 2,
  kUnknownTopicOrPartition = 3,
  kOffsetOutOfRange = 4,
  kTooLarge = 5,
  kInternalError = 6,
};

inline constexpr std::uint32_t kMaxFetchMessages = 1000;
// Keys plus values in one fetch response, unless one message is all there is.
inline constexpr std::size_t kMaxFetchBytes = 1 << 20;

}  // namespace mk
