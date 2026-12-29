#include "storage/message.h"

#include <cstdint>
#include <stdexcept>

#include "common/bytes.h"
#include "common/crc32.h"

namespace mk {

namespace {

// `length` counts the u32 key_length field, the key and the value.
constexpr std::size_t kKeyLengthSize = 4;

// The checksum covers the length field and everything after the checksum.
// Those aren't next to each other in a message, so join them first.
std::uint32_t checksumOf(std::string_view length, std::string_view body) {
  std::string covered{length};
  covered += body;
  return crc32(covered);
}

}  // namespace

std::string encodeMessage(std::string_view key, std::string_view value) {
  // Checked one at a time so that adding the two sizes can't overflow.
  if (key.size() > kMaxKeyValueSize ||
      value.size() > kMaxKeyValueSize - key.size()) {
    throw std::length_error("key plus value is over 1 MiB");
  }

  ByteWriter body;
  body.putBytes(key);  // key_length, then the key
  body.putRaw(value);  // no prefix: its size follows from `length`

  ByteWriter length;
  length.putU32(static_cast<std::uint32_t>(body.data().size()));

  ByteWriter message;
  message.putRaw(length.data());
  message.putU32(checksumOf(length.data(), body.data()));
  message.putRaw(body.data());
  return message.data();
}

Message decodeMessage(std::string_view data) {
  ByteReader reader{data};
  const std::string_view lengthField = reader.getRaw(4);
  const std::uint32_t checksum = reader.getU32();
  const std::uint32_t length = ByteReader{lengthField}.getU32();

  if (length < kKeyLengthSize || length > kKeyLengthSize + kMaxKeyValueSize) {
    throw DecodeError("impossible message length");
  }
  if (length != reader.remaining()) {
    throw DecodeError("message length doesn't match the data");
  }

  const std::string_view body = reader.getRaw(length);
  if (checksumOf(lengthField, body) != checksum) {
    throw DecodeError("bad checksum");
  }

  ByteReader fields{body};
  const std::string_view key = fields.getBytes();  // throws if it doesn't fit
  const std::string_view value = fields.getRaw(fields.remaining());
  return Message{std::string{key}, std::string{value}};
}

}  // namespace mk
