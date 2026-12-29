#include <gtest/gtest.h>
#include <sys/socket.h>

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "broker/topic_manager.h"
#include "client/client.h"
#include "common/bytes.h"
#include "net/frame.h"
#include "net/server.h"
#include "net/socket.h"
#include "temp_dir.h"

namespace {

// A broker on its own thread. Disconnect every client before destroying it.
struct Broker {
  Broker(const std::filesystem::path& data, std::uint32_t partitions)
      : topics{data, partitions}, server{topics, 0}, thread{[this] {
          server.run();
        }} {}
  ~Broker() {
    server.stop();
    thread.join();
  }

  mk::TopicManager topics;
  mk::Server server;
  std::thread thread;
};

class BrokerTest : public ::testing::Test {
 protected:
  void start(std::uint32_t partitions = 3) {
    broker = std::make_unique<Broker>(dir.path(), partitions);
  }
  std::uint16_t port() const { return broker->server.port(); }

  TempDir dir;
  std::unique_ptr<Broker> broker;
};

std::string fromHex(std::string_view hex) {
  std::string out;
  int high = -1;
  for (char c : hex) {
    if (c == ' ') continue;
    const int digit = c <= '9' ? c - '0' : c - 'a' + 10;
    if (high < 0) {
      high = digit;
    } else {
      out.push_back(static_cast<char>(high * 16 + digit));
      high = -1;
    }
  }
  return out;
}

void sendRaw(int fd, std::string_view data) {
  while (!data.empty()) {
    const ssize_t n = ::send(fd, data.data(), data.size(), 0);
    ASSERT_GT(n, 0);
    data.remove_prefix(static_cast<std::size_t>(n));
  }
}

std::string produceRequest(std::string_view topic, std::string_view key,
                           std::string_view value) {
  mk::ByteWriter w;
  w.putU8(1);
  w.putString(topic);
  w.putBytes(key);
  w.putBytes(value);
  return w.data();
}

mk::Status statusOf(int fd) {
  const auto response = mk::readFrame(fd);
  if (!response) throw std::runtime_error("connection closed");
  mk::ByteReader reader{*response};
  const auto status = static_cast<mk::Status>(reader.getU8());
  if (status != mk::Status::kOk) {
    EXPECT_FALSE(reader.getString().empty());  // every error explains itself
    EXPECT_EQ(reader.remaining(), 0u);
  }
  return status;
}

mk::Status roundTrip(int fd, std::string_view request) {
  mk::writeFrame(fd, request);
  return statusOf(fd);
}

template <typename Call>
mk::Status errorOf(Call call) {
  try {
    call();
  } catch (const mk::BrokerError& e) {
    return e.status();
  }
  return mk::Status::kOk;
}

void expectWorking(std::uint16_t port) {
  mk::Client client{port};
  const auto sent = client.produce("healthy", "k", "still here");
  const auto got = client.fetch("healthy", sent.partition, sent.offset);
  ASSERT_EQ(got.messages.size(), 1u);
  EXPECT_EQ(got.messages[0].value, "still here");
}

TEST_F(BrokerTest, MatchesTheDesignExample) {
  start(3);
  const mk::FileDescriptor socket = mk::connectToLoopback(port());
  sendRaw(socket.get(),
          fromHex("00 00 00 18 01 00 06 6f 72 64 65 72 73 "
                  "00 00 00 02 6b 31 00 00 00 05 68 65 6c 6c 6f"));
  const std::string expected =
      fromHex("00 00 00 0d 00 00 00 00 02 00 00 00 00 00 00 00 00");

  std::string response(expected.size(), '\0');
  ASSERT_EQ(::recv(socket.get(), response.data(), response.size(), MSG_WAITALL),
            static_cast<ssize_t>(expected.size()));
  EXPECT_EQ(response, expected);
}

// R1
TEST_F(BrokerTest, OffsetsHaveNoGaps) {
  start(3);
  mk::Client client{port()};
  std::map<std::uint32_t, std::uint64_t> next;
  for (int i = 0; i < 1000; ++i) {
    const std::string key = i % 2 == 0 ? "" : "key-" + std::to_string(i);
    const auto sent = client.produce("orders", key, "v");
    ASSERT_LT(sent.partition, 3u);
    ASSERT_EQ(sent.offset, next[sent.partition]++);
  }
  std::uint64_t total = 0;
  for (std::uint32_t p = 0; p < 3; ++p) {
    total += client.fetch("orders", p, 0).endOffset;
  }
  EXPECT_EQ(total, 1000u);
}

// R2
TEST_F(BrokerTest, SameKeySamePartitionAfterARestart) {
  std::map<std::string, std::uint32_t> first;
  start(3);
  {
    mk::Client client{port()};
    for (int i = 0; i < 20; ++i) {
      const std::string key = "customer-" + std::to_string(i);
      first[key] = client.produce("orders", key, "v").partition;
      EXPECT_EQ(client.produce("orders", key, "v").partition, first[key]);
    }
  }
  broker.reset();
  start(5);
  mk::Client client{port()};
  for (const auto& [key, partition] : first) {
    EXPECT_EQ(client.produce("orders", key, "v").partition, partition) << key;
  }
}

// R3
TEST_F(BrokerTest, FetchesInOrderFromAnyOffset) {
  start(1);
  mk::Client client{port()};
  for (int i = 0; i < 1000; ++i) {
    client.produce("orders", "k" + std::to_string(i), std::to_string(i));
  }
  for (std::uint64_t from : {0, 500, 999}) {
    std::uint64_t next = from;
    while (next < 1000) {
      const auto got = client.fetch("orders", 0, next, 300);
      EXPECT_EQ(got.endOffset, 1000u);
      ASSERT_FALSE(got.messages.empty());
      ASSERT_LE(got.messages.size(), 300u);
      for (const auto& m : got.messages) {
        ASSERT_EQ(m.offset, next);
        ASSERT_EQ(m.key, "k" + std::to_string(next));
        ASSERT_EQ(m.value, std::to_string(next));
        ++next;
      }
    }
  }
  EXPECT_TRUE(client.fetch("orders", 0, 1000).messages.empty());
}

TEST_F(BrokerTest, LimitsTheSizeOfAFetch) {
  start(1);
  mk::Client client{port()};
  client.produce("big", "", std::string(mk::kMaxKeyValueSize, 'a'));
  client.produce("big", "", std::string(600'000, 'b'));
  client.produce("big", "", std::string(600'000, 'c'));
  for (std::uint64_t offset : {0, 1, 2}) {
    EXPECT_EQ(client.fetch("big", 0, offset).messages.size(), 1u) << offset;
  }
}

TEST_F(BrokerTest, LimitsTheNumberOfMessages) {
  start(1);
  mk::Client client{port()};
  for (int i = 0; i < 1001; ++i) client.produce("many", "", "");
  EXPECT_EQ(client.fetch("many", 0, 0, 5000).messages.size(), 1000u);
}

TEST_F(BrokerTest, ReportsRequestErrors) {
  start(3);
  mk::Client client{port()};
  client.produce("orders", "k", "v");

  EXPECT_EQ(errorOf([&] { client.fetch("nothing", 0, 0); }),
            mk::Status::kUnknownTopicOrPartition);
  EXPECT_EQ(errorOf([&] { client.fetch("orders", 3, 0); }),
            mk::Status::kUnknownTopicOrPartition);
  EXPECT_EQ(errorOf([&] { client.fetch("orders", 0, 100); }),
            mk::Status::kOffsetOutOfRange);
  EXPECT_EQ(errorOf([&] { client.fetch("orders", 0, 0, 0); }),
            mk::Status::kBadRequest);
  EXPECT_EQ(errorOf([&] {
              client.produce("orders", "k",
                             std::string(mk::kMaxKeyValueSize, 'x'));
            }),
            mk::Status::kTooLarge);
  // The connection is still usable.
  EXPECT_EQ(client.produce("orders", "k", "v").offset, 1u);
  // Fetching never creates a topic.
  EXPECT_FALSE(std::filesystem::exists(dir.path() / "nothing"));
}

// R8: a bad body in a good frame keeps the connection open.
TEST_F(BrokerTest, RejectsBadRequestBodies) {
  start(3);
  {
    const mk::FileDescriptor socket = mk::connectToLoopback(port());
    const int fd = socket.get();

    EXPECT_EQ(roundTrip(fd, "\x63"), mk::Status::kUnknownType);

    const std::string good = produceRequest("orders", "key", "value");
    for (std::size_t n = 1; n < good.size(); ++n) {
      ASSERT_EQ(roundTrip(fd, good.substr(0, n)), mk::Status::kBadRequest) << n;
    }
    EXPECT_EQ(roundTrip(fd, good + "x"), mk::Status::kBadRequest);
    for (const std::string name : {"../x", "", "Orders", ".tmp-x", "a/b"}) {
      EXPECT_EQ(roundTrip(fd, produceRequest(name, "k", "v")),
                mk::Status::kBadRequest)
          << name;
    }
    // Nothing above created anything, in or beside the data folder.
    EXPECT_TRUE(std::filesystem::is_empty(dir.path()));
    EXPECT_FALSE(std::filesystem::exists(dir.path().parent_path() / "x"));

    EXPECT_EQ(roundTrip(fd, good), mk::Status::kOk);
  }
  expectWorking(port());
}

// R8: after a bad frame length the broker replies, then closes.
TEST_F(BrokerTest, ClosesAfterABadFrameLength) {
  start(3);
  const std::pair<std::uint32_t, mk::Status> cases[] = {
      {0, mk::Status::kBadRequest},
      {mk::kMaxFrameSize + 1, mk::Status::kTooLarge},
      {0xFFFFFFFF, mk::Status::kTooLarge}};
  for (const auto& [length, status] : cases) {
    SCOPED_TRACE(length);
    {
      const mk::FileDescriptor socket = mk::connectToLoopback(port());
      mk::ByteWriter request;
      request.putU32(length);
      request.putRaw(std::string(10'000, 'x'));  // unread data behind it
      sendRaw(socket.get(), request.data());
      EXPECT_EQ(statusOf(socket.get()), status);
      EXPECT_EQ(mk::readFrame(socket.get()), std::nullopt);
    }
    expectWorking(port());
  }
}

// R8
TEST_F(BrokerTest, SurvivesADisconnectMidFrame) {
  start(3);
  {
    const mk::FileDescriptor socket = mk::connectToLoopback(port());
    sendRaw(socket.get(), fromHex("00 00 00 18 01 00"));
  }
  expectWorking(port());
}

}  // namespace
