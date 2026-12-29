#pragma once

#include <cstdint>
#include <string_view>

namespace mk {

// Reflected CRC-32: polynomial 0xEDB88320, start and final XOR 0xFFFFFFFF.
std::uint32_t crc32(std::string_view data);

}  // namespace mk
