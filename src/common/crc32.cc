#include "common/crc32.h"

namespace mk {

std::uint32_t crc32(std::string_view data) {
  constexpr std::uint32_t kPolynomial = 0xEDB88320;

  std::uint32_t crc = 0xFFFFFFFF;
  for (char c : data) {
    crc ^= static_cast<unsigned char>(c);
    for (int bit = 0; bit < 8; ++bit) {
      const bool lowBitSet = (crc & 1) != 0;
      crc >>= 1;
      if (lowBitSet) crc ^= kPolynomial;
    }
  }
  return crc ^ 0xFFFFFFFF;
}

}  // namespace mk
