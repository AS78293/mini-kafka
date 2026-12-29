#include "storage/log.h"

#include <gtest/gtest.h>
#include <sys/resource.h>

#include <csignal>
#include <stdexcept>
#include <string>
#include <system_error>

#include "temp_dir.h"

namespace {

std::string keyFor(int i) { return "key-" + std::to_string(i); }
std::string valueFor(int i) { return "value-" + std::to_string(i); }

TEST(Log, ReadsInOrderFromAnyOffset) {
  TempDir dir;
  mk::Log log{dir.path() / "0.log"};
  for (int i = 0; i < 1000; ++i) {
    ASSERT_EQ(log.append(keyFor(i), valueFor(i)), static_cast<unsigned>(i));
  }
  ASSERT_EQ(log.endOffset(), 1000u);

  for (int start : {0, 500, 999}) {
    for (int i = start; i < 1000; ++i) {
      const mk::Message m = log.read(i);
      ASSERT_EQ(m.key, keyFor(i)) << "from " << start;
      ASSERT_EQ(m.value, valueFor(i)) << "from " << start;
    }
  }
}

TEST(Log, ThrowsAtAndPastTheEnd) {
  TempDir dir;
  mk::Log log{dir.path() / "0.log"};
  EXPECT_THROW(log.read(0), std::out_of_range);
  log.append("k", "v");
  EXPECT_THROW(log.read(1), std::out_of_range);
  EXPECT_THROW(log.read(~0ull), std::out_of_range);
}

TEST(Log, RefusesAMessageOverTheLimit) {
  TempDir dir;
  const auto path = dir.path() / "0.log";
  mk::Log log{path};
  log.append("k", std::string(mk::kMaxKeyValueSize - 1, 'x'));  // exactly 1 MiB
  const auto size = std::filesystem::file_size(path);

  EXPECT_THROW(log.append("k", std::string(mk::kMaxKeyValueSize, 'x')),
               std::length_error);
  EXPECT_EQ(std::filesystem::file_size(path), size);
  EXPECT_EQ(log.endOffset(), 1u);
}

// A file size limit makes a write stop part way through, then fail.
TEST(Log, CutsTheFileBackWhenAWriteFails) {
  TempDir dir;
  const auto path = dir.path() / "0.log";
  mk::Log log{path};
  log.append("", "first");
  const auto size = std::filesystem::file_size(path);

  rlimit old{};
  ASSERT_EQ(::getrlimit(RLIMIT_FSIZE, &old), 0);
  const auto oldHandler = std::signal(SIGXFSZ, SIG_IGN);
  rlimit limited = old;
  limited.rlim_cur = size + 10;
  ASSERT_EQ(::setrlimit(RLIMIT_FSIZE, &limited), 0);

  EXPECT_THROW(log.append("", std::string(100, 'x')), std::system_error);

  ASSERT_EQ(::setrlimit(RLIMIT_FSIZE, &old), 0);
  std::signal(SIGXFSZ, oldHandler);

  EXPECT_EQ(std::filesystem::file_size(path), size);
  EXPECT_EQ(log.endOffset(), 1u);
  EXPECT_EQ(log.append("", "second"), 1u);
  EXPECT_EQ(log.read(0).value, "first");
  EXPECT_EQ(log.read(1).value, "second");
}

TEST(Log, ThrowsIfTheFileCannotBeOpened) {
  TempDir dir;
  EXPECT_THROW(mk::Log{dir.path() / "missing" / "0.log"}, std::system_error);
}

}  // namespace
