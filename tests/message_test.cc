#include "storage/message.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "common/bytes.h"
#include "common/crc32.h"

namespace {

using namespace std::string_literals;

// The example in DESIGN.md section 6: key "k1", value "hello".
const std::string kExample =
    "\x00\x00\x00\x0b"
    "\x52\xc1\x3d\x18"
    "\x00\x00\x00\x02"
    "k1"
    "hello"s;

TEST(Crc32, CheckValue) { EXPECT_EQ(mk::crc32("123456789"), 0xCBF43926u); }

TEST(Message, EncodesDesignExample) {
  EXPECT_EQ(mk::encodeMessage("k1", "hello"), kExample);
}

TEST(Message, DecodesDesignExample) {
  const mk::Message m = mk::decodeMessage(kExample);
  EXPECT_EQ(m.key, "k1");
  EXPECT_EQ(m.value, "hello");
}

TEST(Message, RoundTrips) {
  const std::vector<mk::Message> cases{
      {"", "value"},
      {"key", ""},
      {"", ""},
      {"k\0y"s, "\0\0v\0\xff"s},
  };
  for (const auto& in : cases) {
    const mk::Message out = mk::decodeMessage(mk::encodeMessage(in.key, in.value));
    EXPECT_EQ(out.key, in.key);
    EXPECT_EQ(out.value, in.value);
  }
}

TEST(Message, DetectsAnyChangedByte) {
  for (std::size_t i = 0; i < kExample.size(); ++i) {
    for (int flip = 1; flip < 256; ++flip) {
      std::string bad = kExample;
      bad[i] = static_cast<char>(bad[i] ^ flip);
      EXPECT_THROW(mk::decodeMessage(bad), mk::DecodeError)
          << "byte " << i << " xor " << flip;
    }
  }
}

TEST(Message, ThrowsOnEveryTruncatedLength) {
  for (std::size_t n = 0; n < kExample.size(); ++n) {
    const std::vector<char> cut(kExample.begin(), kExample.begin() + n);
    EXPECT_THROW(mk::decodeMessage({cut.data(), cut.size()}), mk::DecodeError)
        << "length " << n;
  }
}

TEST(Message, ThrowsOnExtraBytes) {
  EXPECT_THROW(mk::decodeMessage(kExample + "x"), mk::DecodeError);
}

}  // namespace
