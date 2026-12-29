#include <gtest/gtest.h>

#include <chrono>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "client/client.h"
#include "temp_dir.h"
#include "test_broker.h"

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Answer {
  mk::FetchResult result;
  Clock::time_point at;
};

// Starts a fetch on its own thread and connection.
std::future<Answer> fetchLater(std::uint16_t port, std::uint64_t offset,
                               std::uint32_t waitMs) {
  return std::async(std::launch::async, [=] {
    mk::Client client{port};
    auto result = client.fetch("orders", 0, offset, 10, waitMs);
    return Answer{std::move(result), Clock::now()};
  });
}

class Waiting : public ::testing::Test {
 protected:
  Waiting() : broker{dir.path(), 1} {
    mk::Client{port()}.produce("orders", "", "first");
  }
  std::uint16_t port() const { return broker.server.port(); }

  TempDir dir;
  TestBroker broker;
};

// R4
TEST_F(Waiting, ReturnsSoonAfterASend) {
  auto fetch = fetchLater(port(), 1, 10'000);
  EXPECT_EQ(fetch.wait_for(200ms), std::future_status::timeout);  // waiting

  const auto sent = Clock::now();
  mk::Client{port()}.produce("orders", "", "second");
  const Answer answer = fetch.get();
  EXPECT_LT(answer.at - sent, 200ms);
  ASSERT_EQ(answer.result.messages.size(), 1u);
  EXPECT_EQ(answer.result.messages[0].value, "second");
  EXPECT_EQ(answer.result.endOffset, 2u);
}

// R4
TEST_F(Waiting, ReturnsEmptyAtTheTimeout) {
  const auto before = Clock::now();
  const Answer answer = fetchLater(port(), 1, 300).get();
  const auto waited = answer.at - before;
  EXPECT_GE(waited, 290ms);
  EXPECT_LT(waited, 800ms);
  EXPECT_TRUE(answer.result.messages.empty());
  EXPECT_EQ(answer.result.endOffset, 1u);
}

TEST_F(Waiting, DoesNotWaitWhenThereIsData) {
  const auto before = Clock::now();
  const Answer answer = fetchLater(port(), 0, 10'000).get();
  EXPECT_LT(answer.at - before, 1s);
  EXPECT_EQ(answer.result.messages.size(), 1u);
}

TEST_F(Waiting, WakesEveryReader) {
  std::vector<std::future<Answer>> readers;
  for (int i = 0; i < 5; ++i) {
    readers.push_back(fetchLater(port(), 1, 10'000));
  }
  std::this_thread::sleep_for(200ms);

  const auto sent = Clock::now();
  mk::Client{port()}.produce("orders", "", "for everyone");
  for (auto& reader : readers) {
    const Answer answer = reader.get();
    EXPECT_LT(answer.at - sent, 1s);
    ASSERT_EQ(answer.result.messages.size(), 1u);
  }
}

TEST_F(Waiting, StopWakesAWaitingFetch) {
  auto fetch = fetchLater(port(), 1, 30'000);
  EXPECT_EQ(fetch.wait_for(200ms), std::future_status::timeout);

  const auto before = Clock::now();
  broker.server.stop();
  EXPECT_LT(Clock::now() - before, 2s);
  // The client gets an empty answer or a closed connection, but it returns.
  ASSERT_EQ(fetch.wait_for(2s), std::future_status::ready);
}

}  // namespace
