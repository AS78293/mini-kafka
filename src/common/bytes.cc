#include "common/bytes.h"

#include <limits>

namespace mk {

namespace {

// Appends the low `width` bytes of v, most significant first.
void putBigEndian(std::string& out, std::uint64_t v, int width) {
  for (int shift = 8 * (width - 1); shift >= 0; shift -= 8) {
    out.push_back(static_cast<char>((v >> shift) & 0xFF));
  }
}

std::uint64_t fromBigEndian(std::string_view bytes) {
  std::uint64_t result = 0;
  for (char c : bytes) {
    // char may be signed, so go through unsigned char to avoid sign extension.
    result = (result << 8) | static_cast<unsigned char>(c);
  }
  return result;
}

}  // namespace

void ByteWriter::putU8(std::uint8_t v) { putBigEndian(buffer_, v, 1); }
void ByteWriter::putU16(std::uint16_t v) { putBigEndian(buffer_, v, 2); }
void ByteWriter::putU32(std::uint32_t v) { putBigEndian(buffer_, v, 4); }
void ByteWriter::putU64(std::uint64_t v) { putBigEndian(buffer_, v, 8); }

void ByteWriter::putString(std::string_view s) {
  if (s.size() > std::numeric_limits<std::uint16_t>::max()) {
    throw std::length_error("string too long for a u16 length");
  }
  putU16(static_cast<std::uint16_t>(s.size()));
  putRaw(s);
}

void ByteWriter::putBytes(std::string_view s) {
  if (s.size() > std::numeric_limits<std::uint32_t>::max()) {
    throw std::length_error("bytes too long for a u32 length");
  }
  putU32(static_cast<std::uint32_t>(s.size()));
  putRaw(s);
}

void ByteWriter::putRaw(std::string_view s) { buffer_.append(s); }

std::uint8_t ByteReader::getU8() {
  return static_cast<std::uint8_t>(fromBigEndian(getRaw(1)));
}

std::uint16_t ByteReader::getU16() {
  return static_cast<std::uint16_t>(fromBigEndian(getRaw(2)));
}

std::uint32_t ByteReader::getU32() {
  return static_cast<std::uint32_t>(fromBigEndian(getRaw(4)));
}

std::uint64_t ByteReader::getU64() { return fromBigEndian(getRaw(8)); }

std::string_view ByteReader::getString() { return getRaw(getU16()); }

std::string_view ByteReader::getBytes() { return getRaw(getU32()); }

std::string_view ByteReader::getRaw(std::size_t n) {
  // Compare with what is left. `pos_ + n > size` could overflow for a huge n.
  if (n > remaining()) {
    throw DecodeError("not enough bytes left to read");
  }
  const std::string_view result = data_.substr(pos_, n);
  pos_ += n;
  return result;
}

}  // namespace mk
