#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace mk {

// Thrown when bytes can't be decoded: too short, bad checksum, bad length.
class DecodeError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Appends values to a buffer that it owns. Integers are big-endian.
class ByteWriter {
 public:
  void putU8(std::uint8_t v);
  void putU16(std::uint16_t v);
  void putU32(std::uint32_t v);
  void putU64(std::uint64_t v);
  void putString(std::string_view s);  // u16 length, then the bytes
  void putBytes(std::string_view s);   // u32 length, then the bytes
  void putRaw(std::string_view s);     // the bytes only

  const std::string& data() const { return buffer_; }

 private:
  std::string buffer_;
};

// Reads values from a buffer that someone else owns, so that buffer must
// outlive the reader. Every get throws DecodeError if too few bytes remain.
class ByteReader {
 public:
  explicit ByteReader(std::string_view data) : data_{data} {}

  std::uint8_t getU8();
  std::uint16_t getU16();
  std::uint32_t getU32();
  std::uint64_t getU64();
  std::string_view getString();
  std::string_view getBytes();
  std::string_view getRaw(std::size_t n);

  std::size_t remaining() const { return data_.size() - pos_; }

 private:
  std::string_view data_;
  std::size_t pos_ = 0;
};

}  // namespace mk
