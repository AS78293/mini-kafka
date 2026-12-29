#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "broker/offset_store.h"
#include "client/client.h"
#include "temp_dir.h"
#include "test_broker.h"

namespace {

class Offsets : public ::testing::Test {
 protected:
  // Starts the broker, or restarts it on the same data.
  void start() {
    broker.reset();
    broker = std::make_unique<TestBroker>(dir.path(), 1);
  }
  mk::Client client() { return mk::Client{broker->server.port()}; }
  void produce(int count) {
    mk::Client c = client();
    for (int i = 0; i < count; ++i) {
      c.produce("orders", "", std::to_string(i));
    }
  }

  TempDir dir;
  std::unique_ptr<TestBroker> broker;
};

mk::Status errorOf(const auto& call) {
  try {
    call();
  } catch (const mk::BrokerError& e) {
    return e.status();
  }
  return mk::Status::kOk;
}

// R5
TEST_F(Offsets, SurviveARestart) {
  start();
  produce(10);
  {
    mk::Client c = client();
    c.commit("kitchen", "orders", 0, 3);
    c.commit("kitchen", "orders", 0, 5);
  }
  start();
  mk::Client c = client();
  const std::uint64_t next = c.committedOffset("kitchen", "orders", 0);
  ASSERT_EQ(next, 5u);
  EXPECT_EQ(c.fetch("orders", 0, next).messages.at(0).value, "5");
}

TEST_F(Offsets, GroupsAreSeparate) {
  start();
  produce(5);
  mk::Client c = client();
  EXPECT_EQ(c.committedOffset("kitchen", "orders", 0), 0u);
  c.commit("kitchen", "orders", 0, 4);
  EXPECT_EQ(c.committedOffset("billing", "orders", 0), 0u);
  c.commit("billing", "orders", 0, 2);
  EXPECT_EQ(c.committedOffset("kitchen", "orders", 0), 4u);
  EXPECT_EQ(c.committedOffset("billing", "orders", 0), 2u);
}

TEST_F(Offsets, RefusesBadCommits) {
  start();
  produce(2);
  mk::Client c = client();
  c.commit("g", "orders", 0, 2);  // the end offset itself is fine
  EXPECT_EQ(errorOf([&] { c.commit("g", "orders", 0, 3); }),
            mk::Status::kOffsetOutOfRange);
  EXPECT_EQ(errorOf([&] { c.commit("g", "orders", 1, 0); }),
            mk::Status::kUnknownTopicOrPartition);
  EXPECT_EQ(errorOf([&] { c.commit("g", "nothing", 0, 0); }),
            mk::Status::kUnknownTopicOrPartition);
  EXPECT_EQ(errorOf([&] { c.committedOffset("g", "nothing", 0); }),
            mk::Status::kUnknownTopicOrPartition);
  EXPECT_EQ(errorOf([&] { c.commit("", "orders", 0, 0); }),
            mk::Status::kBadRequest);
  EXPECT_EQ(errorOf([&] { c.commit(std::string(101, 'g'), "orders", 0, 0); }),
            mk::Status::kBadRequest);
  EXPECT_EQ(c.committedOffset("g", "orders", 0), 2u);
}

// At least once: what wasn't committed is delivered again.
TEST_F(Offsets, AMessageIsRepeatedIfNotCommitted) {
  start();
  produce(3);
  {
    mk::Client consumer = client();
    const auto next = consumer.committedOffset("g", "orders", 0);
    EXPECT_EQ(consumer.fetch("orders", 0, next, 1).messages.at(0).value, "0");
    // The consumer processes it, then stops before committing.
  }
  mk::Client consumer = client();
  const auto next = consumer.committedOffset("g", "orders", 0);
  EXPECT_EQ(consumer.fetch("orders", 0, next, 1).messages.at(0).value, "0");
}

TEST(OffsetStore, KeepsKeysApartAndReplaysThem) {
  TempDir dir;
  {
    mk::OffsetStore store{dir.path()};
    store.commit("ab", "c", 0, 1);
    store.commit("a", "bc", 0, 2);
    store.commit("a", "bc", 1, 3);
  }
  const mk::OffsetStore store{dir.path()};
  EXPECT_EQ(store.committed("ab", "c", 0), 1u);
  EXPECT_EQ(store.committed("a", "bc", 0), 2u);
  EXPECT_EQ(store.committed("a", "bc", 1), 3u);
}

}  // namespace
