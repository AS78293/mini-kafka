#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "common/bytes.h"
#include "common/crc32.h"
#include "storage/log.h"
#include "temp_dir.h"

namespace {

std::string readFile(const std::filesystem::path& path) {
  std::ifstream in{path, std::ios::binary};
  return {std::istreambuf_iterator<char>{in}, {}};
}

void writeFile(const std::filesystem::path& path, const std::string& data) {
  std::ofstream out{path, std::ios::binary | std::ios::trunc};
  out << data;
}

// Five small messages, with a zero byte and empty fields among them.
const std::vector<mk::Message> kMessages{
    {"a", "one"}, {"", "two"}, {"c", ""}, {"", ""}, {"e", std::string("5\0", 2)}};

std::string encodedLog() {
  std::string out;
  for (const auto& m : kMessages) out += mk::encodeMessage(m.key, m.value);
  return out;
}

void expectMessages(const mk::Log& log, std::size_t count) {
  ASSERT_EQ(log.endOffset(), count);
  for (std::size_t i = 0; i < count; ++i) {
    EXPECT_EQ(log.read(i).key, kMessages[i].key) << "offset " << i;
    EXPECT_EQ(log.read(i).value, kMessages[i].value) << "offset " << i;
  }
}

// Opening must fail, name the file and position, and change nothing.
void expectRefused(const std::string& contents, std::size_t position) {
  TempDir dir;
  const auto path = dir.path() / "0.log";
  writeFile(path, contents);
  try {
    mk::Log log{path};
    ADD_FAILURE() << "the damaged log was opened";
  } catch (const mk::CorruptLogError& e) {
    const std::string what = e.what();
    EXPECT_NE(what.find(path.string()), std::string::npos) << what;
    EXPECT_NE(what.find("byte " + std::to_string(position) + ":"),
              std::string::npos)
        << what;
  }
  EXPECT_EQ(readFile(path), contents);
}

TEST(Recovery, ReopenKeepsEveryMessage) {
  TempDir dir;
  const auto path = dir.path() / "0.log";
  {
    mk::Log log{path};
    for (const auto& m : kMessages) log.append(m.key, m.value);
  }
  mk::Log log{path};
  expectMessages(log, kMessages.size());
  EXPECT_EQ(readFile(path), encodedLog());
}

// R6: cut the log at every byte length.
TEST(Recovery, CutAtEveryLength) {
  const std::string full = encodedLog();
  std::vector<std::size_t> ends{0};  // ends[n] = size of the first n messages
  for (const auto& m : kMessages) {
    ends.push_back(ends.back() + mk::encodeMessage(m.key, m.value).size());
  }

  TempDir dir;
  const auto path = dir.path() / "0.log";
  for (std::size_t length = 0; length <= full.size(); ++length) {
    SCOPED_TRACE("cut to " + std::to_string(length));
    writeFile(path, full.substr(0, length));
    std::size_t complete = 0;
    while (complete + 1 < ends.size() && ends[complete + 1] <= length) {
      ++complete;
    }

    {
      mk::Log log{path};
      expectMessages(log, complete);
      EXPECT_EQ(std::filesystem::file_size(path), ends[complete]);
      EXPECT_EQ(log.append("new", "message"), complete);
      EXPECT_EQ(log.read(complete).value, "message");
    }
    mk::Log reopened{path};
    ASSERT_EQ(reopened.endOffset(), complete + 1);
    EXPECT_EQ(reopened.read(complete).value, "message");
  }
}

TEST(Recovery, CutsABadLastMessage) {
  TempDir dir;
  const auto path = dir.path() / "0.log";
  std::string contents = encodedLog();
  contents.back() ^= 1;
  writeFile(path, contents);

  mk::Log log{path};
  expectMessages(log, kMessages.size() - 1);
}

TEST(Recovery, RefusesABadMiddleMessage) {
  const std::string first = mk::encodeMessage("a", "one");
  const std::string second = mk::encodeMessage("", "two");
  std::string contents = encodedLog();
  contents[first.size() + second.size() - 1] ^= 1;  // in the second value
  expectRefused(contents, first.size());
}

TEST(Recovery, RefusesImpossibleLengths) {
  const std::string good = mk::encodeMessage("a", "one");
  for (std::uint32_t length :
       {0u, 3u, static_cast<std::uint32_t>(mk::kMaxMessageLength + 1),
        0xFFFFFFFFu}) {
    SCOPED_TRACE(length);
    mk::ByteWriter bad;
    bad.putU32(length);
    bad.putU32(0);
    expectRefused(good + bad.data(), good.size());
  }
}

TEST(Recovery, RefusesAKeyLengthThatDoesNotFit) {
  // length 4, then a key length of 1 with no key, under a correct checksum.
  mk::ByteWriter length, body, message;
  length.putU32(4);
  body.putU32(1);
  message.putRaw(length.data());
  message.putU32(mk::crc32(length.data() + body.data()));
  message.putRaw(body.data());
  expectRefused(message.data(), 0);
}

}  // namespace
