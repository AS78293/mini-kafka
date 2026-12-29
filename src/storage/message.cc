#include "storage/message.h"

#include <cstdint>
#include <stdexcept>

#include "common/bytes.h"
#include "common/crc32.h"

namespace mk {

namespace {

// The checksum covers the length field and everything after the checksum.
// Those aren't next to each other in a message, so join them first.
std::uint32_t checksumOf(std::string_view length, std::string_view body) {
  std::string covered{length};
  covered += body;
  return crc32(covered);
}

}  // namespace

bool checksumMatches(std::string_view data) {
  ByteReader reader{data};
  const std::string_view lengthField = reader.getRaw(4);
  const std::uint32_t checksum = reader.getU32();
  return checksumOf(lengthField, reader.getRaw(reader.remaining())) == checksum;
}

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
  reader.getU32();  // the checksum, checked below
  const std::uint32_t length = ByteReader{lengthField}.getU32();

  if (length < kMinMessageLength || length > kMaxMessageLength) {
    throw DecodeError("impossible message length");
  }
  if (length != reader.remaining()) {
    throw DecodeError("message length doesn't match the data");
  }

  if (!checksumMatches(data)) throw DecodeError("bad checksum");

  ByteReader fields{reader.getRaw(length)};
  const std::string_view key = fields.getBytes();  // throws if it doesn't fit
  const std::string_view value = fields.getRaw(fields.remaining());
  return Message{std::string{key}, std::string{value}};
}

}  // namespace mk
