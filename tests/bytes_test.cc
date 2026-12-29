#include "common/bytes.h"

#include <gtest/gtest.h>

#include <initializer_list>
#include <string>
#include <vector>

namespace {

std::string bytesOf(std::initializer_list<int> values) {
  std::string out;
  for (int v : values) out.push_back(static_cast<char>(v));
  return out;
}

TEST(ByteWriter, IntegersAreBigEndian) {
  mk::ByteWriter w;
  w.putU8(0x01);
  w.putU16(0x0203);
  w.putU32(0x04050607);
  w.putU64(0x08090a0b0c0d0e0f);
  EXPECT_EQ(w.data(), bytesOf({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}));
}

TEST(ByteWriter, StringAndBytesHaveLengthPrefixes) {
  mk::ByteWriter w;
  w.putString("ab");
  w.putBytes("cd");
  w.putRaw("ef");
  EXPECT_EQ(w.data(), bytesOf({0, 2, 'a', 'b', 0, 0, 0, 2, 'c', 'd', 'e', 'f'}));
}

// Bytes of 0x80 and above catch mistakes with signed char.
TEST(ByteReader, HighBytesRoundTrip) {
  mk::ByteWriter w;
  w.putU8(0xff);
  w.putU16(0xfedc);
  w.putU32(0xfedcba98);
  w.putU64(0xfedcba9876543210);

  mk::ByteReader r{w.data()};
  EXPECT_EQ(r.getU8(), 0xff);
  EXPECT_EQ(r.getU16(), 0xfedc);
  EXPECT_EQ(r.getU32(), 0xfedcba98u);
  EXPECT_EQ(r.getU64(), 0xfedcba9876543210u);
  EXPECT_EQ(r.remaining(), 0u);
}

TEST(ByteReader, StringsMayContainZeroBytes) {
  const std::string text = bytesOf({'a', 0, 'b'});
  mk::ByteWriter w;
  w.putString(text);
  w.putBytes(text);
  w.putBytes("");

  mk::ByteReader r{w.data()};
  EXPECT_EQ(r.getString(), text);
  EXPECT_EQ(r.getBytes(), text);
  EXPECT_EQ(r.getBytes(), "");
  EXPECT_EQ(r.remaining(), 0u);
}

// Every length from 0 up to one byte short of the full value must throw.
template <typename Read>
void expectThrowsWhenTruncated(const std::string& full, Read read) {
  for (std::size_t n = 0; n < full.size(); ++n) {
    // A copy of exactly n bytes lets AddressSanitizer catch overreads.
    const std::vector<char> cut(full.begin(), full.begin() + n);
    mk::ByteReader r{std::string_view{cut.data(), cut.size()}};
    EXPECT_THROW(read(r), mk::DecodeError) << "length " << n;
  }
}

TEST(ByteReader, ThrowsOnTruncatedInput) {
  expectThrowsWhenTruncated(std::string(1, 'x'), [](auto& r) { r.getU8(); });
  expectThrowsWhenTruncated(std::string(2, 'x'), [](auto& r) { r.getU16(); });
  expectThrowsWhenTruncated(std::string(4, 'x'), [](auto& r) { r.getU32(); });
  expectThrowsWhenTruncated(std::string(8, 'x'), [](auto& r) { r.getU64(); });
  expectThrowsWhenTruncated(bytesOf({0, 2, 'a', 'b'}), [](auto& r) { r.getString(); });
  expectThrowsWhenTruncated(bytesOf({0, 0, 0, 2, 'a', 'b'}), [](auto& r) { r.getBytes(); });
  expectThrowsWhenTruncated("abc", [](auto& r) { r.getRaw(3); });
}

TEST(ByteReader, ThrowsOnHugeLengths) {
  const std::string data = bytesOf({0xff, 0xff, 0xff, 0xff, 'a'});
  mk::ByteReader r{data};
  EXPECT_THROW(r.getBytes(), mk::DecodeError);

  mk::ByteReader r2{data};
  r2.getU8();
  EXPECT_THROW(r2.getRaw(static_cast<std::size_t>(-1)), mk::DecodeError);
}

}  // namespace
